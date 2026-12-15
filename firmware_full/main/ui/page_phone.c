/*
 * =============================================================================
 *  page_phone.c  -  Bluetooth link and the location logger
 * =============================================================================
 *  BTN2 short : logging interval  Off -> 1 -> 5 -> 15 -> 30 -> 60 min
 *  BTN2 long  : "find my phone" (the app rings the phone)
 * =============================================================================
 */
#include "ui_priv.h"
#include "settings.h"
#include "tracklog.h"
#include "ble.h"
#include "logger.h"
#include "app.h"

#include <time.h>

static const uint16_t INTERVALS[] = { 0, 60, 300, 900, 1800, 3600 };
#define NINT (int)(sizeof(INTERVALS) / sizeof(INTERVALS[0]))

static lv_obj_t *s_ring, *s_icon, *s_state, *s_interval, *s_points, *s_last, *s_ota;

static void build(lv_obj_t *scr)
{
    s_ring = ui_ring(scr, 232, 6, C_BLUE, C_DIM, 100);
    ui_label(scr, F14, C_MUTED, 0, -86, "PHONE & TRACKING");
    s_icon = ui_label(scr, F36, C_MUTED, 0, -50, LV_SYMBOL_BLUETOOTH);
    s_state = ui_label(scr, F16, C_TEXT, 0, -16, "");
    s_interval = ui_label(scr, F20, C_HONEY, 0, 14, "");
    s_points = ui_label(scr, F14, C_MUTED, 0, 40, "");
    s_last = ui_label(scr, F12, C_MUTED, 0, 60, "");
    s_ota = ui_label(scr, F14, C_PURPLE, 0, 84, "");
}

static void update(void)
{
    settings_t *st = settings_get();
    bool conn = ble_is_connected();
    uint32_t col = conn ? C_BLUE : ble_is_advertising() ? 0x0E7490 : C_MUTED;
    lv_obj_set_style_text_color(s_icon, HEX(col), 0);
    lv_obj_set_style_arc_color(s_ring, HEX(col), LV_PART_INDICATOR);
    lv_arc_set_value(s_ring, conn ? 100 : ble_is_advertising() ? 50 : 0);
    lv_label_set_text(s_state, conn ? "Phone connected" :
                               st->ble_mode == BLE_MODE_OFF ? "Bluetooth off" :
                               ble_is_advertising() ? "Waiting for the app..." : "Bluetooth asleep");

    if (st->track_interval_s == 0) lv_label_set_text(s_interval, "Logging OFF");
    else lv_label_set_text_fmt(s_interval, LV_SYMBOL_GPS " every %u min", st->track_interval_s / 60);

    lv_label_set_text_fmt(s_points, "%lu points stored", (unsigned long)tracklog_count());
    time_t last = logger_last_point();
    if (last > 0) {
        struct tm t;
        localtime_r(&last, &t);
        lv_label_set_text_fmt(s_last, "last %02d:%02d  %02d/%02d", t.tm_hour, t.tm_min, t.tm_mday, t.tm_mon + 1);
    } else {
        lv_label_set_text(s_last, "no point yet");
    }
    int ota = ble_ota_progress();
    if (ota >= 0) lv_label_set_text_fmt(s_ota, "Updating firmware %d%%", ota);
    else          lv_label_set_text(s_ota, "BTN2 interval   hold: find phone");
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (b != BTN_2) return false;
    settings_t *st = settings_get();
    if (t == BTN_EVT_SHORT) {
        int i = 0;
        while (i < NINT && INTERVALS[i] != st->track_interval_s) i++;
        st->track_interval_s = INTERVALS[(i + 1) % NINT];
        settings_save();
        app_post(APP_EVT_TRACK_CHANGED, 0, 0);
        update();
        return true;
    }
    if (t == BTN_EVT_LONG) {
        if (ble_is_connected()) {
            ble_send_event("FINDPHONE");
            ui_toast(LV_SYMBOL_CALL, "Ringing your phone", C_BLUE);
        } else {
            ble_set_advertising(true);
            ui_toast(LV_SYMBOL_WARNING, "Phone not connected", C_RED);
        }
        return true;
    }
    return false;
}

static void enter(void)
{
    if (settings_get()->ble_mode != BLE_MODE_OFF) {
        ble_set_advertising(true);      /* opening this page makes us visible */
    }
}

const ui_page_t page_phone = {
    .title = "Phone", .icon = LV_SYMBOL_BLUETOOTH,
    .build = build, .enter = enter, .update = update, .button = button,
};
