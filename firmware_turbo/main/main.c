/*
 * =============================================================================
 *  main.c  -  BEEWATCH MK-2 full firmware: start-up and the event loop
 * =============================================================================
 *
 *  Start-up (every boot, including every wake-up from deep sleep):
 *    1. find out WHY we started (power-on, button, motion, timer)
 *    2. settings, clock, buzzer, file system
 *    3. display (backlight still off) and the hardware services:
 *       motion sensor, battery, GNSS, Bluetooth, location logger
 *    4. the UI. Power-on shows the splash and plays the melody; a button
 *       or raise wake-up lights the screen; a timer or plain motion
 *       wake-up stays dark ("headless"), does its job and sleeps again.
 *    5. tell the bootloader this firmware works (OTA rollback protection)
 *
 *  Then the event loop: wait up to 1 s for an event (app.h), handle it,
 *  and once a second run the clock apps, the logger and the power manager.
 * =============================================================================
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_pm.h"
#include "esp_ota_ops.h"
#include "esp_lvgl_port.h"
#include "driver/gpio.h"
#include "board_pins.h"

#include "app.h"
#include "power.h"
#include "clockapps.h"
#include "logger.h"
#include "ui.h"
#include "display.h"
#include "buttons.h"
#include "buzzer.h"
#include "settings.h"
#include "tracklog.h"
#include "timekeeper.h"
#include "gnss.h"
#include "motion.h"
#include "battery.h"
#include "ble.h"

static const char *TAG = "main";

static QueueHandle_t s_q;
static portMUX_TYPE  s_mux = portMUX_INITIALIZER_UNLOCKED;
static weather_t     s_weather;
static char          s_message[96];

/* What is covering the screen right now (only one at a time). */
typedef enum { OVL_NONE, OVL_ALARM, OVL_TIMER, OVL_FIND, OVL_MESSAGE } overlay_t;
static overlay_t s_overlay;
static bool      s_swallow;        /* ignore the press that woke the screen */
static bool      s_synced_once;

/* ---- the letterbox -------------------------------------------------------- */
void app_post(app_evt_type_t type, int a, int b)
{
    app_evt_t e = { .type = type, .a = a, .b = b };
    if (s_q) {
        xQueueSend(s_q, &e, 0);
    }
}

void app_get_weather(weather_t *out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_weather;
    portEXIT_CRITICAL(&s_mux);
}

void app_get_message(char *out, int len)
{
    portENTER_CRITICAL(&s_mux);
    strlcpy(out, s_message, (size_t)len);
    portEXIT_CRITICAL(&s_mux);
}

const char *app_wake_reason(void) { return power_wake_reason_name(); }

/* ---- callbacks from the components: turn them into events ---------------- */
static void on_gnss(gnss_event_t e)
{
    switch (e) {
    case GNSS_EVT_FIX:         app_post(APP_EVT_GNSS_FIX, 0, 0); break;
    case GNSS_EVT_FIX_LOST:    app_post(APP_EVT_GNSS_LOST, 0, 0); break;
    case GNSS_EVT_TIME_SYNCED: app_post(APP_EVT_TIME_SYNCED, 1, 0); break;
    case GNSS_EVT_POWER:       app_post(APP_EVT_GNSS_POWER, 0, 0); break;
    }
}

static void on_motion(motion_event_t e)
{
    switch (e) {
    case MOTION_EVT_RAISE:      app_post(APP_EVT_RAISE, 0, 0); break;
    case MOTION_EVT_FLICK:      app_post(APP_EVT_FLICK, 0, 0); break;
    case MOTION_EVT_GOAL:       app_post(APP_EVT_STEP_GOAL, 0, 0); break;
    case MOTION_EVT_IDLE_NUDGE: app_post(APP_EVT_MOVE_NUDGE, 0, 0); break;
    case MOTION_EVT_NEW_DAY:    app_post(APP_EVT_NEW_DAY, 0, 0); break;
    case MOTION_EVT_CAL_PROGRESS: app_post(APP_EVT_CAL, 1, 0); break;
    case MOTION_EVT_CAL_DONE:   app_post(APP_EVT_CAL, 2, 0); break;
    case MOTION_EVT_CAL_FAILED: app_post(APP_EVT_CAL, 3, 0); break;
    }
}

