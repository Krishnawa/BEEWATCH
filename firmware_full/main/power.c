/*
 * =============================================================================
 *  power.c  -  screen timeout and deep sleep
 * =============================================================================
 *
 *  Deep sleep in one paragraph
 *  ---------------------------
 *  esp_deep_sleep_start() switches off the CPUs, RAM, radio and almost
 *  everything else. Only the RTC domain stays alive: the clock, 8 KB of
 *  "RTC memory" (our RTC_DATA_ATTR variables) and the wake-up logic. When a
 *  wake-up source fires, the chip RESTARTS from the beginning, like a reset,
 *  and app_main() runs again. esp_sleep_get_wakeup_cause() tells us why.
 *
 *  Our wake-up sources:
 *    ext1  : GPIO0 (SW1), GPIO1 (SW2) and GPIO13 (MPU-6050 INT), any LOW
 *    timer : the earliest of alarm / timer / location log / battery sample
 *
 *  We do NOT deep-sleep while: the phone is connected, Bluetooth is set to
 *  "Always", the GNSS is working for the logger, a tune is playing, a game
 *  is running, or deep sleep is disabled in Settings.
 * =============================================================================
 */
#include "power.h"
#include "app.h"
#include "board_pins.h"
#include "settings.h"
#include "display.h"
#include "motion.h"
#include "battery.h"
#include "gnss.h"
#include "ble.h"
#include "buzzer.h"
#include "clockapps.h"
#include "logger.h"
#include "ui.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_lvgl_port.h"

static const char *TAG = "power";

#define BATTERY_WAKE_S   (30 * 60)     /* sample the battery every 30 min */
#define HEADLESS_SLEEP_S 15            /* dark wake-ups: back to sleep after */

static wake_reason_t s_wake;
static int64_t s_last_activity_us;
static bool    s_screen_on;
static bool    s_keep_on;
static bool    s_headless;

wake_reason_t power_wake_reason(void)
{
    /* A bit mask: bit N set = wake-up cause N happened. */
    uint32_t causes = esp_sleep_get_wakeup_causes();
    if (causes & (1UL << ESP_SLEEP_WAKEUP_EXT1)) {
        uint64_t pins = esp_sleep_get_ext1_wakeup_status();
        bool btn = pins & ((1ULL << BOARD_BTN1) | (1ULL << BOARD_BTN2));
        s_wake = (!btn && (pins & (1ULL << BOARD_IMU_INT))) ? WAKE_MOTION : WAKE_BUTTON;
    } else if (causes & (1UL << ESP_SLEEP_WAKEUP_TIMER)) {
        s_wake = WAKE_TIMER;
    } else if (causes == 0 || causes == (1UL << ESP_SLEEP_WAKEUP_UNDEFINED)) {
        s_wake = WAKE_POWER_ON;
    } else {
        s_wake = WAKE_OTHER;
    }
    s_last_activity_us = esp_timer_get_time();
    return s_wake;
}

const char *power_wake_reason_name(void)
{
    static const char *n[] = { "power-on", "button", "motion", "timer", "other" };
    return n[s_wake];
}

void power_user_activity(void)
{
    s_last_activity_us = esp_timer_get_time();
    s_headless = false;
}

void power_screen(bool on)
{
    if (on == s_screen_on) {
        return;
    }
    s_screen_on = on;
    if (on) {
        s_headless = false;
        s_last_activity_us = esp_timer_get_time();
        if (lvgl_port_lock(0)) {
            ui_screen_on();                 /* refresh before the light comes on */
            lvgl_port_unlock();
        }
        display_set_wake_brightness(settings_get()->brightness);
        display_power(true);
        if (settings_get()->ble_mode == BLE_MODE_AUTO) {
            ble_set_advertising(true);
        }
    } else {
        if (lvgl_port_lock(0)) {
            ui_screen_off();                /* pages release GNSS etc. */
            lvgl_port_unlock();
        }
        display_power(false);
    }
    ESP_LOGI(TAG, "screen %s", on ? "on" : "off");
}

bool power_screen_is_on(void) { return s_screen_on; }
void power_keep_screen_on(bool keep) { s_keep_on = keep; }
void power_set_headless(bool headless) { s_headless = headless; }

void power_extend_headless(void)
{
    if (s_headless) {
        s_last_activity_us = esp_timer_get_time();
    }
}

static bool deep_sleep_allowed(void)
{
    settings_t *st = settings_get();
    if (st->deep_sleep_s == 0)              return false;
    if (st->ble_mode == BLE_MODE_ALWAYS)    return false;
    if (ble_is_connected())                 return false;
    if (ble_ota_progress() >= 0)            return false;
    if (logger_busy())                      return false;
    if (buzzer_is_playing())                return false;
    if (alarm_is_ringing())                 return false;
    gnss_state_t g;
    gnss_get(&g);
    if (g.users & ~(GNSS_USER_SCREEN | GNSS_USER_FACE)) return false;  /* phone / sync job */
    return true;
}

void power_deep_sleep_now(bool allow_motion_wake)
{
    ESP_LOGI(TAG, "entering deep sleep");
    power_screen(false);
    ble_set_advertising(false);
    gnss_request(0xFF, false);              /* everyone: GNSS off */
    battery_save();
    motion_prepare_deep_sleep(allow_motion_wake);

    /* --- timer wake-up: the earliest job --- */
    time_t now = time(NULL);
    time_t next = now + BATTERY_WAKE_S;
    time_t c = clockapps_next_wake();
    time_t l = logger_next_wake();
    if (c && c < next) next = c;
    if (l && l < next) next = l;
    int64_t secs = (int64_t)(next - now);
    if (secs < 2) secs = 2;
    esp_sleep_enable_timer_wakeup((uint64_t)secs * 1000000ULL);
    ESP_LOGI(TAG, "next timer wake in %lld s", (long long)secs);

    /* --- pin wake-up: buttons (and the motion sensor), active low --- */
    uint64_t mask = (1ULL << BOARD_BTN1) | (1ULL << BOARD_BTN2);
    if (allow_motion_wake) {
        mask |= 1ULL << BOARD_IMU_INT;
    }
    esp_sleep_enable_ext1_wakeup_io(mask, ESP_EXT1_WAKEUP_ANY_LOW);

    /* --- keep the battery divider OFF while asleep --- */
    gpio_set_level(BOARD_BAT_SENSE_EN, 0);
    gpio_hold_en(BOARD_BAT_SENSE_EN);
    gpio_deep_sleep_hold_en();

    /* Do not go to sleep while a button is still held: it would wake us at once. */
    while (gpio_get_level(BOARD_BTN1) == 0 || gpio_get_level(BOARD_BTN2) == 0) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    vTaskDelay(pdMS_TO_TICKS(20));          /* let the log line leave the UART */
    esp_deep_sleep_start();
}

void power_tick(void)
{
    settings_t *st = settings_get();
    int64_t idle_s = (esp_timer_get_time() - s_last_activity_us) / 1000000;

    if (s_screen_on && !s_keep_on && idle_s >= st->screen_timeout_s) {
        power_screen(false);
    }
    if (s_screen_on || s_keep_on) {
        return;
    }
    /* Screen is off. Bluetooth "Auto": stop being visible 2 min after use. */
    if (st->ble_mode == BLE_MODE_AUTO && idle_s > 120 && !ble_is_connected()) {
        ble_set_advertising(false);
    }
    int limit = s_headless ? HEADLESS_SLEEP_S : st->screen_timeout_s + st->deep_sleep_s;
    if (idle_s >= limit && deep_sleep_allowed()) {
        power_deep_sleep_now(st->raise_to_wake);
    }
}
