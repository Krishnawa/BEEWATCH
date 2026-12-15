/*
 * =============================================================================
 *  ui_core.c  -  page list, navigation, toasts, overlays, helpers
 * =============================================================================
 *
 *  Each page gets its own LVGL "screen", built the first time it is shown
 *  (that keeps start-up fast, which matters because every wake-up from deep
 *  sleep is a fresh start). Toasts and overlays live on lv_layer_top(), a
 *  special layer that is always drawn above whichever screen is loaded.
 * =============================================================================
 */
#include "ui_priv.h"
#include "settings.h"

#include <string.h>
#include <math.h>

static const ui_page_t *const PAGES[] = {
    &page_face, &page_gps, &page_activity, &page_stopwatch, &page_timer,
    &page_alarms, &page_battery, &page_phone, &page_sun, &page_level,
    &page_games, &page_settings,
    /* hidden pages: not in the BTN1 rotation, opened with ui_show_page() */
    &page_raisecal,
};
#define NPAGES ((int)(sizeof(PAGES) / sizeof(PAGES[0])))
#define NVIS   12                      /* pages reached with BTN1 */

static lv_obj_t *s_scr[NPAGES];
static int       s_cur = -1;
static bool      s_capture;
static bool      s_visible;            /* screen lit */
static lv_obj_t *s_overlay;
static lv_obj_t *s_nav;                /* page dots + title, shown briefly */
static lv_timer_t *s_nav_timer;

static const uint32_t ACCENTS[] = { C_HONEY, C_BLUE, C_GREEN, C_PINK, C_PURPLE, C_TEAL };

uint32_t ui_accent(void)
{
    return ACCENTS[settings_get()->accent % (sizeof(ACCENTS) / sizeof(ACCENTS[0]))];
}

/* ---- helpers ---------------------------------------------------------------- */
lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color,
                   int x, int y, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, HEX(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, x, y);
    return l;
}

lv_obj_t *ui_ring(lv_obj_t *parent, int size, int width, uint32_t color, uint32_t bg, int max)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_set_size(a, size, size);
    lv_obj_center(a);
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_range(a, 0, max);
    lv_arc_set_value(a, 0);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_set_clickable(a, false);
    lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, HEX(bg), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, HEX(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    return a;
}

lv_obj_t *ui_dot(lv_obj_t *parent, int size, uint32_t color, int x, int y)
{
    lv_obj_t *d = lv_obj_create(parent);
    lv_obj_remove_style_all(d);
    lv_obj_set_size(d, size, size);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, HEX(color), 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_align(d, LV_ALIGN_CENTER, x, y);
    return d;
}

lv_obj_t *ui_box(lv_obj_t *parent, int w, int h, uint32_t color, int radius)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, radius, 0);
    lv_obj_set_style_bg_color(b, HEX(color), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(b, false); lv_obj_set_clickable(b, false);
    return b;
}

void ui_page_title(lv_obj_t *scr, const char *icon, const char *title, uint32_t color)
{
    char buf[48];
    snprintf(buf, sizeof(buf), "%s  %s", icon, title);
    ui_label(scr, F14, color, 0, -96, buf);
}

void ui_fmt_duration(char *out, size_t len, int64_t ms, bool hundredths)
{
    if (ms < 0) ms = 0;
    int64_t s = ms / 1000;
    int h = (int)(s / 3600), m = (int)(s / 60 % 60), sec = (int)(s % 60);
    if (hundredths) {
        int cs = (int)(ms / 10 % 100);
        if (h) snprintf(out, len, "%d:%02d:%02d", h, m, sec);
        else   snprintf(out, len, "%02d:%02d.%02d", m, sec, cs);
    } else {
        if (h) snprintf(out, len, "%d:%02d:%02d", h, m, sec);
        else   snprintf(out, len, "%02d:%02d", m, sec);
    }
}

static lv_obj_t *new_screen(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, HEX(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(scr, false);
    return scr;
}

/* ---- page dots: which page am I on? --------------------------------------- */
static void nav_hide_cb(lv_timer_t *t)
{
    (void)t;
    if (s_nav) {
        lv_obj_set_hidden(s_nav, true);
    }
}

static void show_nav(void)
{
    if (s_nav) {
        lv_obj_delete(s_nav);
    }
    s_nav = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_nav);
    lv_obj_set_size(s_nav, 240, 240);
    lv_obj_set_clickable(s_nav, false); lv_obj_set_scrollable(s_nav, false);
    /* dots along the bottom edge of the circle */
    if (s_cur >= NVIS) {
        return;                         /* hidden page: no dots */
    }
    for (int i = 0; i < NVIS; i++) {
        float ang = (90.0f + (i - (NVIS - 1) / 2.0f) * 7.0f) * 3.14159f / 180.0f;
        int x = (int)(112 * cosf(ang));
        int y = (int)(112 * sinf(ang));
        ui_dot(s_nav, i == s_cur ? 8 : 5, i == s_cur ? ui_accent() : C_DIM, x, y);
    }
    if (!s_nav_timer) {
        s_nav_timer = lv_timer_create(nav_hide_cb, 1500, NULL);
    }
    lv_timer_reset(s_nav_timer);
    lv_timer_resume(s_nav_timer);
}

