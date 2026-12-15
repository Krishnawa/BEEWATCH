/*
 * =============================================================================
 *  ui.h  -  the watch's screens (LVGL)
 * =============================================================================
 *  RULE (same as in firmware/): LVGL is not thread safe. Every function here
 *  must be called with the LVGL lock held:
 *        if (lvgl_port_lock(0)) { ui_go_home(); lvgl_port_unlock(); }
 *  main.c does this with its UI(...) macro.
 *
 *  Controls (also in README.md):
 *    BTN1 short  next page          BTN2 short  page action
 *    BTN1 long   previous page      BTN2 long   second page action
 *    BTN1 hold   watch face         both 5 s    restart
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "buttons.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Build the UI. splash = show the BEEWATCH splash first. */
void ui_init(bool splash);

/** Show the watch face. */
void ui_go_home(void);

/** The screen is about to light up / just went dark. */
void ui_screen_on(void);
void ui_screen_off(void);

/** A button event for the current page. */
void ui_handle_button(button_id_t b, button_event_type_t t);

/** A short message sliding in at the bottom for 2 s. color = 0xRRGGBB. */
void ui_toast(const char *icon, const char *text, uint32_t color);

/** Full-screen covers. Close with ui_overlay_close(). */
void ui_overlay_alarm(int index);
void ui_overlay_timer_done(void);
void ui_overlay_find(void);
void ui_overlay_message(const char *text);
void ui_overlay_close(void);

/** Open the raise-to-wake calibration (from Settings or the phone app). */
void ui_open_raise_calibration(void);

/** Settings changed (face, theme, rotation...): redraw what depends on them. */
void ui_refresh_settings(void);

/** true while the current page needs the screen on (game, flashlight). */
bool ui_wants_awake(void);

#ifdef __cplusplus
}
#endif
