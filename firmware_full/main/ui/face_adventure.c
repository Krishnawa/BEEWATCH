/*
 * =============================================================================
 *  face_adventure.c  -  the ADVENTURE watch face (a rally / touring dash)
 * =============================================================================
 *  Styled after the big colour dashboards on adventure motorcycles:
 *
 *              ┌── compass tape (heading) ──┐
 *          ╭── speed gauge, 0-160 km/h, red zone at the top end ──╮
 *                         87  km/h
 *             ALT 924 m     12:45     SAT 11/14
 *                 12.97160 N  77.59460 E
 *                        [ GPS 3D ]
 *
 *  While this face is on screen it asks the GNSS for live data, so it uses
 *  more battery than the other faces (about 25 mA more). Everything turns
 *  GREEN once there is a fix, amber while searching. With Settings > GPS demo
 *  you can see it move indoors.
 *
 *  Heading comes from the GPS "course over ground" (the MPU-6050 has no
 *  magnetometer), so it is only meaningful while moving; below 3 km/h the
 *  last heading is kept and drawn dimmed.
 * =============================================================================
 */
#include "ui_priv.h"
#include "settings.h"
#include "timekeeper.h"
#include "gnss.h"
#include "motion.h"

#include <math.h>
#include <stdlib.h>
#include <time.h>

#define C_ADV_BG1   0x0B1220     /* deep navy */
#define C_ADV_CYAN  0x22D3EE
#define C_ADV_AMBER 0xFFB300
#define C_ADV_DIM   0x1E293B

#define SPEED_MAX   160
#define TAPE_W      132
#define PX_PER_DEG  2
#define NTICKS      24           /* one every 15 degrees */

static lv_obj_t *s_scale, *s_arc, *s_speed, *s_unit, *s_head, *s_tape, *s_mark;
static lv_obj_t *s_ticks[NTICKS];
static lv_obj_t *s_alt, *s_alt_lbl, *s_sat, *s_sat_lbl, *s_time, *s_coord, *s_pill, *s_pill_txt;
static lv_obj_t *s_lean;
static float     s_heading;
static float     s_speed_shown;

static const char *CARD[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };

static lv_obj_t *small_caption(lv_obj_t *p, int x, int y, const char *t)
{
    lv_obj_t *l = ui_label(p, F12, 0x64748B, x, y, t);
    lv_obj_set_style_text_letter_space(l, 2, 0);
    return l;
}

