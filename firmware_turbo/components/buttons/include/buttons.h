/*
 * =============================================================================
 *  buttons.h  -  the two push buttons, turned into clean "events"
 * =============================================================================
 *
 *  A real button does not switch cleanly: for a few milliseconds the metal
 *  contacts bounce and the pin flickers between 0 and 1. If we counted every
 *  flicker, one press would look like five. So the buttons component:
 *
 *    1. checks both buttons every 10 ms,
 *    2. only believes a change after it has been stable for 30 ms ("debounce"),
 *    3. measures how long the button is held, and
 *    4. posts an EVENT such as "BTN2 short press" into a queue.
 *
 *  The app then takes events out of the queue one at a time, whenever it is
 *  ready. A queue is like a letterbox: the buttons drop letters in, the app
 *  reads them later, nothing gets lost.
 *
 *  Press types (times from the firmware plan):
 *    SHORT  - released before 600 ms           -> "next"
 *    LONG   - still held at 600 ms (sent once) -> "select"
 *    HOLD   - still held at 2 s   (sent once)  -> "back / home"
 *    BOTH   - both buttons held for 3 s        -> "turn the watch off"
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Which button. */
typedef enum {
    BTN_1 = 0,      /* SW1 on GPIO0  ("Mode")   */
    BTN_2 = 1,      /* SW2 on GPIO1  ("Action") */
    BTN_COUNT
} button_id_t;

/** What happened. */
typedef enum {
    BTN_EVT_DOWN,       /* just pressed (after debounce)                 */
    BTN_EVT_UP,         /* just released                                 */
    BTN_EVT_SHORT,      /* quick press-and-release                       */
    BTN_EVT_LONG,       /* held for 600 ms                               */
    BTN_EVT_HOLD,       /* held for 2 s                                  */
    BTN_EVT_BOTH,       /* both held for 3 s (button field = BTN_1)      */
} button_event_type_t;

/** One "letter" in the queue. */
typedef struct {
    button_id_t         button;
    button_event_type_t type;
} button_event_t;

/**
 * Set up GPIO0 and GPIO1 as inputs and start checking them every 10 ms.
 *
 * @param out_queue  Receives the queue that button events will be posted to.
 *                   Read it with xQueueReceive().
 */
esp_err_t buttons_init(QueueHandle_t *out_queue);

/** true while the button is (debounced) pressed. Handy for "pressed" lights. */
bool buttons_is_down(button_id_t button);

/** Human-readable names, e.g. for log messages: "BTN1", "SHORT". */
const char *buttons_name(button_id_t button);
const char *buttons_event_name(button_event_type_t type);

#ifdef __cplusplus
}
#endif
