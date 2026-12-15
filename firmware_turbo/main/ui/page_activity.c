/*
 * =============================================================================
 *  page_activity.c  -  steps, distance, calories, and the last 7 days
 * =============================================================================
 *  BTN2 short : today's rings  <->  7-day bar chart
 * =============================================================================
 */
#include "ui_priv.h"
#include "motion.h"

static int s_view;
static lv_obj_t *s_today, *s_week;
static lv_obj_t *s_ring, *s_ring2, *s_steps, *s_goal, *s_dist, *s_kcal, *s_active;
static lv_obj_t *s_chart, *s_week_info;
static lv_chart_series_t *s_ser;

static lv_obj_t *layer(lv_obj_t *p)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, 240, 240);
    lv_obj_center(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    return o;
}

static void build(lv_obj_t *scr)
{
    s_today = layer(scr);
    s_ring  = ui_ring(s_today, 232, 12, C_GREEN, 0x0F2A1A, 1000);
    s_ring2 = ui_ring(s_today, 204, 8, C_HONEY, 0x2A220F, 60);   /* active minutes / 60 */
    ui_label(s_today, F14, C_MUTED, 0, -62, LV_SYMBOL_SHUFFLE "  STEPS");
    s_steps = ui_label(s_today, F48, C_TEXT, 0, -22, "0");
    s_goal  = ui_label(s_today, F14, C_MUTED, 0, 12, "of 8000");
    s_dist  = ui_label(s_today, F16, C_TEXT, -40, 44, "0.0 km");
    s_kcal  = ui_label(s_today, F16, C_TEXT, 40, 44, "0 kcal");
    s_active = ui_label(s_today, F12, C_HONEY, 0, 70, "0 active min");

    s_week = layer(scr);
    ui_label(s_week, F14, C_MUTED, 0, -88, "Last 7 days");
    s_chart = lv_chart_create(s_week);
    lv_obj_set_size(s_chart, 170, 110);
    lv_obj_align(s_chart, LV_ALIGN_CENTER, 0, 0);
    lv_chart_set_type(s_chart, LV_CHART_TYPE_BAR);
    lv_chart_set_point_count(s_chart, 7);
    lv_chart_set_div_line_count(s_chart, 3, 0);
    lv_obj_set_style_bg_opa(s_chart, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_chart, 0, 0);
    lv_obj_set_style_line_color(s_chart, HEX(C_DIM), 0);
    lv_obj_set_style_radius(s_chart, 4, LV_PART_ITEMS);
    lv_obj_set_style_pad_column(s_chart, 6, 0);
    s_ser = lv_chart_add_series(s_chart, HEX(C_GREEN), LV_CHART_AXIS_PRIMARY_Y);
    s_week_info = ui_label(s_week, F12, C_MUTED, 0, 72, "");
    lv_obj_set_hidden(s_week, true);
}

static void update(void)
{
    activity_t a;
    activity_get(&a);
    if (s_view == 0) {
        uint32_t pm = a.goal ? a.steps_today * 1000 / a.goal : 0;
        lv_arc_set_value(s_ring, pm > 1000 ? 1000 : (int)pm);
        lv_arc_set_value(s_ring2, a.active_min > 60 ? 60 : a.active_min);
        lv_obj_set_style_arc_color(s_ring, HEX(a.steps_today >= a.goal ? C_GREEN : 0x16A34A), LV_PART_INDICATOR);
        lv_label_set_text_fmt(s_steps, "%lu", (unsigned long)a.steps_today);
        lv_label_set_text_fmt(s_goal, "of %lu  (%lu%%)", (unsigned long)a.goal, (unsigned long)(pm / 10));
        lv_label_set_text_fmt(s_dist, "%lu.%lu km", (unsigned long)(a.distance_m / 1000),
                              (unsigned long)(a.distance_m % 1000 / 100));
        lv_label_set_text_fmt(s_kcal, "%lu kcal", (unsigned long)a.kcal);
        if (a.cadence_spm > 1) {
            lv_label_set_text_fmt(s_active, "%u active min   %d spm", a.active_min, (int)a.cadence_spm);
        } else {
            lv_label_set_text_fmt(s_active, "%u active min", a.active_min);
        }
    } else {
        /* oldest on the left, today on the right */
        uint32_t maxv = a.goal;
        for (int i = 0; i < ACTIVITY_DAYS; i++) {
            if (a.history[i] > maxv) maxv = a.history[i];
        }
        if (a.steps_today > maxv) maxv = a.steps_today;
        lv_chart_set_axis_range(s_chart, LV_CHART_AXIS_PRIMARY_Y, 0, (int32_t)maxv);
        for (int i = 0; i < 6; i++) {
            lv_chart_set_series_value_by_id(s_chart, s_ser, (uint32_t)i, (int32_t)a.history[5 - i]);
        }
        lv_chart_set_series_value_by_id(s_chart, s_ser, 6, (int32_t)a.steps_today);
        lv_chart_refresh(s_chart);
        uint32_t sum = a.steps_today;
        for (int i = 0; i < 6; i++) sum += a.history[i];
        lv_label_set_text_fmt(s_week_info, "avg %lu / day", (unsigned long)(sum / 7));
    }
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (b == BTN_2 && t == BTN_EVT_SHORT) {
        s_view ^= 1;
        lv_obj_set_hidden(s_today, s_view != 0);
        lv_obj_set_hidden(s_week, s_view != 1);
        update();
        return true;
    }
    return false;
}

const ui_page_t page_activity = {
    .title = "Activity", .icon = LV_SYMBOL_SHUFFLE,
    .build = build, .update = update, .button = button,
};