void adv_build(lv_obj_t *layer)
{
    /* background: radial-ish navy fade, drawn as a big filled circle */
    lv_obj_t *bg = ui_box(layer, 240, 240, C_ADV_BG1, LV_RADIUS_CIRCLE);
    lv_obj_set_style_bg_grad_color(bg, HEX(0x000000), 0);
    lv_obj_set_style_bg_grad_dir(bg, LV_GRAD_DIR_VER, 0);
    lv_obj_center(bg);

    /* speed scale: 270 degree sweep, open at the bottom */
    s_scale = lv_scale_create(layer);
    lv_obj_set_size(s_scale, 232, 232);
    lv_obj_center(s_scale);
    lv_scale_set_mode(s_scale, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_range(s_scale, 0, SPEED_MAX);
    lv_scale_set_total_tick_count(s_scale, 33);            /* every 5 km/h  */
    lv_scale_set_major_tick_every(s_scale, 4);             /* every 20 km/h */
    lv_scale_set_angle_range(s_scale, 270);
    lv_scale_set_rotation(s_scale, 135);
    lv_scale_set_label_show(s_scale, true);
    lv_obj_set_style_text_font(s_scale, F12, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(s_scale, HEX(0x64748B), LV_PART_INDICATOR);
    lv_obj_set_style_length(s_scale, 4, LV_PART_ITEMS);
    lv_obj_set_style_length(s_scale, 9, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(s_scale, 1, LV_PART_ITEMS);
    lv_obj_set_style_line_width(s_scale, 2, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(s_scale, HEX(0x334155), LV_PART_ITEMS);
    lv_obj_set_style_line_color(s_scale, HEX(0x94A3B8), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(s_scale, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_radial(s_scale, 14, LV_PART_INDICATOR);   /* numbers inside ticks */
    /* red zone above 140 km/h */
    lv_scale_section_t *red = lv_scale_add_section(s_scale);
    lv_scale_set_section_range(s_scale, red, 140, SPEED_MAX);
    static lv_style_t red_major, red_minor;
    lv_style_init(&red_major);
    lv_style_set_line_color(&red_major, HEX(C_RED));
    lv_style_set_line_width(&red_major, 3);
    lv_style_set_text_color(&red_major, HEX(C_RED));
    lv_style_init(&red_minor);
    lv_style_set_line_color(&red_minor, HEX(0x7F1D1D));
    lv_scale_set_section_style_indicator(s_scale, red, &red_major);
    lv_scale_set_section_style_items(s_scale, red, &red_minor);

    /* the glowing speed arc, just outside the ticks */
    s_arc = lv_arc_create(layer);
    lv_obj_set_size(s_arc, 240, 240);
    lv_obj_center(s_arc);
    lv_arc_set_rotation(s_arc, 135);
    lv_arc_set_bg_angles(s_arc, 0, 270);
    lv_arc_set_range(s_arc, 0, SPEED_MAX * 10);
    lv_obj_remove_style(s_arc, NULL, LV_PART_KNOB);
    lv_obj_set_clickable(s_arc, false);
    lv_obj_set_style_arc_width(s_arc, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc, HEX(C_ADV_DIM), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_arc, HEX(C_ADV_CYAN), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_arc, false, LV_PART_INDICATOR);
    lv_obj_set_style_shadow_width(s_arc, 0, 0);

    /* compass tape: a window that the cardinal marks slide through */
    s_tape = lv_obj_create(layer);
    lv_obj_remove_style_all(s_tape);
    lv_obj_set_size(s_tape, TAPE_W, 20);
    lv_obj_align(s_tape, LV_ALIGN_CENTER, 0, -66);
    lv_obj_set_style_bg_color(s_tape, HEX(0x0F172A), 0);
    lv_obj_set_style_bg_opa(s_tape, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_tape, 6, 0);
    lv_obj_set_style_border_color(s_tape, HEX(0x1E293B), 0);
    lv_obj_set_style_border_width(s_tape, 1, 0);
    lv_obj_set_scrollable(s_tape, false);
    lv_obj_set_clickable(s_tape, false);
    for (int i = 0; i < NTICKS; i++) {
        bool card = (i * 15) % 45 == 0;
        s_ticks[i] = lv_label_create(s_tape);
        lv_label_set_text(s_ticks[i], card ? CARD[(i * 15) / 45] : "\xC2\xB7");   /* middle dot */
        lv_obj_set_style_text_font(s_ticks[i], card ? F14 : F12, 0);
        lv_obj_set_style_text_color(s_ticks[i], HEX(i == 0 ? C_RED : card ? C_TEXT : 0x475569), 0);
    }
    s_mark = ui_box(layer, 2, 8, C_ADV_AMBER, 1);
    lv_obj_align(s_mark, LV_ALIGN_CENTER, 0, -52);
    s_head = ui_label(layer, F14, C_ADV_AMBER, 0, -40, "---\xC2\xB0");

    /* speed */
    s_speed = ui_label(layer, F48, C_TEXT, 0, -4, "0");
    lv_obj_set_style_text_letter_space(s_speed, 1, 0);
    s_unit = small_caption(layer, 0, 26, "KM/H");

    /* three readouts */
    s_alt_lbl = small_caption(layer, -64, 42, "ALT");
    s_alt = ui_label(layer, F16, C_TEXT, -64, 60, "--");
    s_sat_lbl = small_caption(layer, 64, 42, "SAT");
    s_sat = ui_label(layer, F16, C_TEXT, 64, 60, "--");
    s_time = ui_label(layer, F20, C_TEXT, 0, 52, "00:00");

    /* lean angle bar (wrist roll from the IMU), a thin line under the time */
    s_lean = ui_box(layer, 4, 3, C_ADV_CYAN, 1);
    lv_obj_align(s_lean, LV_ALIGN_CENTER, 0, 68);

    s_coord = ui_label(layer, F12, 0x94A3B8, 0, 82, "");

    s_pill = ui_box(layer, 74, 18, 0x3F2D00, 9);
    lv_obj_align(s_pill, LV_ALIGN_CENTER, 0, 101);
    s_pill_txt = ui_label(s_pill, F12, C_ADV_AMBER, 0, 0, "GPS");
}

static void layout_tape(float heading, bool live)
{
    for (int i = 0; i < NTICKS; i++) {
        float d = (float)(i * 15) - heading;
        while (d > 180.0f) d -= 360.0f;
        while (d < -180.0f) d += 360.0f;
        int x = (int)lroundf(d * PX_PER_DEG);
        if (abs(x) > TAPE_W / 2 + 6) {
            lv_obj_set_hidden(s_ticks[i], true);
            continue;
        }
        lv_obj_set_hidden(s_ticks[i], false);
        lv_obj_align(s_ticks[i], LV_ALIGN_CENTER, x, 0);
    }
    lv_obj_set_style_opa(s_tape, live ? LV_OPA_COVER : LV_OPA_50, 0);
}

void adv_update(void)
{
    gnss_state_t g;
    gnss_get(&g);
    settings_t *st = settings_get();
    bool fix = g.status >= GNSS_FIX_2D;
    uint32_t good = fix ? C_GREEN : g.status == GNSS_OFF ? C_MUTED : C_ADV_AMBER;

    /* speed: ease towards the real value so the gauge sweeps smoothly */
    float target = fix ? g.speed_kmh : 0.0f;
    s_speed_shown += (target - s_speed_shown) * 0.35f;
    if (fabsf(target - s_speed_shown) < 0.05f) s_speed_shown = target;
    int spd = (int)lroundf(s_speed_shown);
    lv_label_set_text_fmt(s_speed, "%d", spd);
    lv_arc_set_value(s_arc, (int)(s_speed_shown * 10.0f));
    lv_obj_set_style_arc_color(s_arc, HEX(s_speed_shown >= 140 ? C_RED
                                          : s_speed_shown >= 100 ? C_ADV_AMBER : C_ADV_CYAN),
                               LV_PART_INDICATOR);
    lv_obj_set_style_text_color(s_speed, HEX(fix ? C_TEXT : 0x475569), 0);

    /* heading */
    bool moving = fix && g.speed_kmh >= 3.0f;
    if (moving) {
        float d = g.course_deg - s_heading;
        while (d > 180.0f) d -= 360.0f;
        while (d < -180.0f) d += 360.0f;
        s_heading += d * 0.4f;
        if (s_heading < 0) s_heading += 360.0f;
        if (s_heading >= 360.0f) s_heading -= 360.0f;
    }
    layout_tape(s_heading, moving);
    if (fix) {
        int h = (int)lroundf(s_heading) % 360;
        lv_label_set_text_fmt(s_head, "%03d\xC2\xB0 %s", h, CARD[((h + 22) % 360) / 45]);
    } else {
        lv_label_set_text(s_head, "---\xC2\xB0");
    }
    lv_obj_set_style_text_color(s_head, HEX(moving ? C_ADV_AMBER : 0x64748B), 0);

    /* altitude, satellites, time */
    if (fix) lv_label_set_text_fmt(s_alt, "%d m", (int)lroundf(g.alt_m));
    else     lv_label_set_text(s_alt, "--");
    lv_label_set_text_fmt(s_sat, "%u/%u", g.sats_used, g.sats_in_view);
    lv_obj_set_style_text_color(s_sat, HEX(fix ? C_GREEN : g.sats_in_view ? C_ADV_AMBER : C_MUTED), 0);
    lv_obj_set_style_text_color(s_alt_lbl, HEX(fix ? 0x4ADE80 : 0x64748B), 0);
    lv_obj_set_style_text_color(s_sat_lbl, HEX(fix ? 0x4ADE80 : 0x64748B), 0);

    struct tm t;
    timekeeper_local(&t);
    int hr = st->time_24h ? t.tm_hour : (t.tm_hour % 12 ? t.tm_hour % 12 : 12);
    lv_label_set_text_fmt(s_time, "%02d:%02d", hr, t.tm_min);

    /* lean: bar grows left/right with wrist roll, up to +-45 degrees */
    motion_sample_t m;
    motion_get(&m);
    float lean = m.roll;
    if (lean > 45) lean = 45;
    if (lean < -45) lean = -45;
    int w = 4 + (int)(fabsf(lean) * 1.2f);
    lv_obj_set_width(s_lean, w);
    lv_obj_align(s_lean, LV_ALIGN_CENTER, (int)(lean * 0.6f), 68);
    lv_obj_set_style_bg_color(s_lean, HEX(fabsf(lean) > 30 ? C_ADV_AMBER : C_ADV_CYAN), 0);

    /* coordinates */
    if (fix) {
        lv_label_set_text_fmt(s_coord, "%.5f %c   %.5f %c", fabs(g.lat), g.lat >= 0 ? 'N' : 'S',
                              fabs(g.lon), g.lon >= 0 ? 'E' : 'W');
    } else {
        lv_label_set_text(s_coord, g.status == GNSS_OFF ? "GPS off" : "acquiring satellites...");
    }

    /* status pill: green when connected to satellites */
    const char *txt = g.status == GNSS_OFF ? "GPS OFF" : g.status == GNSS_FIX_3D ? "GPS 3D"
                    : g.status == GNSS_FIX_2D ? "GPS 2D" : "SEARCH";
    if (g.simulated) {
        lv_label_set_text_fmt(s_pill_txt, "DEMO %s", fix ? "3D" : "...");
    } else {
        lv_label_set_text(s_pill_txt, txt);
    }
    lv_obj_set_style_text_color(s_pill_txt, HEX(good), 0);
    lv_obj_set_style_bg_color(s_pill, HEX(fix ? 0x052E16 : g.status == GNSS_OFF ? 0x1F2937 : 0x3F2D00), 0);
    lv_obj_set_width(s_pill, g.simulated ? 84 : 74);
}
