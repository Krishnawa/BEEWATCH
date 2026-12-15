/*
 * =============================================================================
 *  ui.c  -  building the bring-up screens with LVGL
 * =============================================================================
 *
 *  LVGL in 60 seconds
 *  ------------------
 *  - Everything on screen is an "object" (lv_obj_t): a label, a circle, an arc.
 *  - Objects live inside a parent. A "screen" is an object with no parent.
 *  - You create an object, set its position/size/style, and LVGL redraws it
 *    by itself whenever something changes. You never "draw" by hand.
 *  - Positions here use lv_obj_align(obj, LV_ALIGN_CENTER, x, y):
 *    (0, 0) is the middle of the round screen, x grows to the right,
 *    y grows DOWNWARDS. The screen is 240 x 240, so the edge is about 120
 *    pixels from the middle. Keep text within ~100 px so the round corners
 *    do not cut it off.
 *
 *  Colours are written as 0xRRGGBB, just like on a web page.
 * =============================================================================
 */
#include "ui.h"

#include <stdio.h>
#include "lvgl.h"
#include "esp_timer.h"      /* esp_timer_get_time(): microseconds since boot */
#include "esp_idf_version.h"

/* ---- Our colour palette --------------------------------------------------- */
#define COL_HONEY   lv_color_hex(0xFFA41B)   /* BEEWATCH orange/amber      */
#define COL_DIM     lv_color_hex(0x3A3A3A)   /* dark grey for "off" parts  */
#define COL_TEXT    lv_color_hex(0xFFFFFF)
#define COL_SUBTLE  lv_color_hex(0x9A9A9A)
#define COL_BG      lv_color_hex(0x000000)

/* ---- The list of pages ---------------------------------------------------- */
enum {
    PAGE_STATUS = 0,
    PAGE_RED, PAGE_GREEN, PAGE_BLUE, PAGE_WHITE, PAGE_BLACK,
    PAGE_GEOMETRY,
    PAGE_COUNT
};

static lv_obj_t *s_pages[PAGE_COUNT];   /* one LVGL screen per page        */
static int       s_page = PAGE_STATUS;  /* which page is showing           */

/* Things on the STATUS page we need to update later. */
static lv_obj_t *s_ring;                /* brightness arc around the edge  */
static lv_obj_t *s_btn_dot[2];          /* the two button circles          */
static lv_obj_t *s_last_evt;            /* "BTN1  SHORT"                   */
static lv_obj_t *s_uptime;              /* "up 00:01:23"                   */
static lv_obj_t *s_light;               /* "light 70 %"                    */

/* ---------------------------------------------------------------------------
 *  Small helpers to keep the page-building code short
 * ------------------------------------------------------------------------- */

/* A new, empty, black screen. */
static lv_obj_t *new_screen(lv_color_t bg)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, bg, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);       /* fully opaque */
    lv_obj_set_scrollable(scr, false);     /* no scrolling */
    return scr;
}

/* A text label at (x, y) from the centre, with a font and colour. */
static lv_obj_t *add_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                           lv_color_t color, int x, int y)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, x, y);
    return l;
}

/* An empty circle outline of the given diameter, centred at (x, y). */
static lv_obj_t *add_circle(lv_obj_t *parent, int diameter, lv_color_t border,
                            int border_w, int x, int y)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_set_size(c, diameter, diameter);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);     /* make it round   */
    lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);        /* hollow inside   */
    lv_obj_set_style_border_color(c, border, 0);
    lv_obj_set_style_border_width(c, border_w, 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_set_scrollable(c, false);
    lv_obj_align(c, LV_ALIGN_CENTER, x, y);
    return c;
}

/* ---------------------------------------------------------------------------
 *  Uptime: an LVGL timer calls this once per second. LVGL timers run inside
 *  the LVGL task, so here we may touch objects without taking the lock.
 * ------------------------------------------------------------------------- */
