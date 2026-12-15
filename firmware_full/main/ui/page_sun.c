/*
 * =============================================================================
 *  page_sun.c  -  sunrise, sunset and the moon
 * =============================================================================
 *  Uses the last GPS position (or the last logged point). The arc shows how
 *  far through the day (sunrise -> sunset) we are.
 * =============================================================================
 */
#include "ui_priv.h"
#include "timekeeper.h"
#include "tracklog.h"
#include "gnss.h"

#include <math.h>

static lv_obj_t *s_arc, *s_sun, *s_rise, *s_set, *s_len, *s_moon_lit, *s_moon_shadow, *s_moon_txt, *s_where;

static void build(lv_obj_t *scr)
{
    ui_label(scr, F14, C_MUTED, 0, -98, "SUN & MOON");
    s_arc = lv_arc_create(scr);
    lv_obj_set_size(s_arc, 190, 190);
    lv_obj_align(s_arc, LV_ALIGN_CENTER, 0, 10);
    lv_arc_set_rotation(s_arc, 180);
    lv_arc_set_bg_angles(s_arc, 0, 180);
    lv_arc_set_range(s_arc, 0, 1000);
    lv_obj_remove_style(s_arc, NULL, LV_PART_KNOB);
    lv_obj_set_clickable(s_arc, false);
    lv_obj_set_style_arc_width(s_arc, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc, 4, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc, HEX(C_DIM), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_arc, HEX(C_HONEY), LV_PART_INDICATOR);
    s_sun = ui_dot(scr, 16, 0xFDE047, 0, 0);
    lv_obj_set_style_shadow_width(s_sun, 14, 0);
    lv_obj_set_style_shadow_color(s_sun, HEX(0xFDE047), 0);

    s_rise = ui_label(scr, F16, C_TEXT, -62, 26, "--:--");
    s_set  = ui_label(scr, F16, C_TEXT, 62, 26, "--:--");
    ui_label(scr, F12, C_MUTED, -62, 44, "rise");
    ui_label(scr, F12, C_MUTED, 62, 44, "set");
    s_len = ui_label(scr, F12, C_MUTED, 0, -30, "");

    /* moon: a lit disc with a dark disc sliding over it */
    s_moon_lit = ui_dot(scr, 34, 0xE5E7EB, 0, 8);
    s_moon_shadow = ui_dot(scr, 34, C_BG, 0, 8);
    s_moon_txt = ui_label(scr, F12, C_TEXT, 0, 70, "");
    s_where = ui_label(scr, F12, C_MUTED, 0, 92, "");
}

static bool position(double *lat, double *lon)
{
    gnss_state_t g;
    gnss_get(&g);
    if (g.status >= GNSS_FIX_2D || (g.lat != 0 && g.lon != 0)) {
        *lat = g.lat;
        *lon = g.lon;
        return true;
    }
    track_point_t p;
    if (tracklog_last(&p)) {
        *lat = p.lat_e7 / 1e7;
        *lon = p.lon_e7 / 1e7;
        return true;
    }
    return false;
}

static void update(void)
{
    struct tm t;
    timekeeper_local(&t);
    double lat, lon;
    bool have = position(&lat, &lon);
    if (!have) {
        lat = 12.97;        /* no fix yet: a default (Bengaluru) until GPS has one */
        lon = 77.59;
    }
    lv_label_set_text(s_where, have ? "at your last GPS position" : "no GPS position yet");

    int rise, set;
    if (astro_sun_times(lat, lon, t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, timekeeper_get_tz(), &rise, &set)) {
        lv_label_set_text_fmt(s_rise, "%02d:%02d", rise / 60, rise % 60);
        lv_label_set_text_fmt(s_set, "%02d:%02d", set / 60, set % 60);
        int day = set - rise;
        lv_label_set_text_fmt(s_len, "daylight %dh %02dm", day / 60, day % 60);
        int now = t.tm_hour * 60 + t.tm_min;
        float f = day > 0 ? (float)(now - rise) / (float)day : 0;
        bool up = f >= 0 && f <= 1;
        lv_arc_set_value(s_arc, up ? (int)(f * 1000) : 0);
        float ang = (180.0f + (up ? f : (f < 0 ? 0 : 1)) * 180.0f) * 3.14159f / 180.0f;
        lv_obj_align(s_sun, LV_ALIGN_CENTER, (int)(95 * cosf(ang)), 10 + (int)(95 * sinf(ang)));
        lv_obj_set_style_bg_color(s_sun, HEX(up ? 0xFDE047 : 0x4B5563), 0);
        lv_obj_set_style_shadow_width(s_sun, up ? 14 : 0, 0);
    }

    double ph = astro_moon_phase(time(NULL));
    double ill = astro_moon_illumination(ph);
    /* shadow offset: 0 at new moon (fully covered), +-34 px at full moon */
    int off = (int)(34.0 * ill);
    lv_obj_align(s_moon_shadow, LV_ALIGN_CENTER, ph < 0.5 ? -off : off, 8);
    lv_label_set_text_fmt(s_moon_txt, "%s  %d%%", astro_moon_name(ph), (int)(ill * 100));
}

const ui_page_t page_sun = {
    .title = "Sun", .icon = LV_SYMBOL_IMAGE,
    .build = build, .update = update,
};