static void on_battery(battery_event_t e)
{
    switch (e) {
    case BATTERY_EVT_LOW:         app_post(APP_EVT_BAT_LOW, 0, 0); break;
    case BATTERY_EVT_CRITICAL:    app_post(APP_EVT_BAT_CRITICAL, 0, 0); break;
    case BATTERY_EVT_CHARGING:    app_post(APP_EVT_CHARGING, 0, 0); break;
    case BATTERY_EVT_CHARGE_DONE: app_post(APP_EVT_CHARGE_DONE, 0, 0); break;
    }
}

/* "WEATHER 27 3 Partly cloudy" -> temp 27, code 3, text */
static void parse_weather(const char *arg)
{
    weather_t w = { .valid = true, .when = time(NULL) };
    int consumed = 0;
    if (sscanf(arg, "%d %d %n", &w.temp_c, &w.code, &consumed) >= 2) {
        strlcpy(w.text, arg + consumed, sizeof(w.text));
        portENTER_CRITICAL(&s_mux);
        s_weather = w;
        portEXIT_CRITICAL(&s_mux);
    }
}

static void on_ble(ble_event_t e, const char *arg)
{
    switch (e) {
    case BLE_EVT_CONNECTED:      app_post(APP_EVT_BLE_CONNECTED, 0, 0); break;
    case BLE_EVT_DISCONNECTED:   app_post(APP_EVT_BLE_DISCONNECTED, 0, 0); break;
    case BLE_EVT_FIND_START:     app_post(APP_EVT_FIND_START, 0, 0); break;
    case BLE_EVT_FIND_STOP:      app_post(APP_EVT_FIND_STOP, 0, 0); break;
    case BLE_EVT_TRACK_INTERVAL: app_post(APP_EVT_TRACK_CHANGED, 0, 0); break;
    case BLE_EVT_TIME_SET:       app_post(APP_EVT_TIME_SYNCED, 2, 0); break;
    case BLE_EVT_MARK:           app_post(APP_EVT_MARK_POSITION, 0, 0); break;
    case BLE_EVT_OTA_PROGRESS:   app_post(APP_EVT_OTA, 0, 0); break;
    case BLE_EVT_SETTINGS:       app_post(APP_EVT_SETTINGS, 1, 0); break;
    case BLE_EVT_GPS_DEMO:       app_post(APP_EVT_SETTINGS, 2, 0); break;
    case BLE_EVT_CAL_RAISE:      app_post(APP_EVT_CAL, 0, 0); break;
    case BLE_EVT_REBOOT:         app_post(APP_EVT_REBOOT, 0, 0); break;
    case BLE_EVT_SHUTDOWN:       app_post(APP_EVT_SHUTDOWN, 0, 0); break;
    case BLE_EVT_WEATHER:
        parse_weather(arg);
        app_post(APP_EVT_WEATHER, 0, 0);
        break;
    case BLE_EVT_NOTIFY:
        portENTER_CRITICAL(&s_mux);
        strlcpy(s_message, arg, sizeof(s_message));
        portEXIT_CRITICAL(&s_mux);
        app_post(APP_EVT_PHONE_MESSAGE, 0, 0);
        break;
    }
}

/* Buttons have their own queue (buttons.c); this tiny task forwards. */
static void button_forward_task(void *arg)
{
    QueueHandle_t bq = (QueueHandle_t)arg;
    button_event_t ev;
    while (true) {
        if (xQueueReceive(bq, &ev, portMAX_DELAY) == pdTRUE) {
            app_post(APP_EVT_BUTTON, ev.button, ev.type);
        }
    }
}

/* ---- helpers --------------------------------------------------------------- */
#define UI(call) do { if (lvgl_port_lock(0)) { call; lvgl_port_unlock(); } } while (0)