static void uptime_cb(lv_timer_t *t)
{
    (void)t;
    uint32_t s = (uint32_t)(esp_timer_get_time() / 1000000);   /* us -> s */
    lv_label_set_text_fmt(s_uptime, "up %02lu:%02lu:%02lu",
                          (unsigned long)(s / 3600),
                          (unsigned long)(s / 60 % 60),
                          (unsigned long)(s % 60));
}

/* ---------------------------------------------------------------------------
 *  Page builders
 * ------------------------------------------------------------------------- */

static lv_obj_t *build_splash(void)
{
    lv_obj_t *scr = new_screen(COL_BG);
    add_circle(scr, 236, COL_HONEY, 3, 0, 0);
    add_label(scr, "BEEWATCH", &lv_font_montserrat_28, COL_HONEY, 0, -14);
    add_label(scr, "MK-2", &lv_font_montserrat_20, COL_TEXT, 0, 18);

    char ver[40];
    snprintf(ver, sizeof(ver), "ESP-IDF %s", esp_get_idf_version());
    add_label(scr, ver, &lv_font_montserrat_14, COL_SUBTLE, 0, 60);
    return scr;
}

static lv_obj_t *build_status(void)
{
    lv_obj_t *scr = new_screen(COL_BG);

    /* Brightness ring: an "arc" widget going all the way round (0..360 deg),
     * starting at the top (rotation 270), showing 0..100 %. */
    s_ring = lv_arc_create(scr);
    lv_obj_set_size(s_ring, 236, 236);
    lv_obj_center(s_ring);
    lv_arc_set_rotation(s_ring, 270);
    lv_arc_set_bg_angles(s_ring, 0, 360);
    lv_arc_set_range(s_ring, 0, 100);
    lv_obj_remove_style(s_ring, NULL, LV_PART_KNOB);       /* no drag handle  */
    lv_obj_set_clickable(s_ring, false);
    lv_obj_set_style_arc_width(s_ring, 6, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_ring, 6, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_ring, COL_DIM, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_ring, COL_HONEY, LV_PART_INDICATOR);

    add_label(scr, "BEEWATCH", &lv_font_montserrat_28, COL_HONEY, 0, -72);
    add_label(scr, "bring-up test", &lv_font_montserrat_14, COL_SUBTLE, 0, -46);

    /* Two button "lights". Filled honey colour while the button is held. */
    for (int i = 0; i < 2; i++) {
        int x = (i == 0) ? -36 : 36;
        s_btn_dot[i] = add_circle(scr, 54, COL_HONEY, 3, x, -2);
        lv_obj_set_style_bg_color(s_btn_dot[i], COL_HONEY, 0);
        lv_obj_t *num = add_label(s_btn_dot[i], i == 0 ? "1" : "2",
                                  &lv_font_montserrat_20, COL_TEXT, 0, 0);
        lv_obj_center(num);
    }

    s_last_evt = add_label(scr, "press a button", &lv_font_montserrat_20,
                           COL_TEXT, 0, 46);
    s_light    = add_label(scr, "light --", &lv_font_montserrat_14, COL_SUBTLE, 0, 74);
    s_uptime   = add_label(scr, "up 00:00:00", &lv_font_montserrat_14, COL_SUBTLE, 0, 92);

    lv_timer_create(uptime_cb, 1000, NULL);
    return scr;
}

/* A full-screen colour for spotting dead pixels, colour-order mistakes and
 * backlight bleed. The name is printed in a contrasting colour. If the RED
 * page looks blue, the panel colour order (BGR/RGB in display.c) is wrong. */
static lv_obj_t *build_colour(const char *name, uint32_t rgb, uint32_t text_rgb, int n)
{
    lv_obj_t *scr = new_screen(lv_color_hex(rgb));
    add_label(scr, name, &lv_font_montserrat_48, lv_color_hex(text_rgb), 0, -10);

    char buf[16];
    snprintf(buf, sizeof(buf), "%d / %d", n, PAGE_COUNT - 1);
    add_label(scr, buf, &lv_font_montserrat_14, lv_color_hex(text_rgb), 0, 40);
    return scr;
}

