/*
 * =============================================================================
 *  page_face.c  -  the watch faces
 * =============================================================================
 *   ANALOG   classic hands, date, battery, weather
 *   DIGITAL  big digits, date, steps, battery, weather
 *   HYBRID   analog hands with a small digital time
 *   CHRONO   premium analog (1.3.0): three sub-dials (steps, battery, GPS
 *            satellites), date window, temperature + altitude, coordinates
 *   INFO     premium digital (1.3.0): big time inside a sweeping seconds
 *            ring, coordinates with fix age, tiles for altitude, temperature,
 *            satellites and steps
 *
 *  BTN2 short : next face style (remembered in Settings)
 *  BTN2 long  : flashlight (white screen, full brightness) on/off
 *
 *  SMOOTH MOTION (1.3.0)
 *  The numbers are refreshed 5 times a second (update()), but the moving
 *  parts - the second hand and the seconds ring - get their own LVGL timer
 *  that runs every 16 ms (frame()), i.e. up to 60 times a second. Each frame
 *  only moves those few objects, so LVGL redraws only the small strip of
 *  screen they cover. The hour and minute hands are only redrawn when they
 *  have moved by at least a pixel.
 *
 *  GPS ON THE FACES
 *  The faces never switch the GPS on by themselves (that costs ~25 mA).
 *  They show the live position if the GPS happens to be on (GPS page,
 *  logging, time sync, demo); otherwise the last logged position and how
 *  old it is.
 *
 *  TEMPERATURE - be aware what it measures
 *  The watch has no air-temperature sensor. If the phone sent the weather in
 *  the last 3 hours we show that (outdoor AIR temperature, marked "air").
 *  Otherwise we show the temperature of the motion sensor chip inside the
 *  watch, marked "watch": it is warmed by your wrist and the electronics,
 *  so it reads higher than the air.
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
#include "tracklog.h"

#include <math.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

static const char *DAYS[] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
static const char *MONTHS[] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };

/* One analog hand (1.3.1): a small rounded bar that LVGL ROTATES around the
 * dial centre, instead of a line between two whole-pixel points. A rotated
 * object is drawn with smooth (anti-aliased, sub-pixel) edges in steps of
 * 0.1 degree, so the second hand really changes 60 times a second: its tip
 * moves only ~10 pixels per second, which with whole-pixel lines gave just
 * ~10 visible changes a second. */
typedef struct {
    lv_obj_t *obj;
    int16_t   last;            /* last rotation, 0.1 degree units */
} hand_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_steps_ring, *s_bat_ring;
static lv_obj_t *s_icons;                       /* status icon row */
static lv_obj_t *s_analog, *s_digital, *s_chrono, *s_info;   /* the layers */
static bool      s_shown;                        /* page visible    */
static lv_timer_t *s_frame_timer;                /* 16 ms motion timer */
/* analog + hybrid */
static hand_t    s_h, s_m, s_s;
static lv_obj_t *s_date_a, *s_info_l, *s_info_r, *s_info_b, *s_hybrid_time;
/* digital */
static lv_obj_t *s_d_time, *s_d_sec, *s_d_ampm, *s_d_date, *s_d_steps, *s_d_bat, *s_d_wx;
/* chrono */
static hand_t    s_ch, s_cm, s_cs;
static hand_t    s_i_tip;                        /* info: dot at the ring tip */
static lv_obj_t *s_c_date, *s_c_env, *s_c_coord;
static lv_obj_t *s_c_steps_arc, *s_c_steps, *s_c_bat_arc, *s_c_bat, *s_c_sat_arc, *s_c_sat, *s_c_sat_cap;
/* info */
static lv_obj_t *s_i_ring, *s_i_date, *s_i_time, *s_i_sec, *s_i_ampm, *s_i_coord, *s_i_age;
static lv_obj_t *s_i_val[4], *s_i_cap[4];
/* flashlight */
static lv_obj_t *s_light;
static uint8_t   s_saved_brightness;

/* ---- small helpers ----------------------------------------------------- */

/* Local time and the milliseconds inside the second, read together so the
 * second hand never jumps when the second rolls over between two reads. */
static void now_local(struct tm *t, uint32_t *ms)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    time_t sec = tv.tv_sec;
    localtime_r(&sec, t);
    *ms = (uint32_t)(tv.tv_usec / 1000);
}

