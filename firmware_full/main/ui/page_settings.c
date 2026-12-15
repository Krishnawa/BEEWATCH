/*
 * =============================================================================
 *  page_settings.c
 * =============================================================================
 *  BTN2 short : next setting
 *  BTN2 long  : change it (or run it, for actions)
 *  Everything is saved to flash immediately.
 * =============================================================================
 */
#include "ui_priv.h"
#include "settings.h"
#include "display.h"
#include "buzzer.h"
#include "timekeeper.h"
#include "motion.h"
#include "tracklog.h"
#include "logger.h"
#include "ble.h"
#include "app.h"
#include "gnss.h"

#include <stdlib.h>
#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"

typedef enum {
    S_POWER, S_BRIGHT, S_FACE, S_THEME, S_SMOOTH, S_FPS, S_SPI, S_ROTATE, S_TIMEOUT, S_SLEEP, S_RAISE, S_RAISE_CAL, S_SOUND, S_VOLUME,
    S_CHIME, S_24H, S_TZ, S_BLE, S_GOAL, S_GPSSYNC, S_SYNC_NOW, S_GPS_DEMO, S_RESET_STEPS,
    S_CLEAR_LOG, S_ABOUT, S_RESTART,
    S_COUNT
} item_t;

static const char *NAMES[S_COUNT] = {
    "Power mode", "Brightness", "Watch face", "Theme colour", "Animation", "FPS counter",
    "Display speed", "Rotate screen", "Screen timeout",
    "Deep sleep after", "Raise to wake", "Calibrate raise", "Sound", "Volume", "Hourly chime", "24-hour clock",
    "Time zone", "Bluetooth", "Step goal", "GPS clock sync", "Sync clock now", "GPS demo",
    "Reset steps", "Clear location log", "About", "Restart",
};

static const uint8_t  BRIGHT[]  = { 10, 25, 40, 60, 80, 100 };
static const uint8_t  TIMEOUT[] = { 5, 8, 15, 30, 60 };
static const uint16_t SLEEP[]   = { 0, 15, 30, 60, 300 };
static const uint8_t  VOLUME[]  = { 10, 25, 40, 60, 80, 100 };
#define N(a) (int)(sizeof(a) / sizeof(a[0]))

static int s_sel;
static lv_obj_t *s_prev, *s_name, *s_value, *s_next, *s_idx, *s_card;

static void build(lv_obj_t *scr)
{
    ui_label(scr, F14, C_MUTED, 0, -96, LV_SYMBOL_SETTINGS "  SETTINGS");
    s_prev = ui_label(scr, F14, 0x4B5563, 0, -62, "");
    s_card = ui_box(scr, 200, 84, C_CARD, 20);
    lv_obj_center(s_card);
    s_name = ui_label(s_card, F16, C_MUTED, 0, -18, "");
    s_value = ui_label(s_card, F24, C_HONEY, 0, 14, "");
    lv_label_set_long_mode(s_value, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_value, 190);
    s_next = ui_label(scr, F14, 0x4B5563, 0, 62, "");
    s_idx = ui_label(scr, F12, C_MUTED, 0, 88, "");
}

static int find8(const uint8_t *arr, int n, uint8_t v)
{
    for (int i = 0; i < n; i++) if (arr[i] >= v) return i;
    return n - 1;
}

