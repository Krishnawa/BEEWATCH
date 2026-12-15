/*
 * =============================================================================
 *  display.h  -  what the rest of the firmware is allowed to ask the display
 * =============================================================================
 *
 *  A header file is like a menu: it lists the functions another file may call,
 *  without showing how they are cooked. The "how" is in display.c.
 *
 *  The display component does three jobs:
 *    1. Talks to the GC9A01 round screen over SPI.
 *    2. Controls the backlight brightness with PWM (fast on/off switching).
 *    3. Starts LVGL, the graphics library that draws text, circles, etc.
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"   /* esp_err_t: ESP-IDF's "did it work?" return type   */
#include "lvgl.h"      /* lv_display_t: LVGL's handle for a screen          */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Switch on SPI, reset the display, start LVGL and connect the two.
 * The backlight stays OFF (0 %) so you never see the random pixels the
 * screen holds at power-up; call display_set_brightness() afterwards.
 *
 * @return ESP_OK if everything worked, an error code otherwise.
 */
esp_err_t display_init(bool turbo);   /* turbo: SPI at 80 MHz instead of 40 */

/**
 * Set backlight brightness.
 * @param percent 0 = off ... 100 = full brightness.
 */
void display_set_brightness(uint8_t percent);

/** Current backlight brightness in percent (what was last set). */
uint8_t display_get_brightness(void);

/**
 * Turn the whole screen on or off.
 * "Off" switches the backlight off AND tells the GC9A01 to stop showing
 * pixels, which saves power. The picture memory is kept, so turning it
 * back on is instant.
 */
void display_power(bool on);

/** Brightness the screen returns to when display_power(true) is called. */
void display_set_wake_brightness(uint8_t percent);

/**
 * Rotate the picture: 0 = normal, 1 = 90 deg, 2 = 180 deg (other wrist),
 * 3 = 270 deg. Call with the LVGL lock held (from UI code it already is).
 */
void display_set_rotation(uint8_t quarter_turns);

/** The FPS / CPU overlay at the bottom of the screen (Settings > FPS
 *  counter). It counts frames LVGL actually redraws: a still screen shows a
 *  low number, a moving one shows the real frame rate. LVGL lock held. */
void display_show_fps(bool on);

/** true if the screen is currently on. */
bool display_is_on(void);

/** Smooth mode: hold the CPU at 240 MHz while the screen is on, so
 *  animations run at full frame rate. Off = "eco": the CPU may slow down. */
void display_set_smooth(bool smooth);

#ifdef __cplusplus
}
#endif
