/*
 * =============================================================================
 *  page_gps.c  -  satellite positioning, three views
 * =============================================================================
 *  Opening this page switches the GNSS receiver on; leaving it switches it
 *  off again (unless the logger or the phone also need it).
 *
 *  BTN2 short : POSITION  ->  SKY (where the satellites are)  ->  SIGNALS
 *  BTN2 long  : save the current position to the location log now
 *
 *  Colours: grey = receiver off, amber = searching, GREEN = fix (positive!)
 * =============================================================================
 */
#include "ui_priv.h"
#include "gnss.h"
#include "logger.h"
#include "app.h"

#include <math.h>
#include <stdlib.h>

#define NBARS 12

static const uint32_t SYS_COLOR[GNSS_SYS_COUNT] = {
    0x38BDF8,   /* GPS      blue   */
    0xF87171,   /* GLONASS  red    */
    0xA78BFA,   /* Galileo  purple */
    0xFBBF24,   /* BeiDou   yellow */
    0x2DD4BF,   /* QZSS     teal   */
    0x9CA3AF,   /* SBAS     grey   */
};

static int s_view;
static lv_obj_t *s_scr, *s_ring, *s_views[3];
/* position view */
static lv_obj_t *s_status, *s_lat, *s_lon, *s_alt, *s_sats, *s_extra;
/* sky view */
static lv_obj_t *s_sky_dots[GNSS_MAX_SATS], *s_sky_info;
/* signal view */
static lv_obj_t *s_bars[NBARS], *s_bar_lbl[NBARS], *s_sig_info;

static lv_obj_t *layer(lv_obj_t *p)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, 240, 240);
    lv_obj_center(o);
    lv_obj_set_scrollable(o, false); lv_obj_set_clickable(o, false);
    return o;
}

static void build_position(lv_obj_t *v)
{
    ui_label(v, F14, C_MUTED, 0, -92, LV_SYMBOL_GPS "  GNSS");
    s_status = ui_label(v, F20, C_MUTED, 0, -66, "OFF");
    s_lat = ui_label(v, F24, C_TEXT, 0, -30, "--");
    s_lon = ui_label(v, F24, C_TEXT, 0, 0, "--");
    s_alt = ui_label(v, F16, C_TEXT, 0, 32, "");
    s_sats = ui_label(v, F16, C_MUTED, 0, 56, "");
    s_extra = ui_label(v, F12, C_MUTED, 0, 80, "");
}

static void build_sky(lv_obj_t *v)
{
    /* rings at elevation 0, 30 and 60 degrees */
    int sizes[] = { 200, 134, 68 };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *c = ui_box(v, sizes[i], sizes[i], C_BG, LV_RADIUS_CIRCLE);
        lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(c, HEX(0x374151), 0);
        lv_obj_set_style_border_width(c, 1, 0);
        lv_obj_center(c);
    }
    ui_label(v, F12, C_HONEY, 0, -108, "N");
    ui_label(v, F12, C_MUTED, 108, 0, "E");
    ui_label(v, F12, C_MUTED, 0, 108, "S");
    ui_label(v, F12, C_MUTED, -108, 0, "W");
    for (int i = 0; i < GNSS_MAX_SATS; i++) {
        s_sky_dots[i] = ui_dot(v, 8, C_MUTED, 0, 0);
        lv_obj_set_hidden(s_sky_dots[i], true);
    }
    s_sky_info = ui_label(v, F12, C_TEXT, 0, 0, "");
}

static void build_signals(lv_obj_t *v)
{
    ui_label(v, F14, C_MUTED, 0, -88, "Signal strength (dB-Hz)");
    for (int i = 0; i < NBARS; i++) {
        int x = -77 + i * 14;
        s_bars[i] = ui_box(v, 10, 4, C_DIM, 2);
        lv_obj_align(s_bars[i], LV_ALIGN_BOTTOM_MID, x, -72);
        s_bar_lbl[i] = ui_label(v, F12, C_MUTED, x, 56, "");
        lv_obj_set_style_transform_rotation(s_bar_lbl[i], 900, 0);   /* 90.0 deg */
    }
    s_sig_info = ui_label(v, F12, C_MUTED, 0, 84, "green = used in fix");
}

