/*
 * =============================================================================
 *  buzzer.h  -  tunes and beeps on the magnetic buzzer
 * =============================================================================
 *
 *  The buzzer is driven by a PWM signal (a square wave) from the LEDC
 *  peripheral. The frequency of the square wave is the pitch you hear.
 *  A "melody" is a list of notes; each note is a frequency and a length.
 *
 *  buzzer_play() returns at once: a background task plays the notes.
 *  A melody marked "repeat" (alarms, find-my-watch) plays until
 *  buzzer_stop() is called.
 *
 *  Safe to call from any task.
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** One note: frequency in Hz (0 = silence) and length in ms (0 = end). */
typedef struct {
    uint16_t hz;
    uint16_t ms;
} buzzer_note_t;

/** The built-in tunes. */
typedef enum {
    TUNE_POWER_ON,      /* first power-on melody                     */
    TUNE_CLICK,         /* tiny tick for a button press              */
    TUNE_OK,            /* "done" / confirm                          */
    TUNE_ERROR,         /* low double buzz                           */
    TUNE_GPS_FIX,       /* rising triad: satellites found            */
    TUNE_GOAL,          /* step goal reached                         */
    TUNE_CHIME,         /* hourly chime                              */
    TUNE_ALARM,         /* alarm clock (repeats)                     */
    TUNE_TIMER,         /* countdown finished (repeats)              */
    TUNE_FIND,          /* find-my-watch, loud chirps (repeats)      */
    TUNE_GAME_OVER,     /* falling notes                             */
    TUNE_SCORE,         /* short blip when a game scores             */
    TUNE_CONNECT,       /* phone connected                           */
    TUNE_DISCONNECT,    /* phone disconnected                        */
    TUNE_COUNT
} buzzer_tune_t;

/** Start the buzzer task. Call once at boot. */
esp_err_t buzzer_init(void);

/** Play a tune (replaces whatever is playing). */
void buzzer_play(buzzer_tune_t tune);

/** Play a single tone now, e.g. for game sound effects. */
void buzzer_beep(uint16_t hz, uint16_t ms);

/** Stop playing (also stops repeating tunes). */
void buzzer_stop(void);

/** true while a tune is playing. */
bool buzzer_is_playing(void);

/** Loudness 10-100 %. Changes the PWM duty (50 % duty is the loudest a
 *  buzzer gets), so quiet settings also save a little power. */
void buzzer_set_volume(uint8_t percent);

/** Mute everything except alarms, timers and find-my-watch. */
void buzzer_set_muted(bool muted);

#ifdef __cplusplus
}
#endif
