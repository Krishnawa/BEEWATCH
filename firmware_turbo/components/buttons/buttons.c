/*
 * =============================================================================
 *  buttons.c  -  debounce SW1/SW2 and detect short / long / hold presses
 * =============================================================================
 *
 *  How it works, in plain words:
 *
 *  An "esp_timer" calls poll_buttons() every 10 ms. For each button we keep a
 *  tiny record (struct btn_state) of what we believe the button is doing.
 *
 *     raw pin reading ---> has it been the same for 30 ms? ---> "stable" state
 *                                                                  |
 *        pressed  -> start a stopwatch (held_ms)                   |
 *        held 600 ms -> send LONG (once)                           |
 *        held 2 s    -> send HOLD (once)                           |
 *        released    -> if neither LONG nor HOLD was sent, send SHORT
 *
 *  Why poll instead of using an interrupt?
 *  Polling every 10 ms is the simplest code that is still 100 % reliable, so
 *  it is the right choice for bring-up. In milestone M1 (deep sleep) the plan
 *  switches to a GPIO interrupt that wakes the timer only while a button is
 *  down, so the CPU can sleep the rest of the time.
 * =============================================================================
 */
#include "buttons.h"
#include "board_pins.h"

#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "driver/gpio.h"

static const char *TAG = "buttons";

/* ---- Timing (milliseconds) ------------------------------------------------ */
#define POLL_MS        10      /* how often we look at the pins             */
#define DEBOUNCE_MS    30      /* a change must last this long to count     */
#define LONG_MS        600     /* "long press" threshold                     */
#define HOLD_MS        2000    /* "hold" threshold                           */
#define BOTH_MS        3000    /* both buttons -> "turn the watch off" (1.4) */
#define QUEUE_LEN      16      /* how many events can wait in the letterbox */

/* ---- What we remember about each button ---------------------------------- */
typedef struct {
    int      gpio;          /* which pin                                    */
    bool     raw;           /* last raw reading (true = pressed)            */
    uint32_t raw_ms;        /* how long the raw reading has been unchanged  */
    bool     down;          /* debounced state: true = pressed              */
    uint32_t held_ms;       /* how long it has been held down               */
    bool     long_sent;     /* did we already send LONG for this press?     */
    bool     hold_sent;     /* did we already send HOLD for this press?     */
} btn_state_t;

static btn_state_t s_btn[BTN_COUNT] = {
    [BTN_1] = { .gpio = BOARD_BTN1 },
    [BTN_2] = { .gpio = BOARD_BTN2 },
};

static QueueHandle_t s_queue;          /* the letterbox                     */
static uint32_t      s_both_ms;        /* how long both have been held      */
static bool          s_both_sent;

/* Put one event in the queue. If the app is very slow and the queue is
 * full, the event is dropped (and we say so in the log) instead of blocking
 * the timer. */
static void post(button_id_t b, button_event_type_t t)
{
    button_event_t ev = { .button = b, .type = t };
    if (xQueueSend(s_queue, &ev, 0) != pdTRUE) {
        ESP_LOGW(TAG, "event queue full, dropped %s %s",
                 buttons_name(b), buttons_event_name(t));
    }
}

/* Called by esp_timer every POLL_MS. Keep it short: it runs in the shared
 * esp_timer task, and other timers wait while we work. */
