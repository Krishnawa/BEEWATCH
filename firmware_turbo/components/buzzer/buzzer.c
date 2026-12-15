/*
 * =============================================================================
 *  buzzer.c  -  melody player
 * =============================================================================
 *
 *  How it works
 *  ------------
 *  - LEDC timer 1 / channel 1 makes a square wave on GPIO2. Changing the
 *    timer frequency changes the pitch; duty 50 % = loudest, 0 % = silent.
 *    (Timer 0 / channel 0 are used by the display backlight.)
 *  - A FreeRTOS task waits for a "play" request in a queue, then walks
 *    through the notes with vTaskDelay(). A new request interrupts the
 *    current tune immediately (xQueueReceive with the note length as the
 *    timeout does both "wait" and "listen for a new request").
 *  - While sound is playing we hold a power-management lock, because the
 *    PWM clock would stop if the chip took a nap (light sleep).
 * =============================================================================
 */
#include "buzzer.h"
#include "board_pins.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/ledc.h"
#include "esp_pm.h"
#include "esp_log.h"
#include "esp_check.h"

static const char *TAG = "buzzer";

#define BZ_TIMER    LEDC_TIMER_1
#define BZ_CHANNEL  LEDC_CHANNEL_1
#define BZ_MODE     LEDC_LOW_SPEED_MODE
#define BZ_RES      LEDC_TIMER_10_BIT
#define BZ_DUTY_ON  512                 /* 50 % of 1023 */

/* ---- Notes in the buzzer's loud range (about 1-3.2 kHz) ------------------- */
#define C6 1047
#define D6 1175
#define E6 1319
#define F6 1397
#define G6 1568
#define A6 1760
#define B6 1976
#define C7 2093
#define D7 2349
#define E7 2637
#define F7 2794
#define G7 3136

/* Every melody ends with {0, 0}. */
static const buzzer_note_t M_POWER_ON[] = {
    {C6, 110}, {E6, 110}, {G6, 110}, {C7, 180}, {0, 60},
    {G6, 90},  {C7, 90},  {E7, 260}, {0, 80},
    {D7, 40}, {E7, 40}, {D7, 40}, {E7, 40}, {D7, 40}, {E7, 40},   /* bzzz */
    {0, 60},  {G7, 350}, {0, 0}
};
static const buzzer_note_t M_CLICK[]   = { {E7, 18}, {0, 0} };
static const buzzer_note_t M_OK[]      = { {C7, 70}, {G7, 110}, {0, 0} };
static const buzzer_note_t M_ERROR[]   = { {C6, 120}, {0, 60}, {C6, 200}, {0, 0} };
static const buzzer_note_t M_FIX[]     = { {C7, 90}, {E7, 90}, {G7, 160}, {0, 0} };
static const buzzer_note_t M_GOAL[]    = { {E7, 120}, {G7, 120}, {E7, 120}, {G7, 300}, {0, 0} };
static const buzzer_note_t M_CHIME[]   = { {G7, 80}, {0, 80}, {E7, 160}, {0, 0} };
static const buzzer_note_t M_ALARM[]   = {
    {E7, 90}, {0, 50}, {E7, 90}, {0, 50}, {E7, 90}, {0, 50}, {E7, 90}, {0, 500}, {0, 0}
};
static const buzzer_note_t M_TIMER[]   = { {G7, 150}, {C7, 150}, {G7, 150}, {0, 600}, {0, 0} };
static const buzzer_note_t M_FIND[]    = {
    {C7, 60}, {E7, 60}, {G7, 60}, {C7, 60}, {E7, 60}, {G7, 60}, {0, 400}, {0, 0}
};
static const buzzer_note_t M_GAMEOVER[]= { {G6, 150}, {E6, 150}, {C6, 300}, {0, 0} };
static const buzzer_note_t M_SCORE[]   = { {A6, 30}, {E7, 40}, {0, 0} };
static const buzzer_note_t M_CONNECT[] = { {G6, 60}, {D7, 90}, {0, 0} };
static const buzzer_note_t M_DISCONN[] = { {D7, 60}, {G6, 90}, {0, 0} };

typedef struct {
    const buzzer_note_t *notes;
    bool repeat;
    bool important;          /* plays even when muted */
} tune_info_t;

static const tune_info_t TUNES[TUNE_COUNT] = {
    [TUNE_POWER_ON]   = { M_POWER_ON, false, true  },
    [TUNE_CLICK]      = { M_CLICK,    false, false },
    [TUNE_OK]         = { M_OK,       false, false },
    [TUNE_ERROR]      = { M_ERROR,    false, false },
    [TUNE_GPS_FIX]    = { M_FIX,      false, false },
    [TUNE_GOAL]       = { M_GOAL,     false, false },
    [TUNE_CHIME]      = { M_CHIME,    false, false },
    [TUNE_ALARM]      = { M_ALARM,    true,  true  },
    [TUNE_TIMER]      = { M_TIMER,    true,  true  },
    [TUNE_FIND]       = { M_FIND,     true,  true  },
    [TUNE_GAME_OVER]  = { M_GAMEOVER, false, false },
    [TUNE_SCORE]      = { M_SCORE,    false, false },
    [TUNE_CONNECT]    = { M_CONNECT,  false, false },
    [TUNE_DISCONNECT] = { M_DISCONN,  false, false },
};

