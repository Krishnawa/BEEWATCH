/*
 * =============================================================================
 *  ui.h  -  the screens of the bring-up app (drawn with LVGL)
 * =============================================================================
 *
 *  IMPORTANT RULE: LVGL is not "thread safe". Only one piece of code may touch
 *  LVGL objects at a time. LVGL's own task runs all the time in the
 *  background, so before calling ANY function below from app_main you must
 *  take the LVGL lock:
 *
 *        if (lvgl_port_lock(0)) {       // 0 = wait as long as needed
 *            ui_next_page();
 *            lvgl_port_unlock();
 *        }
 *
 *  Pages, in order:
 *    0 STATUS    - logo, two button lights, last event, uptime, brightness ring
 *    1..5 COLOUR - full-screen red, green, blue, white, black (pixel test)
 *    6 GEOMETRY  - circles + cross + "TOP" (centering / rotation / mirror test)
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Build every page and show the splash screen. */
void ui_init(void);

/** Switch from the splash screen to the STATUS page. */
void ui_show_status_page(void);

/** Go to the next / previous page (wraps around). */
void ui_next_page(void);
void ui_prev_page(void);

/** Light up (or dim) the on-screen circle for button 0 or 1. */
void ui_set_button_down(int button, bool down);

/** Show a short text such as "BTN2  LONG" as the last event. */
void ui_set_last_event(const char *text);

/** Move the brightness ring and its label to this percentage. */
void ui_set_brightness(uint8_t percent);

/** Full-screen message, e.g. "Rebooting...". */
void ui_show_message(const char *text);

#ifdef __cplusplus
}
#endif
