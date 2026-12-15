/*
 * =============================================================================
 *  page_face.c  -  the watch faces: ANALOG, DIGITAL, HYBRID and ADVENTURE
 * =============================================================================
 *  BTN2 short : next face style (remembered in Settings)
 *  BTN2 long  : flashlight (white screen, full brightness) on/off
 *
 *  Around the edge: the step-goal ring (accent colour, fills up as you walk).
 *  Top: Bluetooth / GPS / alarm icons. Bottom: steps, battery, weather.
 *  ADVENTURE is a dashboard of its own (face_adventure.c) and keeps the GPS
 *  on while it is showing.
 * =============================================================================
 */
#include "ui_priv.h"
#include "settings.h"
#include "timekeeper.h"
#include "motion.h"
#include "battery.h"
#include "gnss.h"
#include "ble.h"
#include "app.h"
#include "display.h"
#include "clockapps.h"

#include <math.h>
#include <string.h>
#include <time.h>

static const char *DAYS[] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
static const char *MONTHS[] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };

static lv_obj_t *s_scr;
static lv_obj_t *s_steps_ring, *s_bat_ring;
static lv_obj_t *s_icons;                       /* status icon row */
static lv_obj_t *s_analog, *s_digital, *s_adv;   /* the layers      */
static bool      s_shown;                        /* page visible    */
/* analog */
static lv_obj_t *s_hand_h, *s_hand_m, *s_hand_s, *s_date_a, *s_info_l, *s_info_r, *s_info_b;
static lv_point_precise_t s_pts_h[2], s_pts_m[2], s_pts_s[2];
static lv_obj_t *s_hybrid_time;
/* digital */
static lv_obj_t *s_d_time, *s_d_sec, *s_d_ampm, *s_d_date, *s_d_steps, *s_d_bat, *s_d_wx;
/* flashlight */
static lv_obj_t *s_light;
static uint8_t   s_saved_brightness;

static lv_obj_t *make_layer(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, 240, 240);
    lv_obj_center(o);
    lv_obj_set_scrollable(o, false); lv_obj_set_clickable(o, false);
    return o;
}