static void wake_screen(void)
{
    power_user_activity();
    if (!power_screen_is_on()) {
        power_screen(true);
    }
}

static void toast(const char *icon, const char *text, uint32_t color)
{
    if (power_screen_is_on()) {
        UI(ui_toast(icon, text, color));
    }
}

static void open_overlay(overlay_t o, int arg)
{
    s_overlay = o;
    wake_screen();
    switch (o) {
    case OVL_ALARM:   UI(ui_overlay_alarm(arg)); break;
    case OVL_TIMER:   UI(ui_overlay_timer_done()); break;
    case OVL_FIND:    UI(ui_overlay_find()); break;
    case OVL_MESSAGE: {
        char msg[96];
        app_get_message(msg, sizeof(msg));
        UI(ui_overlay_message(msg));
        break;
    }
    default: break;
    }
}

static void close_overlay(void)
{
    s_overlay = OVL_NONE;
    buzzer_stop();
    UI(ui_overlay_close());
}

/* ---- restart and off (1.4) ---------------------------------------------------
 * Both save the step count and battery history first, and show a message so
 * you can see the watch understood. */
static void restart_watch(void)
{
    wake_screen();
    UI(ui_toast(LV_SYMBOL_REFRESH, "Restarting", 0xFFB300));
    activity_save();
    battery_save();
    vTaskDelay(pdMS_TO_TICKS(800));
    esp_restart();
}

static void turn_off_watch(void)
{
    wake_screen();
    UI(ui_toast(LV_SYMBOL_POWER, "Turning off", 0xEF4444));
    buzzer_play(TUNE_DISCONNECT);            /* a short "goodbye" */
    vTaskDelay(pdMS_TO_TICKS(1200));         /* time to read it and hear it */
    power_shutdown();                        /* waits for the buttons to be let go */
}

/* ---- button handling ------------------------------------------------------- */
static void handle_button(button_id_t b, button_event_type_t t)
{
    power_user_activity();

    /* Both buttons held for 3 s: turn the watch off. Checked first, so it
     * works whatever is on the screen, even when the screen was off. */
    if (t == BTN_EVT_BOTH) {
        turn_off_watch();
    }

    /* Screen off: the first press only wakes the screen. */
    if (!power_screen_is_on()) {
        if (t == BTN_EVT_DOWN) {
            power_screen(true);
            s_swallow = true;
        }
        return;
    }
    if (s_swallow) {
        if (t == BTN_EVT_UP) {
            s_swallow = false;
        }
        return;
    }

    /* An overlay is showing: buttons answer it. */
    if (s_overlay != OVL_NONE) {
        if (t != BTN_EVT_SHORT && t != BTN_EVT_LONG) {
            return;
        }
        if (s_overlay == OVL_ALARM) {
            if (b == BTN_1 && t == BTN_EVT_SHORT) {
                alarm_snooze(5);
                close_overlay();
                toast(LV_SYMBOL_BELL, "Snoozed 5 min", 0xFFB300);
                return;
            }
            alarm_dismiss();
        }
        if (s_overlay == OVL_FIND) {
            ble_send_event("FOUND");
        }
        close_overlay();
        return;
    }

    UI(ui_handle_button(b, t));
}