/* ---- navigation --------------------------------------------------------------- */
static void show_index(int idx, bool animate)
{
    if (idx == s_cur) {
        return;
    }
    if (s_cur >= 0 && PAGES[s_cur]->leave) {
        PAGES[s_cur]->leave();
    }
    s_capture = false;
    if (!s_scr[idx]) {
        s_scr[idx] = new_screen();
        if (PAGES[idx]->build) {
            PAGES[idx]->build(s_scr[idx]);
        }
    }
    int dir = (idx > s_cur) ? 1 : -1;
    s_cur = idx;
    if (PAGES[idx]->enter) {
        PAGES[idx]->enter();
    }
    if (PAGES[idx]->update) {
        PAGES[idx]->update();
    }
    if (animate && s_visible) {
        /* 1.3.0: a slightly longer slide (260 ms) that starts fast and
         * glides to a stop ("ease out"), like a phone. LVGL's default is a
         * constant-speed slide, which looks mechanical; we swap in the
         * easing curve on the two animations it just created. */
        lv_obj_t *old_scr = lv_screen_active();
        lv_screen_load_anim(s_scr[idx], dir > 0 ? LV_SCREEN_LOAD_ANIM_MOVE_LEFT : LV_SCREEN_LOAD_ANIM_MOVE_RIGHT,
                            260, 0, false);
        lv_anim_t *a = lv_anim_get(s_scr[idx], NULL);
        if (a) lv_anim_set_path_cb(a, lv_anim_path_ease_out);
        a = old_scr ? lv_anim_get(old_scr, NULL) : NULL;
        if (a) lv_anim_set_path_cb(a, lv_anim_path_ease_out);
        show_nav();
    } else {
        lv_screen_load(s_scr[idx]);
    }
}

void ui_show_page(const ui_page_t *page)
{
    for (int i = 0; i < NPAGES; i++) {
        if (PAGES[i] == page) {
            show_index(i, true);
        }
    }
}

void ui_go_home(void) { show_index(0, s_cur > 0); }

void ui_capture_buttons(bool capture) { s_capture = capture; }

static void update_cb(lv_timer_t *t)
{
    (void)t;
    if (s_visible && s_cur >= 0 && PAGES[s_cur]->update) {
        PAGES[s_cur]->update();
    }
}

/* ---- splash -------------------------------------------------------------------- */
static void splash_anim_cb(void *arc, int32_t v)
{
    lv_arc_set_value((lv_obj_t *)arc, v);
}

static void build_splash(void)
{
    lv_obj_t *scr = new_screen();
    lv_obj_set_style_bg_color(scr, HEX(0x0B0B0F), 0);
    lv_obj_t *ring = ui_ring(scr, 232, 6, C_HONEY, C_DIM, 100);
    ui_label(scr, F36, C_HONEY, 0, -14, "BEEWATCH");
    ui_label(scr, F20, C_TEXT, 0, 24, "MK-2");
    ui_label(scr, F12, C_MUTED, 0, 62, "GNSS  " LV_SYMBOL_BLUETOOTH "  ESP32-S3");

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ring);
    lv_anim_set_exec_cb(&a, splash_anim_cb);
    lv_anim_set_values(&a, 0, 100);
    lv_anim_set_duration(&a, 1500);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
    lv_screen_load(scr);
}

/* ---- public ----------------------------------------------------------------------- */
void ui_init(bool splash)
{
    /* Dark theme defaults for every widget. */
    lv_display_t *d = lv_display_get_default();
    lv_theme_t *th = lv_theme_default_init(d, HEX(C_HONEY), HEX(C_BLUE), true, F14);
    lv_display_set_theme(d, th);

    lv_timer_create(update_cb, 200, NULL);
    if (splash) {
        build_splash();
    } else {
        show_index(0, false);
    }
}

void ui_screen_on(void)
{
    s_visible = true;
    /* Coming back after a while: start at the watch face, except on pages
     * you are probably still looking at. */
    const ui_page_t *p = s_cur >= 0 ? PAGES[s_cur] : NULL;
    if (s_cur < 0) {
        show_index(0, false);
    } else if (p != &page_stopwatch && p != &page_timer && p != &page_games && p != &page_raisecal) {
        show_index(0, false);
        if (PAGES[0]->enter) PAGES[0]->enter();
    } else if (p->enter) {
        p->enter();
    }
    if (s_cur >= 0 && PAGES[s_cur]->update) {
        PAGES[s_cur]->update();
    }
    lv_refr_now(NULL);                  /* draw before the light comes on */
}

