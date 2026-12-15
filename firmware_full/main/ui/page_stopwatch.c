/*
 * =============================================================================
 *  page_stopwatch.c
 * =============================================================================
 *  BTN2 short : start / stop
 *  BTN2 long  : running -> lap,  stopped -> reset
 *  Keeps running in deep sleep (it is based on the real-time clock).
 * =============================================================================
 */
#include "ui_priv.h"
#include "clockapps.h"
#include <string.h>

static lv_obj_t *s_ring, *s_time, *s_state, *s_laps;

static void build(lv_obj_t *scr)
{
    s_ring = ui_ring(scr, 232, 6, C_TEAL, C_DIM, 60000);
    ui_label(scr, F14, C_MUTED, 0, -76, LV_SYMBOL_LOOP "  STOPWATCH");
    s_time = ui_label(scr, F36, C_TEXT, 0, -30, "00:00.00");
    s_state = ui_label(scr, F14, C_MUTED, 0, 4, "BTN2 start");
    s_laps = ui_label(scr, F14, C_TEXT, 0, 52, "");
}

static void update(void)
{
    stopwatch_t sw;
    stopwatch_get(&sw);
    char buf[24];
    ui_fmt_duration(buf, sizeof(buf), sw.elapsed_ms, true);
    lv_label_set_text(s_time, buf);
    lv_arc_set_value(s_ring, (int)(sw.elapsed_ms % 60000));
    lv_label_set_text(s_state, sw.running ? "running  -  long = lap" : sw.elapsed_ms ? "stopped  -  long = reset" : "BTN2 start");
    lv_obj_set_style_text_color(s_time, HEX(sw.running ? C_TEXT : C_MUTED), 0);

    char laps[128] = "";
    for (int i = 0; i < sw.nlaps && i < 3; i++) {
        char l[24], line[40];
        ui_fmt_duration(l, sizeof(l), sw.laps[i], true);
        snprintf(line, sizeof(line), "Lap %d   %s\n", sw.nlaps - i, l);
        strncat(laps, line, sizeof(laps) - strlen(laps) - 1);
    }
    lv_label_set_text(s_laps, laps);
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (b != BTN_2) return false;
    if (t == BTN_EVT_SHORT) { stopwatch_start_stop(); update(); return true; }
    if (t == BTN_EVT_LONG)  { stopwatch_lap_or_reset(); update(); return true; }
    return false;
}

const ui_page_t page_stopwatch = {
    .title = "Stopwatch", .icon = LV_SYMBOL_LOOP,
    .build = build, .update = update, .button = button,
};
