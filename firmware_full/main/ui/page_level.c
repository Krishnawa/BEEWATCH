/*
 * =============================================================================
 *  page_level.c  -  spirit level (bubble) + tilt angles + sensor temperature
 * =============================================================================
 *  Lay the watch on a surface: the bubble goes to the high side. It turns
 *  green when the surface is level within 1 degree.
 *  BTN2 short : set "zero" (calibrate on a known-flat surface)
 *  BTN2 long  : clear the calibration
 * =============================================================================
 */
#include "ui_priv.h"
#include "motion.h"
#include "buzzer.h"

#include <math.h>

static lv_obj_t *s_bubble, *s_angles, *s_temp, *s_cross_h, *s_cross_v;
static float s_zero_p, s_zero_r;
static bool  s_was_level;

static void build(lv_obj_t *scr)
{
    ui_label(scr, F14, C_MUTED, 0, -98, "LEVEL");
    int sizes[] = { 200, 120, 40 };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *c = ui_box(scr, sizes[i], sizes[i], C_BG, LV_RADIUS_CIRCLE);
        lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(c, 1, 0);
        lv_obj_set_style_border_color(c, HEX(i == 2 ? C_GREEN : 0x374151), 0);
        lv_obj_center(c);
    }
    s_cross_h = ui_box(scr, 200, 1, 0x374151, 0);
    lv_obj_center(s_cross_h);
    s_cross_v = ui_box(scr, 1, 200, 0x374151, 0);
    lv_obj_center(s_cross_v);
    s_bubble = ui_dot(scr, 30, C_HONEY, 0, 0);
    lv_obj_set_style_bg_opa(s_bubble, LV_OPA_80, 0);
    s_angles = ui_label(scr, F14, C_TEXT, 0, 72, "");
    s_temp = ui_label(scr, F12, C_MUTED, 0, 92, "");
}

static void update(void)
{
    motion_sample_t m;
    motion_get(&m);
    if (!m.ok) {
        lv_label_set_text(s_angles, "motion sensor not found");
        return;
    }
    float p = m.pitch - s_zero_p, r = m.roll - s_zero_r;
    /* 1 degree = 3 px, clamp to the outer ring */
    float x = -p * 3.0f, y = r * 3.0f;
    float d = sqrtf(x * x + y * y);
    if (d > 85) { x *= 85 / d; y *= 85 / d; }
    lv_obj_align(s_bubble, LV_ALIGN_CENTER, (int)x, (int)y);
    bool level = fabsf(p) < 1.0f && fabsf(r) < 1.0f;
    lv_obj_set_style_bg_color(s_bubble, HEX(level ? C_GREEN : C_HONEY), 0);
    if (level && !s_was_level) {
        /* a short click when it becomes level */
        buzzer_beep(3136, 30);
    }
    s_was_level = level;
    lv_label_set_text_fmt(s_angles, "X %+.1f\xC2\xB0   Y %+.1f\xC2\xB0", (double)p, (double)r);
    lv_label_set_text_fmt(s_temp, "sensor %.1f\xC2\xB0" "C", (double)m.temp_c);
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (b != BTN_2) return false;
    motion_sample_t m;
    motion_get(&m);
    if (t == BTN_EVT_SHORT) {
        s_zero_p = m.pitch;
        s_zero_r = m.roll;
        ui_toast(LV_SYMBOL_OK, "Zero set", C_GREEN);
        return true;
    }
    if (t == BTN_EVT_LONG) {
        s_zero_p = s_zero_r = 0;
        ui_toast(LV_SYMBOL_REFRESH, "Zero cleared", C_MUTED);
        return true;
    }
    return false;
}

const ui_page_t page_level = {
    .title = "Level", .icon = LV_SYMBOL_EYE_OPEN,
    .build = build, .update = update, .button = button,
};