/* ---- the big switch -------------------------------------------------------- */
static void handle_event(const app_evt_t *e)
{
    settings_t *st = settings_get();

    switch (e->type) {
    case APP_EVT_BUTTON:
        handle_button((button_id_t)e->a, (button_event_type_t)e->b);
        break;

    case APP_EVT_RAISE:
        if (!power_screen_is_on() && st->raise_to_wake) {
            wake_screen();
        }
        break;

    case APP_EVT_FLICK:
        if (s_overlay == OVL_MESSAGE) {
            close_overlay();
        }
        break;

    case APP_EVT_STEP_GOAL:
        buzzer_play(TUNE_GOAL);
        wake_screen();
        toast(LV_SYMBOL_OK, "Step goal reached!", 0x22C55E);
        break;

    case APP_EVT_MOVE_NUDGE:
        buzzer_play(TUNE_CHIME);
        wake_screen();
        toast(LV_SYMBOL_SHUFFLE, "Time to move!", 0x38BDF8);
        break;

    case APP_EVT_GNSS_FIX:
        if (power_screen_is_on()) {
            buzzer_play(TUNE_GPS_FIX);
            toast(LV_SYMBOL_GPS, "GPS fix", 0x22C55E);
        }
        ble_status_changed();
        break;

    case APP_EVT_GNSS_LOST:
    case APP_EVT_GNSS_POWER:
        ble_status_changed();
        break;

    case APP_EVT_TIME_SYNCED:
        if (!s_synced_once || e->a == 2) {
            toast(LV_SYMBOL_REFRESH, e->a == 1 ? "Clock set by GPS" : "Clock set by phone", 0x22C55E);
        }
        s_synced_once = true;
        break;

    case APP_EVT_BAT_LOW:
        buzzer_play(TUNE_ERROR);
        wake_screen();
        toast(LV_SYMBOL_BATTERY_1, "Battery low", 0xEF4444);
        break;

    case APP_EVT_BAT_CRITICAL:
        ESP_LOGW(TAG, "battery critical: sleeping until charged");
        UI(ui_toast(LV_SYMBOL_BATTERY_EMPTY, "Battery empty", 0xEF4444));
        vTaskDelay(pdMS_TO_TICKS(1500));
        power_deep_sleep_now(false);
        break;

    case APP_EVT_CHARGING:
        wake_screen();
        toast(LV_SYMBOL_CHARGE, "Charging", 0x22C55E);
        break;

    case APP_EVT_CHARGE_DONE:
        toast(LV_SYMBOL_BATTERY_FULL, "Charger off", 0xFFB300);
        break;

    case APP_EVT_BLE_CONNECTED:
        buzzer_play(TUNE_CONNECT);
        toast(LV_SYMBOL_BLUETOOTH, "Phone connected", 0x38BDF8);
        break;

    case APP_EVT_BLE_DISCONNECTED:
        buzzer_play(TUNE_DISCONNECT);
        toast(LV_SYMBOL_BLUETOOTH, "Phone disconnected", 0x9CA3AF);
        if (s_overlay == OVL_FIND) {
            close_overlay();
        }
        gnss_request(GNSS_USER_PHONE, false);
        break;

    case APP_EVT_FIND_START:
        open_overlay(OVL_FIND, 0);
        buzzer_play(TUNE_FIND);
        break;

    case APP_EVT_FIND_STOP:
        if (s_overlay == OVL_FIND) {
            close_overlay();
        }
        break;

    case APP_EVT_PHONE_MESSAGE:
        open_overlay(OVL_MESSAGE, 0);
        buzzer_play(TUNE_CHIME);
        break;

    case APP_EVT_WEATHER:
        break;                          /* the watch face reads it */

    case APP_EVT_TRACK_CHANGED:
        logger_settings_changed();
        toast(LV_SYMBOL_GPS, st->track_interval_s ? "Logging on" : "Logging off", 0xFFB300);
        break;

    case APP_EVT_MARK_POSITION:
        logger_mark_now();
        toast(LV_SYMBOL_GPS, "Saving position...", 0xFFB300);
        break;

    case APP_EVT_LOGGED:
        toast(LV_SYMBOL_SAVE, "Location saved", 0x22C55E);
        ble_status_changed();
        break;

    case APP_EVT_ALARM:
        open_overlay(OVL_ALARM, e->a);
        buzzer_play(TUNE_ALARM);
        break;

    case APP_EVT_TIMER_DONE:
        open_overlay(OVL_TIMER, 0);
        buzzer_play(TUNE_TIMER);
        break;

    case APP_EVT_CHIME:
        buzzer_play(TUNE_CHIME);
        break;

    case APP_EVT_SETTINGS:
        app_apply_settings();
        if (e->a == 2) {
            toast(LV_SYMBOL_GPS, gnss_is_simulation() ? "GPS demo ON" : "GPS demo off", 0xFFB300);
        } else if (e->a == 1) {
            toast(LV_SYMBOL_SETTINGS, "Settings from phone", 0x38BDF8);
        }
        break;

    case APP_EVT_CAL: {
        raise_cal_status_t cs;
        motion_cal_status(&cs);
        char ev[24];
        if (e->a == 0) {                         /* the phone asked to calibrate */
            wake_screen();
            UI(ui_open_raise_calibration());
            ble_send_event("CAL START");
        } else if (e->a == 1) {
            buzzer_beep(1760, 90);
            snprintf(ev, sizeof(ev), "CAL %u/%u", cs.practice_done, CAL_PRACTICE_COUNT);
            ble_send_event(ev);
        } else if (e->a == 2) {
            buzzer_play(TUNE_OK);
            ble_send_event("CAL DONE");
        } else {
            buzzer_play(TUNE_ERROR);
            ble_send_event("CAL FAILED");
        }
        break;
    }

    case APP_EVT_REBOOT:                     /* from the app (1.4) */
        restart_watch();
        break;

    case APP_EVT_SHUTDOWN:                   /* from the app (1.4) */
        turn_off_watch();
        break;

    case APP_EVT_NEW_DAY:
    case APP_EVT_OTA:
        break;
    }
}