static void value_text(item_t i, char *out, size_t len)
{
    settings_t *s = settings_get();
    static const char *FACES[] = { "Analog", "Digital", "Hybrid", "Chrono", "Info" };
    static const char *ROT[] = { "Normal", "90\xC2\xB0", "180\xC2\xB0", "270\xC2\xB0" };
    static const char *SENS[] = { "Low", "Normal", "High" };
    static const char *THEMES[] = { "Honey", "Sky", "Mint", "Pink", "Violet", "Teal" };
    static const char *BLE[] = { "Off", "Auto", "Always on" };
    switch (i) {
    case S_BRIGHT:   snprintf(out, len, "%u %%", s->brightness); break;
    case S_FACE:     snprintf(out, len, "%s", FACES[s->face % FACE_COUNT]); break;
    case S_ROTATE:   snprintf(out, len, "%s", ROT[s->rotation & 3]); break;
    case S_POWER: {
        static const char *PM[] = { "Normal", "Performance", "Low power" };
        snprintf(out, len, "%s", PM[s->power_mode % POWER_MODE_COUNT]);
        break;
    }
    case S_RAISE_CAL: {
        raise_cal_status_t cs;
        motion_cal_status(&cs);
        snprintf(out, len, "%s", cs.calibrated ? "Done (redo)" : "Not yet");
        break;
    }
    case S_VOLUME:   snprintf(out, len, "%u %%", s->volume); break;
    case S_SMOOTH:
        if (s->power_mode == POWER_LOW) snprintf(out, len, "Eco (Low power)");
        else snprintf(out, len, "%s", s->display_eco ? "Eco" : "Smooth");
        break;
    case S_FPS:      snprintf(out, len, "%s", s->fps_overlay ? "Shown" : "Hidden"); break;
    case S_SPI:      snprintf(out, len, "%s", s->spi_safe ? "40 MHz (safe)" : "80 MHz (fast)"); break;
    case S_GPS_DEMO: snprintf(out, len, "%s", gnss_is_simulation() ? "On" : "Off"); break;
    case S_THEME:    snprintf(out, len, "%s", THEMES[s->accent % 6]); break;
    case S_TIMEOUT:  snprintf(out, len, "%u s", s->screen_timeout_s); break;
    case S_SLEEP:
        if (s->deep_sleep_s == 0) snprintf(out, len, "Never");
        else if (s->deep_sleep_s < 60) snprintf(out, len, "%u s", s->deep_sleep_s);
        else snprintf(out, len, "%u min", s->deep_sleep_s / 60);
        break;
    case S_RAISE:
        if (s->raise_to_wake) snprintf(out, len, "On, %s", SENS[s->raise_sens % 3]);
        else                  snprintf(out, len, "Off");
        break;
    case S_SOUND:    snprintf(out, len, "%s", s->muted ? "Muted" : "On"); break;
    case S_CHIME:    snprintf(out, len, "%s", s->hourly_chime ? "On" : "Off"); break;
    case S_24H:      snprintf(out, len, "%s", s->time_24h ? "24 h" : "12 h"); break;
    case S_TZ:       snprintf(out, len, "UTC%c%02d:%02d", s->tz_offset_min < 0 ? '-' : '+',
                              abs(s->tz_offset_min) / 60, abs(s->tz_offset_min) % 60); break;
    case S_BLE:      snprintf(out, len, "%s", BLE[s->ble_mode % 3]); break;
    case S_GOAL:     snprintf(out, len, "%u steps", s->step_goal); break;
    case S_GPSSYNC:  snprintf(out, len, "%s", s->gps_daily_sync ? "Daily" : "Off"); break;
    case S_SYNC_NOW: snprintf(out, len, "src: %s", timekeeper_source_name()); break;
    case S_RESET_STEPS: snprintf(out, len, "hold BTN2"); break;
    case S_CLEAR_LOG: snprintf(out, len, "%lu points", (unsigned long)tracklog_count()); break;
    case S_ABOUT:    snprintf(out, len, "v%s", esp_app_get_description()->version); break;
    case S_RESTART:  snprintf(out, len, "hold BTN2"); break;
    default:         out[0] = '\0';
    }
}

static void update(void)
{
    char v[40];
    lv_label_set_text(s_prev, NAMES[(s_sel + S_COUNT - 1) % S_COUNT]);
    lv_label_set_text(s_name, NAMES[s_sel]);
    value_text((item_t)s_sel, v, sizeof(v));
    lv_label_set_text(s_value, v);
    lv_obj_set_style_text_color(s_value, HEX(ui_accent()), 0);
    lv_label_set_text(s_next, NAMES[(s_sel + 1) % S_COUNT]);
    lv_label_set_text_fmt(s_idx, "%d / %d   hold BTN2 to change", s_sel + 1, S_COUNT);
}

