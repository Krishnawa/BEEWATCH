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
 *
 *  "Off" (1.4): the same deep sleep, but with ONLY the two buttons as a
 *  wake-up source and a note in RTC memory saying "I am off". The ESP32-S3
 *  cannot wait for "both pins low" in hardware (only the old ESP32 could):
 *  it wakes when EITHER button goes down. So on every wake-up while off,
 *  power_off_check() looks at the buttons for 1.5 s with the screen dark.
 *  Both held -> the watch starts normally. Anything else -> straight back
 *  to sleep, about 1 s after the press (most of that is the chip starting).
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
#include "esp_pm.h"
#include "esp_attr.h"
#include "timekeeper.h"

static const char *TAG = "power";

/* "Off" note in RTC memory. RTC_DATA_ATTR memory survives deep sleep but is
 * cleared by a real power-on or a reset, so a reset always turns the watch
 * back on: a safe way out. */
#define OFF_MAGIC        0x0FFBEE00u
#define ON_HOLD_MS       1500          /* both held this long (after start-up) */
#define ON_PAIR_MS       600           /* time to get the 2nd button down too  */
static RTC_DATA_ATTR uint32_t s_off_note;
static bool s_switched_on;             /* this start = turned on with the buttons */

#define HEADLESS_SLEEP_S 15            /* dark wake-ups: back to sleep after */

static wake_reason_t s_wake;
static int64_t s_last_activity_us;
static bool    s_screen_on;
static bool    s_keep_on;
static bool    s_headless;

/* ---- power modes ------------------------------------------------------------ */
static const power_profile_t PROFILES[POWER_MODE_COUNT] = {
    [POWER_NORMAL] = {
        .name = "Normal", .cpu_max_mhz = 240, .cpu_min_mhz = 80, .deep_sleep = true,
        .deep_sleep_cap_s = 0, .motion = true, .logging = true, .ble_always = false,
        .ble_linger_s = 120, .battery_wake_s = 30 * 60, .max_brightness = 100,
        .gps_sync_every_s = 24 * 3600,
    },
    [POWER_PERFORMANCE] = {
        .name = "Performance", .cpu_max_mhz = 240, .cpu_min_mhz = 80, .deep_sleep = false,
        .deep_sleep_cap_s = 0, .motion = true, .logging = true, .ble_always = true,
        .ble_linger_s = 0, .battery_wake_s = 10 * 60, .max_brightness = 100,
        .gps_sync_every_s = 6 * 3600,
    },
    [POWER_LOW] = {
        .name = "Low power", .cpu_max_mhz = 80, .cpu_min_mhz = 40, .deep_sleep = true,
        .deep_sleep_cap_s = 10, .motion = false, .logging = false, .ble_always = false,
        .ble_linger_s = 20, .battery_wake_s = 60 * 60, .max_brightness = 40,
        .gps_sync_every_s = 3 * 24 * 3600,
    },
};

const power_profile_t *power_profile(void)
{
    uint8_t m = settings_get()->power_mode;
    return &PROFILES[m < POWER_MODE_COUNT ? m : POWER_NORMAL];
}

void power_apply_mode(void)
{
    const power_profile_t *p = power_profile();
    const esp_pm_config_t pm = {
        .max_freq_mhz = p->cpu_max_mhz, .min_freq_mhz = p->cpu_min_mhz, .light_sleep_enable = true,
    };
    esp_pm_configure(&pm);
    motion_set_active(p->motion);
    uint8_t bri = settings_get()->brightness;
    if (bri > p->max_brightness) bri = p->max_brightness;
    display_set_wake_brightness(bri);
    if (display_is_on()) display_set_brightness(bri);
    ESP_LOGI(TAG, "power mode: %s", p->name);
}

bool power_gps_sync_needed(time_t now)
{
    if (settings_get()->power_mode != POWER_LOW) {
        return true;                     /* Normal / Performance: on schedule */
    }
    time_t last = timekeeper_last_sync();
    return last == 0 || now - last > (time_t)power_profile()->gps_sync_every_s;
}

/* ---- usage bookkeeping -------------------------------------------------------- */
static uint32_t local_day(time_t utc)
{
    return (uint32_t)((utc + (time_t)timekeeper_get_tz() * 60) / 86400);
}

void power_usage_boot(void)
{
    battery_usage_init();
    time_t now = time(NULL);
    uint32_t start = battery_usage_woke();
    power_day_t *d = battery_usage_today(local_day(now));
    if (start && now > (time_t)start && now - (time_t)start < 3 * 86400) {
        d->deep_s += (uint32_t)(now - (time_t)start);
        d->wakes++;
    }
}

void power_usage_tick(void)
{
    time_t now = time(NULL);
    power_day_t *d = battery_usage_today(local_day(now));
    d->mode = settings_get()->power_mode;
    if (s_screen_on) {
        d->screen_s++;
        d->bri_sum += display_get_brightness();
    } else {
        d->awake_s++;
    }
    gnss_state_t g;
    gnss_get(&g);
    if (g.status != GNSS_OFF && !g.simulated) d->gps_s++;
    if (ble_is_connected())        d->ble_s++;
    else if (ble_is_advertising()) d->adv_s++;
    if (buzzer_is_playing())       d->buzz_s++;
    battery_usage_save(false);
}

