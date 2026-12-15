/*
 * =============================================================================
 *  page_battery.c  -  battery level and its 24-hour graph
 * =============================================================================
 *  BTN2 short : graph shows percent  <->  voltage
 * =============================================================================
 */
#include "ui_priv.h"
#include "battery.h"

#include <time.h>

static lv_obj_t *s_pct, *s_info, *s_chart, *s_axis, *s_left;
static lv_chart_series_t *s_ser;
static bool s_show_mv;
static uint32_t s_last_count = 0xFFFFFFFF;

static void build(lv_obj_t *scr)
{
    ui_label(scr, F14, C_MUTED, 0, -96, LV_SYMBOL_BATTERY_FULL "  BATTERY");
    s_pct  = ui_label(scr, F36, C_TEXT, 0, -66, "--%");
    s_info = ui_label(scr, F14, C_MUTED, 0, -36, "");

    s_chart = lv_chart_create(scr);
    lv_obj_set_size(s_chart, 186, 92);
    lv_obj_align(s_chart, LV_ALIGN_CENTER, 0, 22);
    lv_chart_set_type(s_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(s_chart, BATTERY_HISTORY);
    lv_chart_set_div_line_count(s_chart, 4, 5);
    lv_chart_set_axis_range(s_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
    lv_obj_set_style_bg_color(s_chart, HEX(0x0D0F14), 0);
    lv_obj_set_style_border_color(s_chart, HEX(C_DIM), 0);
    lv_obj_set_style_line_color(s_chart, HEX(0x1F2937), LV_PART_MAIN);
    lv_obj_set_style_line_width(s_chart, 2, LV_PART_ITEMS);
    lv_obj_set_style_size(s_chart, 0, 0, LV_PART_INDICATOR);      /* no point dots */
    lv_obj_set_style_radius(s_chart, 8, 0);
    s_ser = lv_chart_add_series(s_chart, HEX(C_GREEN), LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_values(s_chart, s_ser, LV_CHART_POINT_NONE);

    s_axis = ui_label(scr, F12, C_MUTED, 0, 76, "-24 h                     now");
    s_left = ui_label(scr, F14, C_TEXT, 0, 96, "");
}

static void fill_chart(void)
{
    static battery_point_t pts[BATTERY_HISTORY];
    int n = battery_history(pts, BATTERY_HISTORY);
    lv_chart_set_all_values(s_chart, s_ser, LV_CHART_POINT_NONE);
    if (s_show_mv) lv_chart_set_axis_range(s_chart, LV_CHART_AXIS_PRIMARY_Y, 3300, 4250);
    else           lv_chart_set_axis_range(s_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);

    /* x position by time: the right edge is "now", the left edge 24 h ago */
    time_t now = time(NULL);
    for (int i = 0; i < n; i++) {
        long age = (long)(now - (time_t)pts[i].utc);
        if (age < 0 || age >= 24 * 3600) continue;
        int x = BATTERY_HISTORY - 1 - (int)(age / 600);
        if (x < 0) continue;
        lv_chart_set_series_value_by_id(s_chart, s_ser, (uint32_t)x, s_show_mv ? pts[i].mv : pts[i].percent);
    }
    lv_chart_refresh(s_chart);
}

static void update(void)
{
    battery_state_t b;
    battery_get(&b);
    uint32_t col = b.charging ? C_GREEN : b.percent < 15 ? C_RED : b.percent < 35 ? C_HONEY : C_GREEN;
    lv_label_set_text_fmt(s_pct, "%s%u%%", b.charging ? LV_SYMBOL_CHARGE " " : "", b.percent);
    lv_obj_set_style_text_color(s_pct, HEX(col), 0);
    lv_label_set_text_fmt(s_info, "%u.%02u V   %s", b.mv / 1000, b.mv % 1000 / 10,
                          b.charging ? "charging" : "on battery");
    lv_chart_set_series_color(s_chart, s_ser, HEX(col));

    if (b.charging)            lv_label_set_text(s_left, "plugged in");
    else if (b.hours_left >= 0) lv_label_set_text_fmt(s_left, "~%d h left  (%.1f %%/h)", b.hours_left,
                                                     (double)b.drain_pct_h);
    else                        lv_label_set_text(s_left, "estimating...");

    /* the graph only changes every 10 minutes */
    uint32_t count = (uint32_t)(time(NULL) / 600);
    if (count != s_last_count) {
        s_last_count = count;
        fill_chart();
    }
}

static void enter(void) { s_last_count = 0xFFFFFFFF; }

static bool button(button_id_t b, button_event_type_t t)
{
    if (b == BTN_2 && t == BTN_EVT_SHORT) {
        s_show_mv = !s_show_mv;
        fill_chart();
        ui_toast(NULL, s_show_mv ? "Graph: voltage" : "Graph: percent", C_MUTED);
        return true;
    }
    return false;
}

const ui_page_t page_battery = {
    .title = "Battery", .icon = LV_SYMBOL_BATTERY_FULL,
    .build = build, .enter = enter, .update = update, .button = button,
};