/* A request in the queue: a tune, a single beep, or "stop". */
typedef struct {
    enum { REQ_TUNE, REQ_BEEP, REQ_STOP } kind;
    buzzer_tune_t tune;
    buzzer_note_t beep[2];
} request_t;

static QueueHandle_t      s_queue;
static esp_pm_lock_handle_t s_pm_lock;
static volatile bool      s_playing;
static volatile bool      s_muted;
static volatile uint32_t  s_duty = BZ_DUTY_ON;

static void tone_on(uint16_t hz)
{
    if (hz == 0) {
        ledc_set_duty(BZ_MODE, BZ_CHANNEL, 0);
        ledc_update_duty(BZ_MODE, BZ_CHANNEL);
        return;
    }
    ledc_set_freq(BZ_MODE, BZ_TIMER, hz);
    ledc_set_duty(BZ_MODE, BZ_CHANNEL, s_duty);
    ledc_update_duty(BZ_MODE, BZ_CHANNEL);
}

/* Play notes until the end marker. Returns false if a new request arrived
 * (it is left in *next), true if the melody finished normally. */
static bool play_notes(const buzzer_note_t *n, request_t *next)
{
    for (; n->ms != 0; n++) {
        tone_on(n->hz);
        if (xQueueReceive(s_queue, next, pdMS_TO_TICKS(n->ms)) == pdTRUE) {
            tone_on(0);
            return false;
        }
    }
    tone_on(0);
    return true;
}

static void buzzer_task(void *arg)
{
    (void)arg;
    request_t req;
    bool have = false;

    while (true) {
        if (!have && xQueueReceive(s_queue, &req, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        have = false;
        if (req.kind == REQ_STOP) {
            continue;
        }

        const buzzer_note_t *notes;
        bool repeat = false;
        if (req.kind == REQ_BEEP) {
            notes = req.beep;
        } else {
            const tune_info_t *t = &TUNES[req.tune];
            if (s_muted && !t->important) {
                continue;
            }
            notes = t->notes;
            repeat = t->repeat;
        }

        esp_pm_lock_acquire(s_pm_lock);
        s_playing = true;
        request_t next;
        int rounds = 0;
        do {
            if (!play_notes(notes, &next)) {
                req = next;          /* interrupted: handle the new request */
                have = true;
                break;
            }
            /* Repeating tunes give up after ~2 minutes so a forgotten alarm
             * does not drain the battery. */
        } while (repeat && ++rounds < 120);
        s_playing = false;
        esp_pm_lock_release(s_pm_lock);
    }
}

esp_err_t buzzer_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode      = BZ_MODE,
        .duty_resolution = BZ_RES,
        .timer_num       = BZ_TIMER,
        .freq_hz         = 2700,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "timer");
    const ledc_channel_config_t ch = {
        .gpio_num   = BOARD_BUZZER,
        .speed_mode = BZ_MODE,
        .channel    = BZ_CHANNEL,
        .timer_sel  = BZ_TIMER,
        .duty       = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ch), TAG, "channel");
    ESP_RETURN_ON_ERROR(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "buzzer", &s_pm_lock),
                        TAG, "pm lock");

    s_queue = xQueueCreate(4, sizeof(request_t));
    ESP_RETURN_ON_FALSE(s_queue, ESP_ERR_NO_MEM, TAG, "queue");
    BaseType_t ok = xTaskCreate(buzzer_task, "buzzer", 3072, NULL, 5, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ESP_LOGI(TAG, "buzzer ready on GPIO%d", BOARD_BUZZER);
    return ESP_OK;
}

static void send(const request_t *r)
{
    if (s_queue) {
        /* If the queue is full, drop the oldest request: newest sound wins. */
        if (xQueueSend(s_queue, r, 0) != pdTRUE) {
            request_t junk;
            xQueueReceive(s_queue, &junk, 0);
            xQueueSend(s_queue, r, 0);
        }
    }
}

void buzzer_play(buzzer_tune_t tune)
{
    if (tune >= TUNE_COUNT) {
        return;
    }
    request_t r = { .kind = REQ_TUNE, .tune = tune };
    send(&r);
}

void buzzer_beep(uint16_t hz, uint16_t ms)
{
    if (s_muted) {
        return;
    }
    request_t r = { .kind = REQ_BEEP, .beep = { { hz, ms }, { 0, 0 } } };
    send(&r);
}

void buzzer_stop(void)
{
    request_t r = { .kind = REQ_STOP };
    send(&r);
}

bool buzzer_is_playing(void) { return s_playing; }
void buzzer_set_muted(bool muted) { s_muted = muted; }

void buzzer_set_volume(uint8_t percent)
{
    if (percent < 10) percent = 10;
    if (percent > 100) percent = 100;
    /* Loudness grows roughly with the square of the duty below 50 %, so a
     * square curve makes the steps feel even. Minimum ~1 % duty. */
    uint32_t d = (uint32_t)BZ_DUTY_ON * percent * percent / 10000u;
    s_duty = d < 8 ? 8 : d;
}