/* ---- settings -> hardware --------------------------------------------------- */
void app_apply_settings(void)
{
    settings_t *st = settings_get();
    buzzer_set_muted(st->muted);
    buzzer_set_volume(st->volume);
    timekeeper_set_tz(st->tz_offset_min);
    activity_set_profile(st->step_goal, st->height_cm, st->weight_kg);
    motion_set_raise_sensitivity(st->raise_sens);
    motion_set_rotation(st->rotation);
    power_apply_mode();                  /* CPU speed, motion sensor, brightness cap */
    logger_settings_changed();           /* Low power mode pauses location logging   */
    if (st->ble_mode == BLE_MODE_OFF) {
        ble_set_advertising(false);
    } else if (st->ble_mode == BLE_MODE_ALWAYS || power_profile()->ble_always || power_screen_is_on()) {
        ble_set_advertising(true);
    }
    /* smooth = full CPU speed while the screen is on; never in Low power */
    display_set_smooth(!st->display_eco && st->power_mode != POWER_LOW);
    UI({ display_set_rotation(st->rotation); display_show_fps(st->fps_overlay); ui_refresh_settings(); });
    ble_config_changed();
}

/* ---- app_main ---------------------------------------------------------------- */
void app_main(void)
{
    /* 1.4: if the watch was turned OFF, this goes straight back to sleep
     * unless both buttons are held. Must come before anything else. */
    bool switched_on = power_off_check();
    wake_reason_t wake = power_wake_reason();
    ESP_LOGI(TAG, "BEEWATCH MK-2 full firmware, wake reason: %s", power_wake_reason_name());

    s_q = xQueueCreate(24, sizeof(app_evt_t));

    /* Power management: 80-240 MHz, nap whenever possible. */
    const esp_pm_config_t pm = {
        .max_freq_mhz = 240, .min_freq_mhz = 80, .light_sleep_enable = true,
    };
    esp_pm_configure(&pm);

    /* Settings, clock, sound, files. */
    ESP_ERROR_CHECK(settings_init());
    settings_t *st = settings_get();
    timekeeper_init(st->tz_offset_min);
    power_usage_boot();                  /* add the deep-sleep time to today's usage */
    buzzer_init();
    buzzer_set_muted(st->muted);
    buzzer_set_volume(st->volume);
    tracklog_init();
    clockapps_init();

    /* Display first (dark), so a fault there is obvious on the serial log. */
    /* 1.3.0: the screen link runs at 80 MHz for smooth animation. If a
     * particular panel shows noise at that speed, Settings > Display speed
     * picks 40 MHz; holding BTN2 while the watch starts does the same for
     * this one boot (a way back if the screen is unreadable). */
    gpio_set_direction(BOARD_BTN2, GPIO_MODE_INPUT);
    gpio_set_pull_mode(BOARD_BTN2, GPIO_PULLUP_ONLY);
    vTaskDelay(pdMS_TO_TICKS(2));
    bool btn2_held = gpio_get_level(BOARD_BTN2) == 0;
    bool turbo = !st->spi_safe && !btn2_held;
    if (btn2_held) ESP_LOGW(TAG, "BTN2 held at start: safe 40 MHz screen speed");
    ESP_ERROR_CHECK(display_init(turbo));

    /* Hardware services. A missing sensor must not stop the watch. */
    if (motion_init(on_motion) != ESP_OK) {
        ESP_LOGE(TAG, "motion sensor unavailable");
    }
    activity_set_profile(st->step_goal, st->height_cm, st->weight_kg);
    power_apply_mode();
    motion_set_raise_sensitivity(st->raise_sens);
    motion_set_rotation(st->rotation);
    display_set_smooth(!st->display_eco && st->power_mode != POWER_LOW);
    if (lvgl_port_lock(0)) {
        display_set_rotation(st->rotation);
        display_show_fps(st->fps_overlay);   /* LVGL shows it by default */
        lvgl_port_unlock();
    }
    battery_init(on_battery);
    gnss_init(on_gnss);
    ble_init(on_ble);          /* mode "Off" simply never advertises */
    logger_init();

    /* Decide: screen on, or a dark ("headless") wake-up? */
    bool screen = true;
    if (wake == WAKE_TIMER) {
        screen = false;
    } else if (wake == WAKE_MOTION) {
        screen = st->raise_to_wake && motion_woke_by_raise();
    }

    if (lvgl_port_lock(0)) {
        ui_init(wake == WAKE_POWER_ON);
        lvgl_port_unlock();
    }

    if (screen) {
        power_screen(true);
        if (wake == WAKE_POWER_ON) {
            if (esp_reset_reason() == ESP_RST_POWERON || switched_on) {
                buzzer_play(TUNE_POWER_ON);         /* power-on melody */
            }
            vTaskDelay(pdMS_TO_TICKS(1800));         /* enjoy the splash      */
            UI(ui_go_home());
        }
    } else {
        display_power(false);
        power_set_headless(true);
    }
    if (st->ble_mode == BLE_MODE_ALWAYS ||
        (st->ble_mode == BLE_MODE_AUTO && (screen || power_profile()->ble_always))) {
        ble_set_advertising(true);
    }

    /* Everything started: this firmware is good, cancel any OTA rollback. */
    esp_ota_mark_app_valid_cancel_rollback();

    QueueHandle_t bq;
    ESP_ERROR_CHECK(buttons_init(&bq));
    xTaskCreate(button_forward_task, "btn_fwd", 2048, bq, 8, NULL);

    ESP_LOGI(TAG, "ready");

    /* ---- the event loop ---- */
    int64_t next_tick = esp_timer_get_time();
    uint32_t last_steps = 0;
    while (true) {
        app_evt_t e;
        int64_t wait_us = next_tick - esp_timer_get_time();
        TickType_t wait = wait_us > 0 ? pdMS_TO_TICKS(wait_us / 1000) + 1 : 0;
        if (xQueueReceive(s_q, &e, wait) == pdTRUE) {
            handle_event(&e);
        }
        if (esp_timer_get_time() < next_tick) {
            continue;
        }
        next_tick += 1000000;

        /* ---- once a second ---- */
        power_usage_tick();
        clockapps_tick();
        logger_tick();

        activity_t act;
        activity_get(&act);
        if (act.steps_today != last_steps) {
            last_steps = act.steps_today;
            power_extend_headless();             /* walking: stay awake */
        }

        bool keep = s_overlay == OVL_ALARM || s_overlay == OVL_TIMER || s_overlay == OVL_FIND ||
                    ble_ota_progress() >= 0;
        if (lvgl_port_lock(0)) {
            keep |= ui_wants_awake();
            lvgl_port_unlock();
        }
        power_keep_screen_on(keep);
        power_tick();
    }
}