static lv_obj_t *make_layer(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, 240, 240);
    lv_obj_center(o);
    lv_obj_set_scrollable(o, false); lv_obj_set_clickable(o, false);
    return o;
}

/* A hand of `len` px in front of the centre and `tail` px behind it. */
static void make_hand(lv_obj_t *parent, hand_t *h, int width, int len, int tail, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_size(o, width, len + tail);
    lv_obj_set_pos(o, 120 - width / 2, 120 - len);       /* bar from 12 o'clock */
    lv_obj_set_style_bg_color(o, HEX(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_transform_pivot_x(o, width / 2, 0);  /* pivot = dial centre */
    lv_obj_set_style_transform_pivot_y(o, len, 0);
    h->obj = o;
    h->last = -1;
}

/* angle in degrees, 0 = 12 o'clock, clockwise. Does nothing when the angle
 * is the same 0.1 degree step as last time: no change, no redraw. */
static void set_hand(hand_t *h, float deg)
{
    int16_t r = (int16_t)(lroundf(deg * 10.0f) % 3600);
    if (r == h->last) {
        return;
    }
    h->last = r;
    lv_obj_set_style_transform_rotation(h->obj, r, 0);
}

static lv_obj_t *tick_scale(lv_obj_t *layer, int size, uint32_t minor, uint32_t major,
                            int minor_len, int major_len, int major_w)
{
    lv_obj_t *sc = lv_scale_create(layer);
    lv_obj_set_size(sc, size, size);
    lv_obj_center(sc);
    lv_scale_set_mode(sc, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_range(sc, 0, 60);
    lv_scale_set_total_tick_count(sc, 61);
    lv_scale_set_major_tick_every(sc, 5);
    lv_scale_set_angle_range(sc, 360);
    lv_scale_set_rotation(sc, 270);
    lv_scale_set_label_show(sc, false);
    lv_obj_set_style_length(sc, minor_len, LV_PART_ITEMS);
    lv_obj_set_style_length(sc, major_len, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(sc, 1, LV_PART_ITEMS);
    lv_obj_set_style_line_width(sc, major_w, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(sc, HEX(minor), LV_PART_ITEMS);
    lv_obj_set_style_line_color(sc, HEX(major), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(sc, 0, LV_PART_MAIN);
    return sc;
}

/* A small round "sub-dial": a dark disc, a thin progress arc and a value. */
static lv_obj_t *subdial(lv_obj_t *layer, int x, int y, int size, uint32_t color,
                         lv_obj_t **value, const char *caption, lv_obj_t **cap_out)
{
    lv_obj_t *disc = ui_box(layer, size, size, 0x0E1016, LV_RADIUS_CIRCLE);
    lv_obj_align(disc, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_border_width(disc, 1, 0);
    lv_obj_set_style_border_color(disc, HEX(0x2A2E37), 0);
    lv_obj_t *arc = lv_arc_create(layer);
    lv_obj_set_size(arc, size - 4, size - 4);
    lv_obj_align(arc, LV_ALIGN_CENTER, x, y);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_range(arc, 0, 100);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_set_clickable(arc, false);
    lv_obj_set_style_arc_width(arc, 3, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 3, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, HEX(0x1C1F26), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, HEX(color), LV_PART_INDICATOR);
    *value = ui_label(layer, F14, C_TEXT, x, y - 4, "--");
    lv_obj_t *cap = ui_label(layer, F12, C_MUTED, x, y + 11, caption);
    if (cap_out) *cap_out = cap;
    return arc;
}

/* ---- where are we? ------------------------------------------------------- */
typedef struct {
    bool     have;          /* any position at all                  */
    bool     live;          /* from the GPS right now               */
    double   lat, lon;
    float    alt_m;
    uint32_t age_s;         /* how old a logged position is         */
} pos_info_t;

static track_point_t s_last_pt;
static bool          s_last_ok;
static uint32_t      s_last_read_ms;

static void get_position(const gnss_state_t *g, pos_info_t *p)
{
    memset(p, 0, sizeof(*p));
    if (g->status >= GNSS_FIX_2D) {
        p->have = p->live = true;
        p->lat = g->lat; p->lon = g->lon; p->alt_m = g->alt_m;
        return;
    }
    /* The log is on flash: read the last point at most every 30 s. */
    uint32_t now = lv_tick_get();
    if (s_last_read_ms == 0 || now - s_last_read_ms > 30000) {
        s_last_ok = tracklog_last(&s_last_pt);
        s_last_read_ms = now ? now : 1;
    }
    if (s_last_ok) {
        p->have = true;
        p->lat = s_last_pt.lat_e7 / 1e7;
        p->lon = s_last_pt.lon_e7 / 1e7;
        p->alt_m = s_last_pt.alt_m;
        time_t t = time(NULL);
        p->age_s = (timekeeper_is_valid() && t > (time_t)s_last_pt.utc) ? (uint32_t)(t - s_last_pt.utc) : 0;
    }
}

static void fmt_age(char *out, size_t n, uint32_t s)
{
    if (s < 120) snprintf(out, n, "just now");
    else if (s < 3600) snprintf(out, n, "%lu min ago", (unsigned long)(s / 60));
    else if (s < 2 * 86400) snprintf(out, n, "%lu h ago", (unsigned long)(s / 3600));
    else snprintf(out, n, "%lu days ago", (unsigned long)(s / 86400));
}

/* Temperature: phone weather (air) if fresh, otherwise the sensor chip. */
static int temperature(const weather_t *wx, bool *is_air)
{
    time_t now = time(NULL);
    if (wx->valid && (!timekeeper_is_valid() || wx->when == 0 || now - wx->when < 3 * 3600)) {
        *is_air = true;
        return wx->temp_c;
    }
    *is_air = false;
    motion_sample_t m;
    motion_get(&m);
    return m.ok ? (int)lroundf(m.temp_c) : -99;
}

/* ---- builders -------------------------------------------------------------- */
static void build_analog(lv_obj_t *layer)
{
    tick_scale(layer, 214, 0x4B5563, C_TEXT, 4, 11, 3);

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

    make_hand(layer, &s_h, 7, 52, 10, C_TEXT);
    make_hand(layer, &s_m, 5, 82, 12, 0xD1D5DB);
    make_hand(layer, &s_s, 3, 92, 18, ui_accent());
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

/*  CHRONO layout (centre = 0,0; y grows downwards)
 *
 *                 12  (double index)
 *             [ MON 15 ]          date window
 *            24° air · 920 m      temperature + altitude
 *     (steps)                (battery)   sub-dials at 9 and 3 o'clock
 *                 (sats)                 sub-dial at 6 o'clock
 *            12.9716N 77.5946E           coordinates
 */
static void build_chrono(lv_obj_t *layer)
{
    /* bezel ring. (1.3.1: the full-screen gradient disc that used to sit here
     * was removed: a 236 px circle has to be re-masked under every moving
     * hand, every frame. The screen's own gradient gives the same look.) */
    lv_obj_t *bezel = ui_ring(layer, 236, 2, 0x3A3F4B, 0x3A3F4B, 1);
    lv_arc_set_value(bezel, 1);

    /* minute track: 60 fine ticks, 12 bold hour indexes */
    tick_scale(layer, 224, 0x4B5563, 0xE5E7EB, 5, 13, 4);
    /* a double index at 12, in the accent colour */
    lv_obj_t *i1 = ui_box(layer, 3, 14, ui_accent(), 1);
    lv_obj_align(i1, LV_ALIGN_TOP_MID, -4, 8);
    lv_obj_t *i2 = ui_box(layer, 3, 14, ui_accent(), 1);
    lv_obj_align(i2, LV_ALIGN_TOP_MID, 4, 8);

    /* date window: a small framed box */
    lv_obj_t *win = ui_box(layer, 66, 20, 0x0A0B0F, 4);
    lv_obj_align(win, LV_ALIGN_CENTER, 0, -66);
    lv_obj_set_style_border_width(win, 1, 0);
    lv_obj_set_style_border_color(win, HEX(0x4B5563), 0);
    s_c_date = ui_label(layer, F12, C_TEXT, 0, -66, "MON 1");
    s_c_env  = ui_label(layer, F12, C_MUTED, 0, -44, "");

    s_c_steps_arc = subdial(layer, -54, 6, 50, ui_accent(), &s_c_steps, "STEPS", NULL);
    s_c_bat_arc   = subdial(layer,  54, 6, 50, C_GREEN, &s_c_bat, "BATT", NULL);
    s_c_sat_arc   = subdial(layer,  0, 58, 50, C_MUTED, &s_c_sat, "SAT", &s_c_sat_cap);
    lv_arc_set_range(s_c_sat_arc, 0, 12);    /* 12+ satellites = full */

    s_c_coord = ui_label(layer, F12, C_MUTED, 0, 92, "");

    make_hand(layer, &s_ch, 7, 56, 12, 0xF5F5F4);
    make_hand(layer, &s_cm, 5, 88, 14, 0xD1D5DB);
    make_hand(layer, &s_cs, 3, 100, 22, ui_accent());
    ui_dot(layer, 14, 0xE5E7EB, 0, 0);
    ui_dot(layer, 6, ui_accent(), 0, 0);
}

/*  INFO layout
 *
 *       ( seconds ring sweeping round the edge )
 *              MON 15 DEC  ·  82%
 *               12:45  37
 *          12.97163 N   77.59456 E
 *               live GPS / 2 h ago
 *           [ ALT 920 m ] [ TEMP 24° ]
 *           [ SAT  9    ] [ STEPS 4k ]
 */
static void build_info(lv_obj_t *layer)
{
    s_i_ring = lv_arc_create(layer);
    lv_obj_set_size(s_i_ring, 236, 236);
    lv_obj_center(s_i_ring);
    lv_arc_set_rotation(s_i_ring, 270);
    lv_arc_set_bg_angles(s_i_ring, 0, 360);
    lv_arc_set_range(s_i_ring, 0, 600);        /* tenths of a second */
    lv_obj_remove_style(s_i_ring, NULL, LV_PART_KNOB);
    lv_obj_set_clickable(s_i_ring, false);
    lv_obj_set_style_arc_width(s_i_ring, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_i_ring, 4, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_i_ring, HEX(0x1C1F26), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_i_ring, HEX(ui_accent()), LV_PART_INDICATOR);
    /* the tip: an 8 px dot on the ring that rotates smoothly round the centre */
    make_hand(layer, &s_i_tip, 8, 120, -112, ui_accent());
    lv_obj_set_size(s_i_tip.obj, 8, 8);
    lv_obj_set_pos(s_i_tip.obj, 116, 0);
    lv_obj_set_style_transform_pivot_y(s_i_tip.obj, 120, 0);

    s_i_date = ui_label(layer, F12, C_MUTED, 0, -82, "MON 1 JAN");
    s_i_time = ui_label(layer, F48, C_TEXT, -12, -44, "12:00");
    s_i_sec  = ui_label(layer, F20, ui_accent(), 80, -34, "00");
    s_i_ampm = ui_label(layer, F12, C_MUTED, 80, -56, "");
    s_i_coord = ui_label(layer, F14, C_MUTED, 0, -6, "");
    s_i_age   = ui_label(layer, F12, C_MUTED, 0, 11, "");

    static const char *CAPS[4] = { "ALT", "TEMP", "SAT", "STEPS" };
    for (int i = 0; i < 4; i++) {
        int x = (i % 2) ? 35 : -35;
        int y = (i / 2) ? 68 : 35;
        lv_obj_t *tile = ui_box(layer, 66, 31, C_CARD, 8);
        lv_obj_align(tile, LV_ALIGN_CENTER, x, y);
        s_i_cap[i] = ui_label(layer, F12, C_MUTED, x, y - 8, CAPS[i]);
        s_i_val[i] = ui_label(layer, F14, C_TEXT, x, y + 6, "--");
    }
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
    s_chrono = make_layer(scr);
    build_chrono(s_chrono);
    s_info = make_layer(scr);
    build_info(s_info);

    s_icons = ui_label(scr, F14, C_MUTED, 0, -100, "");
    lv_label_set_recolor(s_icons, true);

    s_light = ui_box(scr, 240, 240, 0xFFFFFF, 120);
    lv_obj_center(s_light);
    lv_obj_set_hidden(s_light, true);
}

static void apply_style(void)
{
    uint8_t f = settings_get()->face;
    bool classic = (f == FACE_ANALOG || f == FACE_HYBRID);
    lv_obj_set_hidden(s_analog, !classic);
    lv_obj_set_hidden(s_digital, f != FACE_DIGITAL);
    lv_obj_set_hidden(s_chrono, f != FACE_CHRONO);
    lv_obj_set_hidden(s_info, f != FACE_INFO);
    /* the premium faces draw their own rings */
    bool premium = (f == FACE_CHRONO || f == FACE_INFO);
    lv_obj_set_hidden(s_steps_ring, premium);
    lv_obj_set_hidden(s_bat_ring, premium);
    lv_obj_align(s_icons, LV_ALIGN_CENTER, 0, f == FACE_CHRONO ? -94 : -100);

    bool hybrid = (f == FACE_HYBRID);
    lv_obj_set_hidden(s_hybrid_time, !hybrid);
    lv_obj_set_hidden(s_info_b, hybrid);

    /* accent may have changed in Settings */
    uint32_t acc = ui_accent();
    lv_obj_set_style_arc_color(s_steps_ring, HEX(acc), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_s.obj, HEX(acc), 0);
    lv_obj_set_style_bg_color(s_cs.obj, HEX(acc), 0);
    lv_obj_set_style_bg_color(s_i_tip.obj, HEX(acc), 0);
    lv_obj_set_style_text_color(s_d_sec, HEX(acc), 0);
    lv_obj_set_style_text_color(s_date_a, HEX(acc), 0);
    lv_obj_set_style_arc_color(s_c_steps_arc, HEX(acc), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_i_ring, HEX(acc), LV_PART_INDICATOR);
    lv_obj_set_style_text_color(s_i_sec, HEX(acc), 0);
}

/* ---- every frame (16 ms): only the moving parts ---------------------------- */
static void frame(void)
{
    struct tm t;
    uint32_t ms;
    now_local(&t, &ms);
    float sec = (float)t.tm_sec + (float)ms / 1000.0f;
    float min = (float)t.tm_min + sec / 60.0f;
    float hr  = (float)(t.tm_hour % 12) + min / 60.0f;

    switch (settings_get()->face) {
    case FACE_ANALOG:
    case FACE_HYBRID:
        set_hand(&s_h, hr * 30.0f);
        set_hand(&s_m, min * 6.0f);
        set_hand(&s_s, sec * 6.0f);
        break;
    case FACE_CHRONO:
        set_hand(&s_ch, hr * 30.0f);
        set_hand(&s_cm, min * 6.0f);
        set_hand(&s_cs, sec * 6.0f);
        break;
    case FACE_INFO: {
        /* the ring itself moves in whole degrees (6 a second); the bright
         * dot at its tip rotates in 0.1 degree steps, 60 times a second */
        int v = t.tm_sec * 10 + (int)(ms / 100);
        if (lv_arc_get_value(s_i_ring) != v) lv_arc_set_value(s_i_ring, v);
        set_hand(&s_i_tip, sec * 6.0f);
        break;
    }
    default:
        break;
    }
}

static void frame_cb(lv_timer_t *tm) { (void)tm; if (s_shown) frame(); }

static void update(void);

static void enter(void)
{
    s_shown = true;
    s_last_read_ms = 0;            /* re-read the last logged point */
    apply_style();
    if (s_frame_timer == NULL) {
        s_frame_timer = lv_timer_create(frame_cb, 16, NULL);
    }
    lv_timer_resume(s_frame_timer);
    frame();
}

/* Settings or the phone changed the face / theme while we are showing. */
void page_face_refresh(void)
{
    if (s_info) {
        apply_style();
        if (s_shown) { update(); frame(); }
    }
}

/* ---- 5 times a second: the numbers ------------------------------------------ */
static void update_chrono(const struct tm *t, const activity_t *act, const battery_state_t *b,
                          const gnss_state_t *g, const weather_t *wx)
{
    char buf[48];
    snprintf(buf, sizeof(buf), "%s %d", DAYS[t->tm_wday], t->tm_mday);
    lv_label_set_text(s_c_date, buf);

    /* steps: thousands with one decimal, ring = % of goal */
    if (act->steps_today >= 10000) snprintf(buf, sizeof(buf), "%luk", (unsigned long)(act->steps_today / 1000));
    else if (act->steps_today >= 1000) snprintf(buf, sizeof(buf), "%lu.%luk", (unsigned long)(act->steps_today / 1000),
                                                (unsigned long)(act->steps_today % 1000 / 100));
    else snprintf(buf, sizeof(buf), "%lu", (unsigned long)act->steps_today);
    lv_label_set_text(s_c_steps, buf);
    lv_arc_set_value(s_c_steps_arc, act->goal ? (int)(act->steps_today * 100 / act->goal > 100 ? 100
                                                       : act->steps_today * 100 / act->goal) : 0);

    lv_label_set_text_fmt(s_c_bat, "%u%%", b->percent);
    lv_arc_set_value(s_c_bat_arc, b->percent);
    lv_obj_set_style_arc_color(s_c_bat_arc, HEX(b->charging ? C_GREEN : b->percent < 15 ? C_RED : 0x9CA3AF),
                               LV_PART_INDICATOR);

    bool fix = g->status >= GNSS_FIX_2D;
    uint32_t gcol = fix ? C_GREEN : g->status == GNSS_OFF ? C_MUTED : C_HONEY;
    if (g->status == GNSS_OFF) lv_label_set_text(s_c_sat, "off");
    else lv_label_set_text_fmt(s_c_sat, "%u", g->sats_used);
    lv_obj_set_style_text_color(s_c_sat, HEX(gcol), 0);
    lv_arc_set_value(s_c_sat_arc, g->status == GNSS_OFF ? 0 : (g->sats_used > 12 ? 12 : g->sats_used));
    lv_obj_set_style_arc_color(s_c_sat_arc, HEX(gcol), LV_PART_INDICATOR);
    lv_label_set_text(s_c_sat_cap, fix ? (g->status == GNSS_FIX_3D ? "3D FIX" : "2D FIX") : "SAT");

    pos_info_t p;
    get_position(g, &p);
    bool air;
    int tc = temperature(wx, &air);
    char tbuf[20] = "";
    if (tc > -99) snprintf(tbuf, sizeof(tbuf), "%d\xC2\xB0 %s", tc, air ? "air" : "watch");
    if (p.have) snprintf(buf, sizeof(buf), "%s  \xC2\xB7  %d m", tbuf, (int)lroundf(p.alt_m));
    else snprintf(buf, sizeof(buf), "%s", tbuf);
    lv_label_set_text(s_c_env, buf);

    if (p.have) {
        snprintf(buf, sizeof(buf), "%.4f%c %.4f%c", fabs(p.lat), p.lat >= 0 ? 'N' : 'S',
                 fabs(p.lon), p.lon >= 0 ? 'E' : 'W');
        lv_obj_set_style_text_color(s_c_coord, HEX(p.live ? C_GREEN : C_MUTED), 0);
    } else {
        snprintf(buf, sizeof(buf), "no position yet");
        lv_obj_set_style_text_color(s_c_coord, HEX(0x4B5563), 0);
    }
    lv_label_set_text(s_c_coord, buf);
}

static void update_info(const struct tm *t, const settings_t *st, const activity_t *act,
                        const battery_state_t *b, const gnss_state_t *g, const weather_t *wx)
{
    char buf[48];
    int h = st->time_24h ? t->tm_hour : (t->tm_hour % 12 ? t->tm_hour % 12 : 12);
    lv_label_set_text_fmt(s_i_time, "%02d:%02d", h, t->tm_min);
    lv_label_set_text_fmt(s_i_sec, "%02d", t->tm_sec);
    lv_label_set_text(s_i_ampm, st->time_24h ? "" : (t->tm_hour < 12 ? "AM" : "PM"));
    snprintf(buf, sizeof(buf), "%s %d %s  \xC2\xB7  %s%u%%", DAYS[t->tm_wday], t->tm_mday, MONTHS[t->tm_mon],
             b->charging ? LV_SYMBOL_CHARGE " " : "", b->percent);
    lv_label_set_text(s_i_date, buf);

    pos_info_t p;
    get_position(g, &p);
    if (p.have) {
        snprintf(buf, sizeof(buf), "%.5f %c   %.5f %c", fabs(p.lat), p.lat >= 0 ? 'N' : 'S',
                 fabs(p.lon), p.lon >= 0 ? 'E' : 'W');
        lv_obj_set_style_text_color(s_i_coord, HEX(p.live ? C_GREEN : C_TEXT), 0);
    } else {
        snprintf(buf, sizeof(buf), "no position yet");
        lv_obj_set_style_text_color(s_i_coord, HEX(0x4B5563), 0);
    }
    lv_label_set_text(s_i_coord, buf);

    if (p.live) {
        snprintf(buf, sizeof(buf), "%s GPS %s%s", LV_SYMBOL_GPS, g->status == GNSS_FIX_3D ? "3D" : "2D",
                 g->simulated ? " (demo)" : "");
        lv_obj_set_style_text_color(s_i_age, HEX(C_GREEN), 0);
    } else if (p.have) {
        char age[20];
        fmt_age(age, sizeof(age), p.age_s);
        snprintf(buf, sizeof(buf), "last fix %s", p.age_s ? age : "(clock not set)");
        lv_obj_set_style_text_color(s_i_age, HEX(C_MUTED), 0);
    } else {
        snprintf(buf, sizeof(buf), "%s", g->status == GNSS_OFF ? "GPS off" : "searching...");
        lv_obj_set_style_text_color(s_i_age, HEX(g->status == GNSS_OFF ? C_MUTED : C_HONEY), 0);
    }
    lv_label_set_text(s_i_age, buf);

    /* tiles */
    if (p.have) lv_label_set_text_fmt(s_i_val[0], "%d m", (int)lroundf(p.alt_m));
    else lv_label_set_text(s_i_val[0], "--");

    bool air;
    int tc = temperature(wx, &air);
    lv_label_set_text(s_i_cap[1], air ? "AIR" : "WATCH");
    if (tc > -99) lv_label_set_text_fmt(s_i_val[1], "%d\xC2\xB0" "C", tc);
    else lv_label_set_text(s_i_val[1], "--");

    bool fix = g->status >= GNSS_FIX_2D;
    if (g->status == GNSS_OFF) lv_label_set_text(s_i_val[2], "off");
    else lv_label_set_text_fmt(s_i_val[2], "%u/%u", g->sats_used, g->sats_in_view);
    lv_obj_set_style_text_color(s_i_val[2], HEX(fix ? C_GREEN : g->status == GNSS_OFF ? C_MUTED : C_HONEY), 0);

    if (act->steps_today >= 10000) lv_label_set_text_fmt(s_i_val[3], "%lu.%luk", (unsigned long)(act->steps_today / 1000),
                                                         (unsigned long)(act->steps_today % 1000 / 100));
    else lv_label_set_text_fmt(s_i_val[3], "%lu", (unsigned long)act->steps_today);
    lv_obj_set_style_text_color(s_i_val[3], HEX(act->goal && act->steps_today >= act->goal ? C_GREEN : C_TEXT), 0);
}

static void update(void)
{
    struct tm t;
    uint32_t ms;
    now_local(&t, &ms);
    settings_t *st = settings_get();

    activity_t act;
    activity_get(&act);
    battery_state_t b;
    battery_get(&b);
    weather_t wx;
    app_get_weather(&wx);
    gnss_state_t g;
    gnss_get(&g);
    gnss_status_t gs = g.status;

    /* status icons: Bluetooth, GPS, alarm (LVGL "recolor": #RRGGBB text#) */
    char icons[96] = "";
    if (ble_is_connected()) strcat(icons, "#38BDF8 " LV_SYMBOL_BLUETOOTH "#  ");
    else if (ble_is_advertising()) strcat(icons, "#4B5563 " LV_SYMBOL_BLUETOOTH "#  ");
    if (gs >= GNSS_FIX_2D) strcat(icons, "#22C55E " LV_SYMBOL_GPS "#  ");
    else if (gs != GNSS_OFF) strcat(icons, "#FFB300 " LV_SYMBOL_GPS "#  ");
    if (alarm_minutes_to_next() >= 0) strcat(icons, "#9CA3AF " LV_SYMBOL_BELL "#");
    if (b.charging) strcat(icons, "  #22C55E " LV_SYMBOL_CHARGE "#");
    lv_label_set_text(s_icons, icons);

    if (st->face == FACE_CHRONO) {
        update_chrono(&t, &act, &b, &g, &wx);
        return;
    }
    if (st->face == FACE_INFO) {
        update_info(&t, st, &act, &b, &g, &wx);
        return;
    }

    /* rings (classic faces) */
    lv_arc_set_value(s_steps_ring, act.goal ? (int)(act.steps_today * 1000 / act.goal > 1000 ? 1000
                                                    : act.steps_today * 1000 / act.goal) : 0);
    lv_arc_set_value(s_bat_ring, b.percent);
    lv_obj_set_style_arc_color(s_bat_ring, HEX(b.charging ? C_GREEN : b.percent < 15 ? C_RED : 0x6B7280),
                               LV_PART_INDICATOR);

    char buf[48];
    if (st->face != FACE_DIGITAL) {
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
        frame();
        ble_config_changed();          /* the app shows the new face too */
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
    if (s_frame_timer) lv_timer_pause(s_frame_timer);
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