static void change(void)
{
    settings_t *s = settings_get();
    switch ((item_t)s_sel) {
    case S_BRIGHT:
        s->brightness = BRIGHT[(find8(BRIGHT, N(BRIGHT), s->brightness) + 1) % N(BRIGHT)];
        break;
    case S_FACE:    s->face = (uint8_t)((s->face + 1) % FACE_COUNT); break;
    case S_THEME:   s->accent = (uint8_t)((s->accent + 1) % 6); break;
    case S_TIMEOUT:
        s->screen_timeout_s = TIMEOUT[(find8(TIMEOUT, N(TIMEOUT), s->screen_timeout_s) + 1) % N(TIMEOUT)];
        break;
    case S_SLEEP: {
        int i = 0;
        while (i < N(SLEEP) && SLEEP[i] != s->deep_sleep_s) i++;
        s->deep_sleep_s = SLEEP[(i + 1) % N(SLEEP)];
        break;
    }
    case S_ROTATE:  s->rotation = (uint8_t)((s->rotation + 1) & 3); break;
    case S_SMOOTH:  s->display_eco = !s->display_eco; break;
    case S_FPS:     s->fps_overlay = !s->fps_overlay; break;
    case S_SPI:     /* the SPI clock is set when the screen starts: restart */
        s->spi_safe = !s->spi_safe;
        settings_save();
        ble_config_changed();
        esp_restart();
        return;
    case S_POWER:   /* Normal -> Performance -> Low power -> Normal */
        s->power_mode = (uint8_t)((s->power_mode + 1) % POWER_MODE_COUNT);
        break;
    case S_RAISE_CAL:
        ui_open_raise_calibration();
        return;
    case S_RAISE:   /* Off -> Low -> Normal -> High -> Off */
        if (!s->raise_to_wake)       { s->raise_to_wake = true; s->raise_sens = 0; }
        else if (s->raise_sens < 2)  { s->raise_sens++; }
        else                         { s->raise_to_wake = false; s->raise_sens = 1; }
        break;
    case S_SOUND:   s->muted = !s->muted; break;
    case S_VOLUME:
        s->volume = VOLUME[(find8(VOLUME, N(VOLUME), s->volume) + 1) % N(VOLUME)];
        buzzer_set_volume(s->volume);
        buzzer_play(TUNE_CLICK);            /* hear the new loudness */
        break;
    case S_GPS_DEMO:
        gnss_set_simulation(!gnss_is_simulation());
        ui_toast(LV_SYMBOL_GPS, gnss_is_simulation() ? "Demo on: open GPS page"
                                                     : "Real GPS", C_HONEY);
        ble_config_changed();
        return;
    case S_CHIME:   s->hourly_chime = !s->hourly_chime; break;
    case S_24H:     s->time_24h = !s->time_24h; break;
    case S_TZ:
        s->tz_offset_min = (int16_t)(s->tz_offset_min + 30);
        if (s->tz_offset_min > 840) s->tz_offset_min = -720;
        break;
    case S_BLE:
        s->ble_mode = (uint8_t)((s->ble_mode + 1) % 3);
        break;
    case S_GOAL:
        s->step_goal = (uint16_t)(s->step_goal >= 20000 ? 4000 : s->step_goal + 1000);
        break;
    case S_GPSSYNC: s->gps_daily_sync = !s->gps_daily_sync; break;
    case S_SYNC_NOW:
        logger_sync_time_now();
        ui_toast(LV_SYMBOL_GPS, "Go outside: syncing", C_HONEY);
        return;
    case S_RESET_STEPS:
        activity_reset_today();
        ui_toast(LV_SYMBOL_OK, "Steps reset", C_GREEN);
        return;
    case S_CLEAR_LOG:
        tracklog_clear();
        ui_toast(LV_SYMBOL_TRASH, "Log cleared", C_GREEN);
        return;
    case S_ABOUT: {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s, up %llus, %uk free", app_wake_reason(),
                 (unsigned long long)(esp_timer_get_time() / 1000000),
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_DEFAULT) / 1024));
        ui_toast(LV_SYMBOL_SETTINGS, buf, C_MUTED);
        return;
    }
    case S_RESTART:
        esp_restart();
        return;
    default:
        return;
    }
    settings_save();
    app_apply_settings();          /* volume, rotation, brightness ... + tell the phone */
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (b != BTN_2) return false;
    if (t == BTN_EVT_SHORT) {
        s_sel = (s_sel + 1) % S_COUNT;
    } else if (t == BTN_EVT_LONG) {
        change();
    } else {
        return false;
    }
    update();
    return true;
}

const ui_page_t page_settings = {
    .title = "Settings", .icon = LV_SYMBOL_SETTINGS,
    .build = build, .update = update, .button = button,
};