static lv_obj_t *make_hand(lv_obj_t *parent, lv_point_precise_t *pts, int width, uint32_t color)
{
    lv_obj_t *l = lv_line_create(parent);
    pts[0].x = pts[1].x = 120;
    pts[0].y = pts[1].y = 120;
    lv_line_set_points(l, pts, 2);
    lv_obj_set_style_line_width(l, width, 0);
    lv_obj_set_style_line_color(l, HEX(color), 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_obj_set_pos(l, 0, 0);
    return l;
}

/* angle in degrees, 0 = 12 o'clock, clockwise. tail = length behind centre */
static void set_hand(lv_obj_t *l, lv_point_precise_t *pts, float deg, int len, int tail)
{
    float r = deg * 3.14159265f / 180.0f;
    float sx = sinf(r), cy = -cosf(r);
    pts[0].x = (lv_value_precise_t)(120 - sx * tail);
    pts[0].y = (lv_value_precise_t)(120 - cy * tail);
    pts[1].x = (lv_value_precise_t)(120 + sx * len);
    pts[1].y = (lv_value_precise_t)(120 + cy * len);
    lv_line_set_points(l, pts, 2);
}

static void build_analog(lv_obj_t *layer)
{
    /* Tick marks: 60 small ones, every 5th one longer. */
    lv_obj_t *sc = lv_scale_create(layer);
    lv_obj_set_size(sc, 214, 214);
    lv_obj_center(sc);
    lv_scale_set_mode(sc, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_range(sc, 0, 60);
    lv_scale_set_total_tick_count(sc, 61);
    lv_scale_set_major_tick_every(sc, 5);
    lv_scale_set_angle_range(sc, 360);
    lv_scale_set_rotation(sc, 270);
    lv_scale_set_label_show(sc, false);
    lv_obj_set_style_length(sc, 4, LV_PART_ITEMS);
    lv_obj_set_style_length(sc, 11, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(sc, 1, LV_PART_ITEMS);
    lv_obj_set_style_line_width(sc, 3, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(sc, HEX(0x4B5563), LV_PART_ITEMS);
    lv_obj_set_style_line_color(sc, HEX(C_TEXT), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(sc, 0, LV_PART_MAIN);

    ui_label(layer, F20, C_TEXT, 0, -78, "12");
    ui_label(layer, F20, C_MUTED, 80, 0, "3");
    ui_label(layer, F20, C_MUTED, 0, 80, "6");
    ui_label(layer, F20, C_MUTED, -80, 0, "9");

    /* complications */
    s_date_a = ui_label(layer, F14, ui_accent(), 0, -46, "MON 1");
    s_info_l = ui_label(layer, F12, C_MUTED, -44, 2, "");
    s_info_r = ui_label(layer, F12, C_MUTED, 44, 2, "");
    s_info_b = ui_label(layer, F14, C_TEXT, 0, 46, "");
    s_hybrid_time = ui_label(layer, F16, C_TEXT, 0, 46, "");
    lv_obj_set_hidden(s_hybrid_time, true);

    s_hand_h = make_hand(layer, s_pts_h, 7, C_TEXT);
    s_hand_m = make_hand(layer, s_pts_m, 5, 0xD1D5DB);
    s_hand_s = make_hand(layer, s_pts_s, 2, ui_accent());
    ui_dot(layer, 12, C_TEXT, 0, 0);
    ui_dot(layer, 6, ui_accent(), 0, 0);
}

static void build_digital(lv_obj_t *layer)
{
    s_d_date = ui_label(layer, F16, C_MUTED, 0, -62, "MON 1 JAN");
    s_d_time = ui_label(layer, F48, C_TEXT, -8, -12, "12:00");
    /* Make the big digits 1.4x larger (LVGL scales the rendered label). */
    lv_obj_set_style_transform_scale(s_d_time, 358, 0);
    lv_obj_set_style_transform_pivot_x(s_d_time, lv_pct(50), 0);
    lv_obj_set_style_transform_pivot_y(s_d_time, lv_pct(50), 0);
    s_d_sec  = ui_label(layer, F24, ui_accent(), 86, -2, "00");
    s_d_ampm = ui_label(layer, F12, C_MUTED, 86, -24, "");
    s_d_steps = ui_label(layer, F14, C_TEXT, -46, 44, "");
    s_d_bat   = ui_label(layer, F14, C_TEXT, 46, 44, "");
    s_d_wx    = ui_label(layer, F14, C_MUTED, 0, 70, "");
}

static void build(lv_obj_t *scr)
{
    s_scr = scr;
    lv_obj_set_style_bg_color(scr, HEX(0x15171E), 0);
    lv_obj_set_style_bg_grad_color(scr, HEX(0x000000), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);

    s_steps_ring = ui_ring(scr, 238, 5, ui_accent(), 0x1C1F26, 1000);
    s_bat_ring = lv_arc_create(scr);               /* thin battery arc, lower left */
    lv_obj_set_size(s_bat_ring, 224, 224);
    lv_obj_center(s_bat_ring);
    lv_arc_set_rotation(s_bat_ring, 100);
    lv_arc_set_bg_angles(s_bat_ring, 0, 70);
    lv_arc_set_range(s_bat_ring, 0, 100);
    lv_obj_remove_style(s_bat_ring, NULL, LV_PART_KNOB);
    lv_obj_set_clickable(s_bat_ring, false);
    lv_obj_set_style_arc_width(s_bat_ring, 3, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_bat_ring, 3, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_bat_ring, HEX(0x1C1F26), LV_PART_MAIN);

    s_analog = make_layer(scr);
    build_analog(s_analog);
    s_digital = make_layer(scr);
    build_digital(s_digital);
    s_adv = make_layer(scr);
    adv_build(s_adv);

    s_icons = ui_label(scr, F14, C_MUTED, 0, -100, "");
    lv_label_set_recolor(s_icons, true);

    s_light = ui_box(scr, 240, 240, 0xFFFFFF, 120);
    lv_obj_center(s_light);
    lv_obj_set_hidden(s_light, true);
}

static void apply_style(void)
{
    uint8_t f = settings_get()->face;
    bool digital = (f == FACE_DIGITAL);
    bool adv = (f == FACE_ADVENTURE);
    lv_obj_set_hidden(s_analog, digital || adv);
    lv_obj_set_hidden(s_digital, !digital);
    lv_obj_set_hidden(s_adv, !adv);
    lv_obj_set_hidden(s_steps_ring, adv);
    lv_obj_set_hidden(s_bat_ring, adv);
    lv_obj_set_hidden(s_icons, adv);
    /* the adventure dash needs live GPS, the others do not */
    gnss_request(GNSS_USER_FACE, adv && s_shown);
    bool hybrid = (f == FACE_HYBRID);
    if (hybrid) {
        lv_obj_set_hidden(s_hybrid_time, false);
        lv_obj_set_hidden(s_info_b, true);
    } else {
        lv_obj_set_hidden(s_hybrid_time, true);
        lv_obj_set_hidden(s_info_b, false);
    }
    /* accent may have changed in Settings */
    lv_obj_set_style_arc_color(s_steps_ring, HEX(ui_accent()), LV_PART_INDICATOR);
    lv_obj_set_style_line_color(s_hand_s, HEX(ui_accent()), 0);
    lv_obj_set_style_text_color(s_d_sec, HEX(ui_accent()), 0);
    lv_obj_set_style_text_color(s_date_a, HEX(ui_accent()), 0);
}

static void enter(void) { s_shown = true; apply_style(); }

/* Settings or the phone changed the face / theme while we are showing. */
void page_face_refresh(void) { if (s_adv) apply_style(); }

static void update(void)
{
    struct tm t;
    timekeeper_local(&t);
    uint32_t ms = timekeeper_millis();
    settings_t *st = settings_get();

    activity_t act;
    activity_get(&act);
    battery_state_t b;
    battery_get(&b);
    weather_t wx;
    app_get_weather(&wx);

    /* rings */
    lv_arc_set_value(s_steps_ring, act.goal ? (int)(act.steps_today * 1000 / act.goal > 1000 ? 1000
                                                    : act.steps_today * 1000 / act.goal) : 0);
    lv_arc_set_value(s_bat_ring, b.percent);
    lv_obj_set_style_arc_color(s_bat_ring, HEX(b.charging ? C_GREEN : b.percent < 15 ? C_RED : 0x6B7280),
                               LV_PART_INDICATOR);

    /* status icons: Bluetooth, GPS, alarm (LVGL "recolor": #RRGGBB text#) */
    char icons[96] = "";
    if (ble_is_connected()) strcat(icons, "#38BDF8 " LV_SYMBOL_BLUETOOTH "#  ");
    else if (ble_is_advertising()) strcat(icons, "#4B5563 " LV_SYMBOL_BLUETOOTH "#  ");
    gnss_status_t gs;
    {
        gnss_state_t g;
        gnss_get(&g);
        gs = g.status;
    }
    if (gs >= GNSS_FIX_2D) strcat(icons, "#22C55E " LV_SYMBOL_GPS "#  ");
    else if (gs != GNSS_OFF) strcat(icons, "#FFB300 " LV_SYMBOL_GPS "#  ");
    if (alarm_minutes_to_next() >= 0) strcat(icons, "#9CA3AF " LV_SYMBOL_BELL "#");
    if (b.charging) strcat(icons, "  #22C55E " LV_SYMBOL_CHARGE "#");
    lv_label_set_text(s_icons, icons);

    char buf[48];
    if (st->face == FACE_ADVENTURE) {
        adv_update();
        return;
    }
    if (st->face != FACE_DIGITAL) {
        float sec = (float)t.tm_sec + (float)ms / 1000.0f;
        float min = (float)t.tm_min + sec / 60.0f;
        float hr  = (float)(t.tm_hour % 12) + min / 60.0f;
        set_hand(s_hand_h, s_pts_h, hr * 30.0f, 52, 10);
        set_hand(s_hand_m, s_pts_m, min * 6.0f, 82, 12);
        set_hand(s_hand_s, s_pts_s, sec * 6.0f, 92, 18);

        snprintf(buf, sizeof(buf), "%s %d", DAYS[t.tm_wday], t.tm_mday);
        lv_label_set_text(s_date_a, buf);
        snprintf(buf, sizeof(buf), "%u%%", b.percent);
        lv_label_set_text(s_info_l, buf);
        if (wx.valid) snprintf(buf, sizeof(buf), "%d\xC2\xB0", wx.temp_c);
        else if (gs >= GNSS_FIX_2D) snprintf(buf, sizeof(buf), "GPS");
        else buf[0] = '\0';
        lv_label_set_text(s_info_r, buf);
        snprintf(buf, sizeof(buf), LV_SYMBOL_SHUFFLE " %lu", (unsigned long)act.steps_today);
        lv_label_set_text(s_info_b, buf);
        if (st->face == FACE_HYBRID) {
            snprintf(buf, sizeof(buf), "%02d:%02d", st->time_24h ? t.tm_hour : (t.tm_hour % 12 ? t.tm_hour % 12 : 12),
                     t.tm_min);
            lv_label_set_text(s_hybrid_time, buf);
        }
    } else {
        int h = st->time_24h ? t.tm_hour : (t.tm_hour % 12 ? t.tm_hour % 12 : 12);
        lv_label_set_text_fmt(s_d_time, "%02d:%02d", h, t.tm_min);
        lv_label_set_text_fmt(s_d_sec, "%02d", t.tm_sec);
        lv_label_set_text(s_d_ampm, st->time_24h ? "" : (t.tm_hour < 12 ? "AM" : "PM"));
        snprintf(buf, sizeof(buf), "%s %d %s", DAYS[t.tm_wday], t.tm_mday, MONTHS[t.tm_mon]);
        lv_label_set_text(s_d_date, buf);
        snprintf(buf, sizeof(buf), LV_SYMBOL_SHUFFLE " %lu", (unsigned long)act.steps_today);
        lv_label_set_text(s_d_steps, buf);
        snprintf(buf, sizeof(buf), "%s %u%%", b.charging ? LV_SYMBOL_CHARGE : LV_SYMBOL_BATTERY_FULL, b.percent);
        lv_label_set_text(s_d_bat, buf);
        if (wx.valid) {
            snprintf(buf, sizeof(buf), "%d\xC2\xB0  %s", wx.temp_c, wx.text);
        } else {
            snprintf(buf, sizeof(buf), "%s", timekeeper_is_valid() ? "" : "clock not synced");
        }
        lv_label_set_text(s_d_wx, buf);
    }
}

static bool flashlight_on(void) { return !lv_obj_is_hidden(s_light); }

static bool button(button_id_t b, button_event_type_t t)
{
    if (flashlight_on()) {
        if (t == BTN_EVT_SHORT || t == BTN_EVT_LONG) {
            lv_obj_set_hidden(s_light, true);
            display_set_brightness(s_saved_brightness);
            return true;
        }
        return t != BTN_EVT_UP && t != BTN_EVT_DOWN;
    }
    if (b != BTN_2) {
        return false;
    }
    if (t == BTN_EVT_SHORT) {
        settings_t *st = settings_get();
        st->face = (uint8_t)((st->face + 1) % FACE_COUNT);
        settings_save();
        apply_style();
        update();
        return true;
    }
    if (t == BTN_EVT_LONG) {
        lv_obj_set_hidden(s_light, false);
        s_saved_brightness = display_get_brightness();
        display_set_brightness(100);
        return true;
    }
    return false;
}

static void leave(void)
{
    s_shown = false;
    gnss_request(GNSS_USER_FACE, false);
    if (s_light && flashlight_on()) {
        lv_obj_set_hidden(s_light, true);
        display_set_brightness(s_saved_brightness);
    }
}

static bool awake(void) { return s_light && flashlight_on(); }

const ui_page_t page_face = {
    .title = "Watch", .icon = LV_SYMBOL_HOME,
    .build = build, .enter = enter, .leave = leave, .update = update,
    .button = button, .awake = awake,
};