static void build(lv_obj_t *scr)
{
    s_scr = scr;
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_grad_color(scr, HEX(0x000000), 0);
    s_ring = ui_ring(scr, 236, 6, C_MUTED, C_DIM, 100);
    s_views[0] = layer(scr);
    build_position(s_views[0]);
    s_views[1] = layer(scr);
    build_sky(s_views[1]);
    s_views[2] = layer(scr);
    build_signals(s_views[2]);
}

static void show_view(void)
{
    for (int i = 0; i < 3; i++) {
        if (i == s_view) lv_obj_set_hidden(s_views[i], false);
        else             lv_obj_set_hidden(s_views[i], true);
    }
}

static void enter(void)
{
    gnss_request(GNSS_USER_SCREEN, true);
    show_view();
}

static void leave(void)
{
    gnss_request(GNSS_USER_SCREEN, false);
}

/* 12.971599 -> "12.97160° N" */
static void fmt_coord(char *out, size_t len, double v, bool lat)
{
    char h = lat ? (v >= 0 ? 'N' : 'S') : (v >= 0 ? 'E' : 'W');
    snprintf(out, len, "%.5f\xC2\xB0 %c", fabs(v), h);
}

static void update(void)
{
    static gnss_state_t g;                   /* big: keep it off the stack */
    gnss_get(&g);
    bool fix = g.status >= GNSS_FIX_2D;
    uint32_t col = fix ? C_GREEN : (g.status == GNSS_OFF ? C_MUTED : C_HONEY);

    /* background tint + ring: the "positive" green when we have a fix */
    lv_obj_set_style_bg_color(s_scr, HEX(fix ? 0x06301A : g.status == GNSS_OFF ? 0x0F1115 : 0x2A1E05), 0);
    lv_obj_set_style_arc_color(s_ring, HEX(col), LV_PART_INDICATOR);
    int ring = fix ? 100 : (g.status == GNSS_OFF ? 0 : (int)((g.on_seconds * 7) % 100));
    lv_arc_set_value(s_ring, ring);

    char a[40], b[40];
    if (s_view == 0) {
        if (g.simulated) lv_label_set_text_fmt(s_status, "DEMO %s", gnss_status_name(g.status));
        else             lv_label_set_text(s_status, gnss_status_name(g.status));
        lv_obj_set_style_text_color(s_status, HEX(col), 0);
        if (fix || g.lat != 0) {
            fmt_coord(a, sizeof(a), g.lat, true);
            fmt_coord(b, sizeof(b), g.lon, false);
            lv_label_set_text(s_lat, a);
            lv_label_set_text(s_lon, b);
            lv_obj_set_style_text_color(s_lat, HEX(fix ? C_TEXT : C_MUTED), 0);
            lv_obj_set_style_text_color(s_lon, HEX(fix ? C_TEXT : C_MUTED), 0);
            lv_label_set_text_fmt(s_alt, LV_SYMBOL_UP " %.0f m   %.1f km/h", (double)g.alt_m, (double)g.speed_kmh);
        } else {
            lv_label_set_text(s_lat, g.status == GNSS_OFF ? "--" : "searching...");
            lv_label_set_text(s_lon, "");
            lv_label_set_text(s_alt, "");
        }
        lv_label_set_text_fmt(s_sats, "%u used / %u in view", g.sats_used, g.sats_in_view);
        if (g.ttff_s >= 0) {
            lv_label_set_text_fmt(s_extra, "HDOP %.1f   first fix %ld s", (double)g.hdop, (long)g.ttff_s);
        } else {
            lv_label_set_text_fmt(s_extra, "on for %lu s", (unsigned long)g.on_seconds);
        }
    } else if (s_view == 1) {
        int n = 0;
        for (int i = 0; i < g.nsats && i < GNSS_MAX_SATS; i++) {
            const gnss_sat_t *s = &g.sats[i];
            if (s->elev < 0 || (s->elev == 0 && s->az == 0)) {
                continue;
            }
            float r = (90.0f - s->elev) / 90.0f * 100.0f;      /* centre = overhead */
            float az = s->az * 3.14159f / 180.0f;
            lv_obj_t *d = s_sky_dots[n++];
            int size = s->snr > 40 ? 12 : s->snr > 25 ? 10 : s->snr > 0 ? 8 : 6;
            lv_obj_set_size(d, size, size);
            lv_obj_align(d, LV_ALIGN_CENTER, (int)(r * sinf(az)), (int)(-r * cosf(az)));
            lv_obj_set_style_bg_color(d, HEX(SYS_COLOR[s->sys % GNSS_SYS_COUNT]), 0);
            lv_obj_set_style_bg_opa(d, s->snr ? LV_OPA_COVER : LV_OPA_40, 0);
            lv_obj_set_style_border_width(d, s->used ? 2 : 0, 0);
            lv_obj_set_style_border_color(d, HEX(0xFFFFFF), 0);
            lv_obj_set_hidden(d, false);
        }
        for (int i = n; i < GNSS_MAX_SATS; i++) {
            lv_obj_set_hidden(s_sky_dots[i], true);
        }
        lv_label_set_text_fmt(s_sky_info, "%u/%u", g.sats_used, g.sats_in_view);
    } else {
        /* strongest NBARS satellites */
        int idx[GNSS_MAX_SATS];
        int n = g.nsats < GNSS_MAX_SATS ? g.nsats : GNSS_MAX_SATS;
        for (int i = 0; i < n; i++) idx[i] = i;
        for (int i = 0; i < n; i++) {                  /* simple selection sort */
            for (int j = i + 1; j < n; j++) {
                if (g.sats[idx[j]].snr > g.sats[idx[i]].snr) {
                    int tmp = idx[i]; idx[i] = idx[j]; idx[j] = tmp;
                }
            }
        }
        for (int i = 0; i < NBARS; i++) {
            if (i < n && g.sats[idx[i]].snr > 0) {
                const gnss_sat_t *s = &g.sats[idx[i]];
                int h = s->snr * 2;                    /* 50 dB-Hz -> 100 px */
                if (h > 110) h = 110;
                lv_obj_set_height(s_bars[i], h);
                lv_obj_set_style_bg_color(s_bars[i], HEX(s->used ? C_GREEN : SYS_COLOR[s->sys]), 0);
                lv_obj_set_style_bg_opa(s_bars[i], s->used ? LV_OPA_COVER : LV_OPA_60, 0);
                lv_label_set_text_fmt(s_bar_lbl[i], "%u", s->prn);
            } else {
                lv_obj_set_height(s_bars[i], 3);
                lv_obj_set_style_bg_color(s_bars[i], HEX(C_DIM), 0);
                lv_label_set_text(s_bar_lbl[i], "");
            }
        }
        int sys_used = 0;
        for (int k = 0; k < GNSS_SYS_COUNT; k++) sys_used += g.used_per_sys[k] ? 1 : 0;
        lv_label_set_text_fmt(s_sig_info, "%u used from %d systems", g.sats_used, sys_used);
    }
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (b != BTN_2) {
        return false;
    }
    if (t == BTN_EVT_SHORT) {
        s_view = (s_view + 1) % 3;
        show_view();
        update();
        return true;
    }
    if (t == BTN_EVT_LONG) {
        app_post(APP_EVT_MARK_POSITION, 0, 0);
        return true;
    }
    return false;
}

const ui_page_t page_gps = {
    .title = "GPS", .icon = LV_SYMBOL_GPS,
    .build = build, .enter = enter, .leave = leave, .update = update, .button = button,
};
