/*
 * =============================================================================
 *  ui_priv.h  -  shared by the page files in main/ui/ (not used elsewhere)
 * =============================================================================
 *  Each page is a struct of small functions. ui_core.c keeps the list of
 *  pages and calls them:
 *    build(scr)   once, the first time the page is shown: create widgets
 *    enter()      every time the page becomes visible
 *    leave()      when another page is shown, or the screen turns off
 *    update()     5 times a second while visible (refresh numbers)
 *    button(b,t)  a button event; return true if the page used it, false
 *                 to let the core do the default (BTN1 = navigation)
 *    awake()      return true to keep the screen on (games...)
 *  Any of them may be NULL.
 * =============================================================================
 */
#pragma once

#include "ui.h"
#include <stdio.h>

typedef struct {
    const char *title;
    const char *icon;
    void (*build)(lv_obj_t *scr);
    void (*enter)(void);
    void (*leave)(void);
    void (*update)(void);
    bool (*button)(button_id_t b, button_event_type_t t);
    bool (*awake)(void);
} ui_page_t;

/* ---- the pages (one file each) ------------------------------------------ */
extern const ui_page_t page_face;
extern const ui_page_t page_gps;
extern const ui_page_t page_activity;
extern const ui_page_t page_stopwatch;
extern const ui_page_t page_timer;
extern const ui_page_t page_alarms;
extern const ui_page_t page_battery;
extern const ui_page_t page_phone;
extern const ui_page_t page_sun;
extern const ui_page_t page_level;
extern const ui_page_t page_games;
extern const ui_page_t page_settings;
extern const ui_page_t page_raisecal;     /* hidden: raise-to-wake calibration */

/* ---- face_adventure.c: the dash face, drawn inside page_face ---------- */
void adv_build(lv_obj_t *layer);
void adv_update(void);
void page_face_refresh(void);

/* ---- palette ---------------------------------------------------------------- */
#define C_BG      0x000000
#define C_CARD    0x14161C
#define C_TEXT    0xF5F5F4
#define C_MUTED   0x9CA3AF
#define C_DIM     0x2A2E37
#define C_HONEY   0xFFB300     /* BEEWATCH amber */
#define C_GREEN   0x22C55E     /* "good": GPS fix, charging, goal */
#define C_RED     0xEF4444
#define C_BLUE    0x38BDF8     /* Bluetooth */
#define C_PURPLE  0xA78BFA     /* games */
#define C_PINK    0xF472B6
#define C_TEAL    0x2DD4BF

#define HEX(c) lv_color_hex(c)

#define F12 (&lv_font_montserrat_12)
#define F14 (&lv_font_montserrat_14)
#define F16 (&lv_font_montserrat_16)
#define F20 (&lv_font_montserrat_20)
#define F24 (&lv_font_montserrat_24)
#define F28 (&lv_font_montserrat_28)
#define F36 (&lv_font_montserrat_36)
#define F48 (&lv_font_montserrat_48)

/** The user's accent colour (Settings > Theme). */
uint32_t ui_accent(void);

/* ---- widget helpers (ui_core.c) ------------------------------------------- */
lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color,
                   int x, int y, const char *text);
lv_obj_t *ui_ring(lv_obj_t *parent, int size, int width, uint32_t color,
                  uint32_t bg, int max);
lv_obj_t *ui_dot(lv_obj_t *parent, int size, uint32_t color, int x, int y);
lv_obj_t *ui_box(lv_obj_t *parent, int w, int h, uint32_t color, int radius);
void      ui_page_title(lv_obj_t *scr, const char *icon, const char *title, uint32_t color);

/** Send BTN events to the page only (no navigation) while true. Games and
 *  editors set this so BTN1 belongs to them. */
void ui_capture_buttons(bool capture);

/** Jump straight to a page. */
void ui_show_page(const ui_page_t *page);

/** Format helpers */
void ui_fmt_duration(char *out, size_t len, int64_t ms, bool hundredths);
