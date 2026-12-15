/*
 * =============================================================================
 *  page_alarms.c  -  four alarms, editable with the two buttons
 * =============================================================================
 *  List mode:  BTN2 short = select the next alarm
 *              BTN2 long  = edit the selected alarm
 *  Edit mode:  BTN1 short = next field (hour -> minute -> days -> on/off)
 *              BTN2 short = +1           BTN2 long = +10 min / +6 h
 *              BTN1 long  = save and go back
 * =============================================================================
 */
#include "ui_priv.h"
#include "settings.h"
#include "clockapps.h"

static const struct { uint8_t mask; const char *name; } DAY_PRESETS[] = {
    { 0x00, "Once" }, { 0x7F, "Every day" }, { 0x1F, "Mon - Fri" }, { 0x60, "Sat - Sun" },
    { 0x15, "Mon Wed Fri" }, { 0x0A, "Tue Thu" },
};
#define NPRESETS (int)(sizeof(DAY_PRESETS) / sizeof(DAY_PRESETS[0]))

static lv_obj_t *s_rows[ALARM_COUNT], *s_row_time[ALARM_COUNT], *s_row_days[ALARM_COUNT], *s_row_sw[ALARM_COUNT];
static lv_obj_t *s_next, *s_edit, *s_e_time, *s_e_days, *s_e_on, *s_e_hint;
static int  s_sel;
static bool s_editing;
static int  s_field;
static alarm_t s_work;

static const char *days_name(uint8_t mask)
{
    for (int i = 0; i < NPRESETS; i++) {
        if (DAY_PRESETS[i].mask == mask) return DAY_PRESETS[i].name;
    }
    return "Custom";
}

static void build(lv_obj_t *scr)
{
    ui_label(scr, F14, C_MUTED, 0, -96, LV_SYMBOL_BELL "  ALARMS");
    for (int i = 0; i < ALARM_COUNT; i++) {
        s_rows[i] = ui_box(scr, 186, 36, C_CARD, 12);
        lv_obj_align(s_rows[i], LV_ALIGN_CENTER, 0, -58 + i * 40);
        s_row_time[i] = ui_label(s_rows[i], F20, C_TEXT, -52, 0, "--:--");
        s_row_days[i] = ui_label(s_rows[i], F12, C_MUTED, 18, 0, "");
        s_row_sw[i]   = ui_dot(s_rows[i], 12, C_DIM, 74, 0);
    }
    s_next = ui_label(scr, F12, C_MUTED, 0, 98, "");

    s_edit = ui_box(scr, 240, 240, 0x08090C, 120);
    lv_obj_center(s_edit);
    ui_label(s_edit, F14, C_HONEY, 0, -80, "EDIT ALARM");
    s_e_time = ui_label(s_edit, F48, C_TEXT, 0, -28, "06:30");
    lv_label_set_recolor(s_e_time, true);
    s_e_days = ui_label(s_edit, F20, C_TEXT, 0, 18, "");
    s_e_on   = ui_label(s_edit, F20, C_TEXT, 0, 46, "");
    s_e_hint = ui_label(s_edit, F12, C_MUTED, 0, 78, "BTN1 next field  BTN2 +1\nhold BTN1 = save");
    lv_obj_set_hidden(s_edit, true);
}

static void update(void)
{
    alarm_t *al = alarms_get();
    for (int i = 0; i < ALARM_COUNT; i++) {
        lv_label_set_text_fmt(s_row_time[i], "%02u:%02u", al[i].hour, al[i].minute);
        lv_label_set_text(s_row_days[i], days_name(al[i].days));
        lv_obj_set_style_bg_color(s_row_sw[i], HEX(al[i].enabled ? C_GREEN : C_DIM), 0);
        lv_obj_set_style_text_color(s_row_time[i], HEX(al[i].enabled ? C_TEXT : C_MUTED), 0);
        lv_obj_set_style_border_width(s_rows[i], i == s_sel ? 2 : 0, 0);
        lv_obj_set_style_border_color(s_rows[i], HEX(ui_accent()), 0);
    }
    int m = alarm_minutes_to_next();
    if (m >= 0) lv_label_set_text_fmt(s_next, "next in %dh %02dm", m / 60, m % 60);
    else        lv_label_set_text(s_next, "no alarm set");

    if (s_editing) {
        const char *hl = "#FFB300 ";
        char t[64];
        snprintf(t, sizeof(t), "%s%02u%s:%s%02u%s",
                 s_field == 0 ? hl : "", s_work.hour, s_field == 0 ? "#" : "",
                 s_field == 1 ? hl : "", s_work.minute, s_field == 1 ? "#" : "");
        lv_label_set_text(s_e_time, t);
        lv_label_set_text(s_e_days, days_name(s_work.days));
        lv_obj_set_style_text_color(s_e_days, HEX(s_field == 2 ? C_HONEY : C_TEXT), 0);
        lv_label_set_text(s_e_on, s_work.enabled ? "ON" : "OFF");
        lv_obj_set_style_text_color(s_e_on, HEX(s_field == 3 ? C_HONEY : s_work.enabled ? C_GREEN : C_MUTED), 0);
    }
}

static void bump(int big)
{
    switch (s_field) {
    case 0: s_work.hour = (uint8_t)((s_work.hour + (big ? 6 : 1)) % 24); break;
    case 1: s_work.minute = (uint8_t)((s_work.minute + (big ? 10 : 1)) % 60); break;
    case 2: {
        int i = 0;
        while (i < NPRESETS && DAY_PRESETS[i].mask != s_work.days) i++;
        s_work.days = DAY_PRESETS[(i + 1) % NPRESETS].mask;
        break;
    }
    case 3: s_work.enabled = !s_work.enabled; break;
    }
}

static bool button(button_id_t b, button_event_type_t t)
{
    if (!s_editing) {
        if (b != BTN_2) return false;
        if (t == BTN_EVT_SHORT) {
            s_sel = (s_sel + 1) % ALARM_COUNT;
        } else if (t == BTN_EVT_LONG) {
            s_editing = true;
            s_field = 0;
            s_work = alarms_get()[s_sel];
            s_work.enabled = true;               /* editing usually means "set it" */
            lv_obj_set_hidden(s_edit, false);
            ui_capture_buttons(true);
        } else {
            return false;
        }
        update();
        return true;
    }

    /* edit mode: we own both buttons */
    if (b == BTN_1 && t == BTN_EVT_SHORT) {
        s_field = (s_field + 1) % 4;
    } else if (b == BTN_1 && t == BTN_EVT_LONG) {
        alarms_get()[s_sel] = s_work;
        alarms_save();
        s_editing = false;
        lv_obj_set_hidden(s_edit, true);
        ui_capture_buttons(false);
        ui_toast(LV_SYMBOL_OK, "Alarm saved", C_GREEN);
    } else if (b == BTN_2 && (t == BTN_EVT_SHORT || t == BTN_EVT_LONG)) {
        bump(t == BTN_EVT_LONG);
    }
    update();
    return true;
}

static void leave(void)
{
    if (s_editing) {                    /* screen went off: discard edits */
        s_editing = false;
        lv_obj_set_hidden(s_edit, true);
        ui_capture_buttons(false);
    }
}

const ui_page_t page_alarms = {
    .title = "Alarms", .icon = LV_SYMBOL_BELL,
    .build = build, .leave = leave, .update = update, .button = button,
};
