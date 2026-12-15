/*
 * =============================================================================
 *  main.c  -  BEEWATCH MK-2 firmware, milestone 1: display + backlight + buttons
 * =============================================================================
 *
 *  This is where the program starts. ESP-IDF boots the chip, starts FreeRTOS
 *  (a tiny operating system that lets several "tasks" run side by side) and
 *  then calls app_main() below.
 *
 *  What this bring-up app does:
 *    1. Starts the display (backlight off, so you never see garbage pixels).
 *    2. Shows a splash screen and fades the backlight in.
 *    3. Starts the two buttons.
 *    4. Waits for button events forever and reacts to them:
 *
 *         BTN1 short  -> next test page
 *         BTN1 long   -> previous test page
 *         BTN1 hold   -> back to the STATUS page ("home")
 *         BTN2 short  -> change brightness 10 -> 40 -> 70 -> 100 %
 *         BTN2 long   -> screen off (any button turns it back on)
 *         both 5 s    -> reboot
 *
 *  Every event is also printed on the USB serial port, so you can follow
 *  along with:   idf.py -p /dev/ttyACM0 monitor
 * =============================================================================
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"         /* esp_restart()                         */
#include "esp_lvgl_port.h"      /* lvgl_port_lock() / lvgl_port_unlock() */

#include "display.h"
#include "buttons.h"
#include "ui.h"

static const char *TAG = "main";

/* The brightness steps BTN2 cycles through, in percent. */
static const uint8_t BRIGHTNESS_STEPS[] = { 10, 40, 70, 100 };
static int s_bright_idx = 2;    /* start at 70 % */

/* ---------------------------------------------------------------------------
 *  Fade the backlight from its current value to `target` over `ms`
 *  milliseconds, so it glows on instead of snapping on.
 * ------------------------------------------------------------------------- */
static void fade_backlight(uint8_t target, int ms)
{
    const int steps = 25;
    int start = display_get_brightness();
    for (int i = 1; i <= steps; i++) {
        display_set_brightness(start + (target - start) * i / steps);
        vTaskDelay(pdMS_TO_TICKS(ms / steps));   /* pause; lets other tasks run */
    }
}

/* ---------------------------------------------------------------------------
 *  React to one button event. Called from the loop in app_main.
 *  Everything that touches LVGL happens between lvgl_port_lock() and
 *  lvgl_port_unlock() (see the rule in ui.h).
 * ------------------------------------------------------------------------- */
static void handle_button(const button_event_t *ev)
{
    ESP_LOGI(TAG, "%s %s", buttons_name(ev->button), buttons_event_name(ev->type));

    /* If the screen is off, the first real press only wakes it up. */
    if (!display_is_on()) {
        if (ev->type == BTN_EVT_SHORT || ev->type == BTN_EVT_LONG) {
            display_power(true);
        }
        return;
    }

    if (!lvgl_port_lock(0)) {        /* 0 = wait until LVGL is free */
        return;
    }

    switch (ev->type) {
    case BTN_EVT_DOWN:
    case BTN_EVT_UP:
        /* Light the on-screen circle while the button is held. */
        ui_set_button_down(ev->button, ev->type == BTN_EVT_DOWN);
        break;

    case BTN_EVT_SHORT:
        if (ev->button == BTN_1) {
            ui_next_page();
        } else {
            s_bright_idx = (s_bright_idx + 1) % (int)sizeof(BRIGHTNESS_STEPS);
            display_set_brightness(BRIGHTNESS_STEPS[s_bright_idx]);
            ui_set_brightness(BRIGHTNESS_STEPS[s_bright_idx]);
        }
        break;

    case BTN_EVT_LONG:
        if (ev->button == BTN_1) {
            ui_prev_page();
        } else {
            lvgl_port_unlock();
            display_power(false);    /* not an LVGL call, so outside the lock */
            return;
        }
        break;

    case BTN_EVT_HOLD:
        if (ev->button == BTN_1) {
            ui_show_status_page();   /* "home" */
        }
        break;

    case BTN_EVT_BOTH_5S:
        ui_show_message("Rebooting...");
        lvgl_port_unlock();
        vTaskDelay(pdMS_TO_TICKS(800));      /* let the message appear */
        esp_restart();                       /* never returns */
        return;
    }

    /* Show what happened on the STATUS page (skip the noisy DOWN/UP). */
    if (ev->type != BTN_EVT_DOWN && ev->type != BTN_EVT_UP) {
        char text[24];
        snprintf(text, sizeof(text), "%s  %s",
                 buttons_name(ev->button), buttons_event_name(ev->type));
        ui_set_last_event(text);
    }
    lvgl_port_unlock();
}

/* ---------------------------------------------------------------------------
 *  app_main: the program starts here
 * ------------------------------------------------------------------------- */
void app_main(void)
{
    ESP_LOGI(TAG, "BEEWATCH MK-2 bring-up firmware starting");

    /* 1. Display. ESP_ERROR_CHECK stops and prints the reason if it fails,
     *    which is what we want during bring-up: fail loudly. */
    ESP_ERROR_CHECK(display_init());

    /* 2. Build all screens (splash first) while the backlight is still off. */
    if (lvgl_port_lock(0)) {
        ui_init();
        ui_set_brightness(BRIGHTNESS_STEPS[s_bright_idx]);
        lvgl_port_unlock();
    }
    vTaskDelay(pdMS_TO_TICKS(100));          /* give LVGL time to draw it */
    fade_backlight(BRIGHTNESS_STEPS[s_bright_idx], 600);

    /* 3. Buttons. */
    QueueHandle_t button_queue;
    ESP_ERROR_CHECK(buttons_init(&button_queue));

    /* 4. Keep the splash up for a moment, then show the STATUS page. */
    vTaskDelay(pdMS_TO_TICKS(1500));
    if (lvgl_port_lock(0)) {
        ui_show_status_page();
        lvgl_port_unlock();
    }
    ESP_LOGI(TAG, "ready - press the buttons!");

    /* 5. Forever: wait for a button event, then handle it.
     *    xQueueReceive with portMAX_DELAY sleeps until a letter arrives,
     *    so this loop uses no CPU while nobody touches the watch. */
    button_event_t ev;
    while (true) {
        if (xQueueReceive(button_queue, &ev, portMAX_DELAY) == pdTRUE) {
            handle_button(&ev);
        }
    }
}
