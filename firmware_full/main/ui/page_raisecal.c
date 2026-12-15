/*
 * =============================================================================
 *  page_raisecal.c  -  teach the watch YOUR raise-to-look movement
 * =============================================================================
 *  Opened from Settings > "Calibrate raise" (hold BTN2) or from the phone app.
 *  Not in the BTN1 page rotation.
 *
 *   STEP 1  REST      arm where it usually rests          -> BTN2
 *   STEP 2  LOOK      wrist raised and turned to read it  -> BTN2
 *   STEP 3  PRACTICE  lower + raise to look, 3 times (each one beeps)
 *
 *  The ring shows how close the watch is to your "look" pose during step 3.
 *  Hold BTN1 to cancel at any time.
 * =============================================================================
 */
#include "ui_priv.h"
#include "motion.h"

static lv_obj_t *s_ring, *s_step, *s_text, *s_big, *s_hint;
static raise_cal_step_t s_shown = (raise_cal_step_t)-1;

static void build(lv_obj_t *scr)
{
    s_ring = ui_ring(scr, 232, 8, C_GREEN, 0x1C1F26, 100);
    ui_label(scr, F12, C_MUTED, 0, -92, "RAISE TO WAKE");
    s_step = ui_label(scr, F16, C_HONEY, 0, -66, "");
    s_text = ui_label(scr, F14, C_TEXT, 0, -8, "");
    lv_label_set_long_mode(s_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_text, 186);
    lv_obj_align(s_text, LV_ALIGN_CENTER, 0, -8);
    s_big = ui_label(scr, F36, C_GREEN, 0, 46, "");
    s_hint = ui_label(scr, F12, C_MUTED, 0, 88, "");
}

static void show_step(const raise_cal_status_t *cs)
{
    if (cs->step == s_shown) {
        return;
    }
    s_shown = cs->step;
    lv_obj_set_hidden(s_big, true);
    lv_arc_set_value(s_ring, 0);
    switch (cs->step) {
    case CAL_REST:
        lv_label_set_text(s_step, "1 of 3  -  REST");
        lv_label_set_text(s_text,
            "Watch on top of the wrist, screen up. Let your arm rest as it "
            "usually does (at your side or on the desk). Keep still.");
        lv_label_set_text(s_hint, "BTN2 = record    hold BTN1 = cancel");
        break;
    case CAL_LOOK:
        lv_label_set_text(s_step, "2 of 3  -  LOOK");
        lv_label_set_text(s_text,
            "Now raise your wrist and turn it to read the watch, exactly "
            "like you normally do. Hold it there.");
        lv_label_set_text(s_hint, "BTN2 = record    hold BTN1 = cancel");
        break;
    case CAL_PRACTICE:
        lv_label_set_text(s_step, "3 of 3  -  PRACTICE");
        lv_label_set_text(s_text, "Lower your arm, then raise it to look. 3 times. Each one beeps.");
        lv_obj_set_hidden(s_big, false);
        lv_label_set_text(s_hint, "hold BTN1 = cancel");
        break;
    case CAL_DONE:
        lv_label_set_text(s_step, LV_SYMBOL_OK "  CALIBRATED");
        lv_label_set_text(s_text, "Raise to wake now follows your own movement. Use the same gesture to wake the watch.");
        lv_label_set_text(s_hint, "BTN2 = finish");
        lv_arc_set_value(s_ring, 100);
        break;
    case CAL_FAILED:
        lv_label_set_text(s_step, "NOT DETECTED");
        lv_label_set_text(s_text, "The raises were not clear enough. Raise a bit further and hold for a moment.");
        lv_label_set_text(s_hint, "BTN2 = try again    hold BTN1 = quit");
        break;
    default:
        break;
    }
}

static void enter(void)
{
    ui_capture_buttons(true);
    s_shown = (raise_cal_step_t)-1;
    if (!motion_is_active()) {
        lv_label_set_text(s_step, "MOTION SENSOR OFF");
        lv_label_set_text(s_text, "Low power mode switches the motion sensor off. Choose Normal or Performance first.");
        lv_label_set_text(s_hint, "any button = back");
        lv_obj_set_hidden(s_big, true);
        return;
    }
    motion_cal_start();
}

static void leave(void)
{
    raise_cal_status_t cs;
    motion_cal_status(&cs);
    if (cs.step != CAL_DONE) {
        motion_cal_cancel();
    }
    ui_capture_buttons(false);
}

static void update(void)
{
    raise_cal_status_t cs;
    motion_cal_status(&cs);
    if (!motion_is_active() || cs.step == CAL_IDLE) {
        return;
    }
    show_step(&cs);
    if (cs.step == CAL_PRACTICE) {
        lv_arc_set_value(s_ring, (int)(cs.closeness * 100));
        lv_obj_set_style_arc_color(s_ring, HEX(cs.closeness > 0.9f ? C_GREEN : C_HONEY), LV_PART_INDICATOR);
        lv_label_set_text_fmt(s_big, "%u / %u", cs.practice_done, CAL_PRACTICE_COUNT);
    }
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (t == BTN_EVT_DOWN || t == BTN_EVT_UP) {
        return true;
    }
    raise_cal_status_t cs;
    motion_cal_status(&cs);
    if (!motion_is_active()) {
        ui_go_home();
        return true;
    }
    if (b == BTN_1 && (t == BTN_EVT_LONG || t == BTN_EVT_HOLD)) {
        motion_cal_cancel();
        ui_toast(LV_SYMBOL_CLOSE, "Calibration cancelled", C_MUTED);
        ui_go_home();
        return true;
    }
    if (b == BTN_2 && t == BTN_EVT_SHORT) {
        if (cs.step == CAL_REST || cs.step == CAL_LOOK) {
            raise_cal_step_t before = cs.step;
            motion_cal_capture();
            motion_cal_status(&cs);
            if (before == CAL_LOOK && cs.step == CAL_LOOK) {
                ui_toast(LV_SYMBOL_UP, "Raise and turn more", C_HONEY);
            }
        } else if (cs.step == CAL_DONE) {
            ui_go_home();
        } else if (cs.step == CAL_FAILED) {
            s_shown = (raise_cal_step_t)-1;
            motion_cal_start();
        }
        update();
    }
    return true;
}

static bool awake(void) { return true; }

const ui_page_t page_raisecal = {
    .title = "Raise calibration", .icon = LV_SYMBOL_REFRESH,
    .build = build, .enter = enter, .leave = leave, .update = update,
    .button = button, .awake = awake,
};