static void poll_buttons(void *arg)
{
    (void)arg;   /* unused */

    for (int i = 0; i < BTN_COUNT; i++) {
        btn_state_t *b = &s_btn[i];

        /* Active low: the pin reads 0 when the button is pressed. */
        bool raw = (gpio_get_level(b->gpio) == 0);

        /* --- Debounce --- */
        if (raw != b->raw) {
            b->raw    = raw;   /* the reading changed: restart the 30 ms wait */
            b->raw_ms = 0;
        } else if (b->raw_ms < DEBOUNCE_MS) {
            b->raw_ms += POLL_MS;
        }

        bool stable = (b->raw_ms >= DEBOUNCE_MS);

        /* --- Did the debounced state change? --- */
        if (stable && raw != b->down) {
            b->down = raw;
            if (b->down) {                 /* just pressed */
                b->held_ms   = 0;
                b->long_sent = false;
                b->hold_sent = false;
                post(i, BTN_EVT_DOWN);
            } else {                       /* just released */
                post(i, BTN_EVT_UP);
                if (!b->long_sent && !b->hold_sent) {
                    post(i, BTN_EVT_SHORT);
                }
            }
        }

        /* --- While held: count time, fire LONG and HOLD once each --- */
        /* 1.4: while BOTH buttons are down this is the "off" gesture, not a
         * long press of either one. Mark LONG/HOLD as already sent, so the
         * pages do not react and no SHORT comes on release. */
        if (s_btn[BTN_1].down && s_btn[BTN_2].down) {
            b->long_sent = true;
            b->hold_sent = true;
        }
        if (b->down) {
            b->held_ms += POLL_MS;
            if (!b->long_sent && b->held_ms >= LONG_MS) {
                b->long_sent = true;
                post(i, BTN_EVT_LONG);
            }
            if (!b->hold_sent && b->held_ms >= HOLD_MS) {
                b->hold_sent = true;
                post(i, BTN_EVT_HOLD);
            }
        }
    }

    /* --- Both buttons together for 3 s --- */
    if (s_btn[BTN_1].down && s_btn[BTN_2].down) {
        s_both_ms += POLL_MS;
        if (!s_both_sent && s_both_ms >= BOTH_MS) {
            s_both_sent = true;
            post(BTN_1, BTN_EVT_BOTH);
        }
    } else {
        s_both_ms   = 0;
        s_both_sent = false;
    }
}

esp_err_t buttons_init(QueueHandle_t *out_queue)
{
    /* 1. The letterbox. */
    s_queue = xQueueCreate(QUEUE_LEN, sizeof(button_event_t));
    ESP_RETURN_ON_FALSE(s_queue, ESP_ERR_NO_MEM, TAG, "no memory for queue");

    /* 2. Both pins as inputs. The board already has 10 k pull-up resistors;
     *    we switch on the chip's internal pull-ups too. It costs nothing
     *    and keeps the pins defined even if a resistor is missing. */
    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << BOARD_BTN1) | (1ULL << BOARD_BTN2),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio_config");

    /* 3. Start with the current pin state, so a button that is already held
     *    at boot does not fire a fake "press" event. */
    for (int i = 0; i < BTN_COUNT; i++) {
        bool raw = (gpio_get_level(s_btn[i].gpio) == 0);
        s_btn[i].raw    = raw;
        s_btn[i].down   = raw;
        s_btn[i].raw_ms = DEBOUNCE_MS;
        s_btn[i].long_sent = s_btn[i].hold_sent = raw;   /* ignore this press */
    }
    /* Both still held at start-up = the user just turned the watch ON with
     * them. Ignore that hold, or it would count on and turn the watch OFF
     * again. It re-arms as soon as a button is let go. */
    s_both_sent = s_btn[BTN_1].down && s_btn[BTN_2].down;

    /* 4. The 10 ms periodic timer. */
    const esp_timer_create_args_t targs = {
        .callback = poll_buttons,
        .name     = "buttons",
    };
    esp_timer_handle_t timer;
    ESP_RETURN_ON_ERROR(esp_timer_create(&targs, &timer), TAG, "timer create");
    ESP_RETURN_ON_ERROR(esp_timer_start_periodic(timer, POLL_MS * 1000), /* in us */
                        TAG, "timer start");

    ESP_LOGI(TAG, "buttons ready: BTN1=GPIO%d, BTN2=GPIO%d", BOARD_BTN1, BOARD_BTN2);
    *out_queue = s_queue;
    return ESP_OK;
}

bool buttons_is_down(button_id_t button)
{
    return (button < BTN_COUNT) ? s_btn[button].down : false;
}

const char *buttons_name(button_id_t button)
{
    return (button == BTN_1) ? "BTN1" : (button == BTN_2) ? "BTN2" : "?";
}

const char *buttons_event_name(button_event_type_t type)
{
    switch (type) {
    case BTN_EVT_DOWN:    return "DOWN";
    case BTN_EVT_UP:      return "UP";
    case BTN_EVT_SHORT:   return "SHORT";
    case BTN_EVT_LONG:    return "LONG";
    case BTN_EVT_HOLD:    return "HOLD";
    case BTN_EVT_BOTH:    return "BOTH 3s";
    }
    return "?";
}