wake_reason_t power_wake_reason(void)
{
    /* A bit mask: bit N set = wake-up cause N happened. */
    uint32_t causes = esp_sleep_get_wakeup_causes();
    if (s_switched_on) {
        s_wake = WAKE_POWER_ON;              /* turned on: start like a power-on */
    } else if (causes & (1UL << ESP_SLEEP_WAKEUP_EXT1)) {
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
        uint8_t bri = settings_get()->brightness;
        if (bri > power_profile()->max_brightness) bri = power_profile()->max_brightness;
        display_set_wake_brightness(bri);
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
    const power_profile_t *pp = power_profile();
    if (!pp->deep_sleep)                    return false;   /* Performance mode */
    if (st->deep_sleep_s == 0 && pp->deep_sleep_cap_s == 0) return false;
    if (st->ble_mode == BLE_MODE_ALWAYS && !pp->deep_sleep_cap_s) return false;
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
    battery_usage_sleeping((uint32_t)time(NULL));
    motion_prepare_deep_sleep(allow_motion_wake && power_profile()->motion);

    /* --- timer wake-up: the earliest job --- */
    time_t now = time(NULL);
    time_t next = now + power_profile()->battery_wake_s;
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

/* ---- "Off" (1.4) --------------------------------------------------------- */

static bool btn_down(int gpio) { return gpio_get_level(gpio) == 0; }

/* The last step of "off": buttons are the ONLY wake-up, then sleep. */
static void off_sleep(void)
{
    s_off_note = OFF_MAGIC;
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);   /* no timer, no motion */
    esp_sleep_enable_ext1_wakeup_io((1ULL << BOARD_BTN1) | (1ULL << BOARD_BTN2),
                                    ESP_EXT1_WAKEUP_ANY_LOW);
    /* keep the battery divider OFF (its pin level is held through sleep) */
    gpio_hold_en(BOARD_BAT_SENSE_EN);
    gpio_deep_sleep_hold_en();
    /* A button still down would wake us at once: wait until both are up. */
    while (btn_down(BOARD_BTN1) || btn_down(BOARD_BTN2)) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    vTaskDelay(pdMS_TO_TICKS(50));           /* contact bounce + last log line */
    esp_deep_sleep_start();
}

void power_shutdown(void)
{
    ESP_LOGI(TAG, "turning OFF: hold both buttons for about 3 s to turn on");
    power_screen(false);
    ble_set_advertising(false);
    gnss_request(0xFF, false);              /* GNSS power switch off */
    battery_save();
    battery_usage_sleeping((uint32_t)time(NULL));
    motion_prepare_deep_sleep(false);       /* sensor to sleep, no motion wake */
    gpio_set_level(BOARD_BAT_SENSE_EN, 0);
    off_sleep();
}

bool power_off_check(void)
{
    if (s_off_note != OFF_MAGIC) {
        return false;                       /* not off: a normal start */
    }
    /* The wake-up left the button pins in "RTC" mode: give them back to
     * the normal GPIO block so we can read them. */
    rtc_gpio_deinit(BOARD_BTN1);
    rtc_gpio_deinit(BOARD_BTN2);
    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << BOARD_BTN1) | (1ULL << BOARD_BTN2),
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);

    /* Give the user a moment to get the second button down too ... */
    int ms = 0;
    while (ms < ON_PAIR_MS && !(btn_down(BOARD_BTN1) && btn_down(BOARD_BTN2)) &&
           (btn_down(BOARD_BTN1) || btn_down(BOARD_BTN2))) {
        vTaskDelay(pdMS_TO_TICKS(10));
        ms += 10;
    }
    /* ... then both must stay down for ON_HOLD_MS. */
    int held = 0;
    while (held < ON_HOLD_MS && btn_down(BOARD_BTN1) && btn_down(BOARD_BTN2)) {
        vTaskDelay(pdMS_TO_TICKS(10));
        held += 10;
    }
    if (held < ON_HOLD_MS) {
        ESP_LOGI(TAG, "off: not both buttons held, back to sleep");
        off_sleep();                        /* never returns */
    }
    ESP_LOGI(TAG, "both buttons held: turning ON");
    s_off_note = 0;
    s_switched_on = true;
    return true;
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
    /* Screen is off. Bluetooth "Auto": stop being visible a while after use
     * (2 min in Normal, 20 s in Low power; never in Performance). */
    const power_profile_t *pp = power_profile();
    if (st->ble_mode == BLE_MODE_AUTO && !pp->ble_always && idle_s > pp->ble_linger_s &&
        !ble_is_connected()) {
        ble_set_advertising(false);
    }
    int ds = st->deep_sleep_s;
    if (pp->deep_sleep_cap_s && (ds == 0 || ds > pp->deep_sleep_cap_s)) ds = pp->deep_sleep_cap_s;
    int limit = s_headless ? HEADLESS_SLEEP_S : st->screen_timeout_s + ds;
    if (idle_s >= limit && deep_sleep_allowed()) {
        power_deep_sleep_now(st->raise_to_wake);
    }
}