/* Rings, a cross and "TOP": checks the picture is centred, the right way up
 * and not mirrored (the text must read normally). */
static lv_obj_t *build_geometry(void)
{
    lv_obj_t *scr = new_screen(COL_BG);
    add_circle(scr, 239, COL_HONEY, 1, 0, 0);    /* should touch the edge */
    add_circle(scr, 180, COL_SUBTLE, 1, 0, 0);
    add_circle(scr, 120, COL_SUBTLE, 1, 0, 0);
    add_circle(scr, 60,  COL_SUBTLE, 1, 0, 0);

    /* Lines need their points to stay in memory, hence "static". */
    static lv_point_precise_t h[] = { {0, 120}, {239, 120} };
    static lv_point_precise_t v[] = { {120, 0}, {120, 239} };
    lv_obj_t *lh = lv_line_create(scr);
    lv_line_set_points(lh, h, 2);
    lv_obj_t *lv = lv_line_create(scr);
    lv_line_set_points(lv, v, 2);
    lv_obj_set_style_line_color(lh, COL_DIM, 0);
    lv_obj_set_style_line_color(lv, COL_DIM, 0);

    add_label(scr, "TOP", &lv_font_montserrat_20, COL_HONEY, 0, -95);
    add_label(scr, "L", &lv_font_montserrat_20, COL_TEXT, -95, 0);
    add_label(scr, "R", &lv_font_montserrat_20, COL_TEXT,  95, 0);
    add_label(scr, "6 / 6", &lv_font_montserrat_14, COL_SUBTLE, 0, 95);
    return scr;
}

/* ---------------------------------------------------------------------------
 *  Public functions (listed in ui.h)
 * ------------------------------------------------------------------------- */

void ui_init(void)
{
    s_pages[PAGE_STATUS]   = build_status();
    s_pages[PAGE_RED]      = build_colour("RED",   0xFF0000, 0xFFFFFF, 1);
    s_pages[PAGE_GREEN]    = build_colour("GREEN", 0x00FF00, 0x000000, 2);
    s_pages[PAGE_BLUE]     = build_colour("BLUE",  0x0000FF, 0xFFFFFF, 3);
    s_pages[PAGE_WHITE]    = build_colour("WHITE", 0xFFFFFF, 0x000000, 4);
    s_pages[PAGE_BLACK]    = build_colour("BLACK", 0x000000, 0x5A5A5A, 5);
    s_pages[PAGE_GEOMETRY] = build_geometry();

    lv_screen_load(build_splash());
}

void ui_show_status_page(void)
{
    s_page = PAGE_STATUS;
    lv_screen_load(s_pages[PAGE_STATUS]);
}

static void show_page(int p)
{
    s_page = (p + PAGE_COUNT) % PAGE_COUNT;   /* wrap around both ways */
    lv_screen_load(s_pages[s_page]);
}

void ui_next_page(void) { show_page(s_page + 1); }
void ui_prev_page(void) { show_page(s_page - 1); }

void ui_set_button_down(int button, bool down)
{
    if (button < 0 || button > 1) {
        return;
    }
    /* Filled when pressed, hollow when released. */
    lv_obj_set_style_bg_opa(s_btn_dot[button], down ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
}

void ui_set_last_event(const char *text)
{
    lv_label_set_text(s_last_evt, text);
}

void ui_set_brightness(uint8_t percent)
{
    lv_arc_set_value(s_ring, percent);
    lv_label_set_text_fmt(s_light, "light %u %%", percent);   /* %% prints "%" */
}

void ui_show_message(const char *text)
{
    lv_obj_t *scr = new_screen(COL_BG);
    add_label(scr, text, &lv_font_montserrat_20, COL_HONEY, 0, 0);
    lv_screen_load(scr);
}
