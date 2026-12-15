/*
 * =============================================================================
 *  page_timer.c  -  countdown timer
 * =============================================================================
 *  BTN2 short : start / pause / continue
 *  BTN2 long  : stopped -> next preset (1, 3, 5, 10, 15, 25, 30, 60 min)
 *               running -> cancel
 *  The watch may deep-sleep while it runs; it wakes up exactly at the end.
 * =============================================================================
 */
#include "ui_priv.h"
#include "clockapps.h"

static lv_obj_t *s_ring, *s_time, *s_hint;

static void build(lv_obj_t *scr)
{
    s_ring = ui_ring(scr, 232, 14, C_TEAL, 0x0F2A28, 1000);
    ui_label(scr, F14, C_MUTED, 0, -66, LV_SYMBOL_BELL "  TIMER");
    s_time = ui_label(scr, F48, C_TEXT, 0, -10, "05:00");
    s_hint = ui_label(scr, F14, C_MUTED, 0, 44, "");
}

static void update(void)
{
    countdown_t c;
    countdown_get(&c);
    char buf[24];
    ui_fmt_duration(buf, sizeof(buf), (int64_t)c.remaining_s * 1000, false);
    lv_label_set_text(s_time, buf);
    lv_arc_set_value(s_ring, c.preset_s ? (int)((int64_t)c.remaining_s * 1000 / c.preset_s) : 0);
    if (!c.running)      lv_label_set_text(s_hint, "BTN2 start\nlong = change time");
    else if (c.paused)   lv_label_set_text(s_hint, "paused\nlong = cancel");
    else                 lv_label_set_text(s_hint, "running\nlong = cancel");
    lv_obj_set_style_arc_color(s_ring, HEX(c.running && !c.paused ? C_TEAL : C_MUTED), LV_PART_INDICATOR);
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (b != BTN_2) return false;
    countdown_t c;
    countdown_get(&c);
    if (t == BTN_EVT_SHORT) {
        countdown_start_pause();
    } else if (t == BTN_EVT_LONG) {
        if (c.running) countdown_reset();
        else countdown_next_preset();
    } else {
        return false;
    }
    update();
    return true;
}

const ui_page_t page_timer = {
    .title = "Timer", .icon = LV_SYMBOL_BELL,
    .build = build, .update = update, .button = button,
};