void ui_screen_off(void)
{
    s_visible = false;
    if (s_cur >= 0 && PAGES[s_cur]->leave) {
        PAGES[s_cur]->leave();
    }
}

void ui_handle_button(button_id_t b, button_event_type_t t)
{
    if (s_cur < 0) {
        return;
    }
    const ui_page_t *p = PAGES[s_cur];
    bool used = p->button ? p->button(b, t) : false;
    if (used || s_capture || b != BTN_1) {
        return;
    }
    switch (t) {
    case BTN_EVT_SHORT: show_index(s_cur >= NVIS ? 0 : (s_cur + 1) % NVIS, true); break;
    case BTN_EVT_LONG:  show_index(s_cur >= NVIS ? 0 : (s_cur + NVIS - 1) % NVIS, true); break;
    case BTN_EVT_HOLD:  ui_go_home(); break;
    default: break;
    }
}

bool ui_wants_awake(void)
{
    return s_cur >= 0 && PAGES[s_cur]->awake && PAGES[s_cur]->awake();
}

/* ---- toast ------------------------------------------------------------------------- */
void ui_toast(const char *icon, const char *text, uint32_t color)
{
    lv_obj_t *t = ui_box(lv_layer_top(), 180, 34, 0x1F2430, 17);
    lv_obj_align(t, LV_ALIGN_BOTTOM_MID, 0, -26);
    lv_obj_set_style_border_color(t, HEX(color), 0);
    lv_obj_set_style_border_width(t, 2, 0);
    char buf[64];
    snprintf(buf, sizeof(buf), "%s  %s", icon ? icon : "", text);
    lv_obj_t *l = ui_label(t, F14, C_TEXT, 0, 0, buf);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, 168);
    lv_obj_fade_in(t, 150, 0);
    lv_obj_delete_delayed(t, 2200);
}

/* ---- overlays ------------------------------------------------------------------------ */
static lv_obj_t *s_ovl_ring;

static void pulse_cb(void *obj, int32_t v)
{
    lv_obj_set_style_arc_opa((lv_obj_t *)obj, (lv_opa_t)v, LV_PART_INDICATOR);
}

static lv_obj_t *overlay_base(uint32_t color, const char *icon, const char *title)
{
    ui_overlay_close();
    s_overlay = ui_box(lv_layer_top(), 240, 240, 0x050507, 120);
    lv_obj_center(s_overlay);
    s_ovl_ring = ui_ring(s_overlay, 236, 10, color, 0x101216, 100);
    lv_arc_set_value(s_ovl_ring, 100);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_ovl_ring);
    lv_anim_set_exec_cb(&a, pulse_cb);
    lv_anim_set_values(&a, 60, 255);
    lv_anim_set_duration(&a, 500);
    lv_anim_set_reverse_duration(&a, 500);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);

    ui_label(s_overlay, F36, color, 0, -58, icon);
    ui_label(s_overlay, F24, C_TEXT, 0, -14, title);
    return s_overlay;
}

void ui_overlay_alarm(int index)
{
    lv_obj_t *o = overlay_base(C_HONEY, LV_SYMBOL_BELL, "Alarm");
    alarm_t *a = &alarms_get()[index % ALARM_COUNT];
    char buf[16];
    snprintf(buf, sizeof(buf), "%02u:%02u", a->hour, a->minute);
    ui_label(o, F48, C_TEXT, 0, 30, buf);
    ui_label(o, F12, C_MUTED, 0, 76, "BTN1 snooze   BTN2 stop");
}

void ui_overlay_timer_done(void)
{
    lv_obj_t *o = overlay_base(C_TEAL, LV_SYMBOL_BELL, "Time's up!");
    ui_label(o, F14, C_MUTED, 0, 40, "press any button");
}

void ui_overlay_find(void)
{
    lv_obj_t *o = overlay_base(C_BLUE, LV_SYMBOL_BLUETOOTH, "Here I am!");
    ui_label(o, F14, C_MUTED, 0, 28, "Your phone is looking\nfor this watch");
    ui_label(o, F12, C_MUTED, 0, 76, "press a button to stop");
}

void ui_overlay_message(const char *text)
{
    lv_obj_t *o = overlay_base(C_BLUE, LV_SYMBOL_CALL, "Message");
    lv_obj_t *l = ui_label(o, F16, C_TEXT, 0, 34, text);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, 180);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 36);
}

void ui_overlay_close(void)
{
    if (s_overlay) {
        lv_anim_delete(s_ovl_ring, NULL);
        lv_obj_delete(s_overlay);
        s_overlay = NULL;
        s_ovl_ring = NULL;
    }
}

void ui_refresh_settings(void)
{
    page_face_refresh();
    if (s_cur >= 0 && PAGES[s_cur]->update) {
        PAGES[s_cur]->update();
    }
}

void ui_open_raise_calibration(void)
{
    ui_show_page(&page_raisecal);
}
