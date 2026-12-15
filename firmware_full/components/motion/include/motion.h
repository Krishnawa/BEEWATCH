/*
 * =============================================================================
 *  motion.h  -  accelerometer + gyroscope: gestures, steps, tilt
 * =============================================================================
 *
 *  The MPU-6050 measures
 *    - acceleration on 3 axes in "g" (1 g = gravity). Lying flat, screen up,
 *      it reads about (0, 0, +1): that is how we know which way is up.
 *    - rotation speed on 3 axes in degrees per second (gyroscope).
 *
 *  From that, a 50 Hz task computes:
 *    - pitch / roll angles (spirit level, tilt games)
 *    - raise-to-wake: the wrist turned the screen towards your face
 *    - flick: a quick wrist twist (next page)
 *    - steps: peaks in the acceleration while walking
 *
 *  While the chip is in deep sleep, the MPU-6050 keeps watching on its own
 *  ("cycle mode", ~10 uA) and pulls GPIO13 low when it feels movement. That
 *  wakes the ESP32-S3 up again. See docs/06-POWER-AND-DEEP-SLEEP.md.
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Which sensor axis points OUT of the screen, and its sign. If raise-to-wake
 * or the spirit level behave upside-down on your board, change these two. */
#define MOTION_FACE_AXIS  2     /* 0 = X, 1 = Y, 2 = Z */
#define MOTION_FACE_SIGN  (+1)

typedef struct {
    bool  ok;                   /* sensor answered                 */
    uint8_t who_am_i;
    float ax, ay, az;           /* g                               */
    float gx, gy, gz;           /* degrees per second              */
    float temp_c;               /* chip temperature                */
    float pitch, roll;          /* degrees, -90..90                */
    float face_up;              /* +1 = screen to the sky          */
} motion_sample_t;

#define ACTIVITY_DAYS 7

typedef struct {
    uint32_t steps_today;
    uint32_t goal;
    float    cadence_spm;       /* steps per minute right now      */
    uint32_t distance_m;
    uint32_t kcal;
    uint16_t active_min;        /* minutes with > 60 steps         */
    uint32_t history[ACTIVITY_DAYS];   /* [0] = yesterday, [1] = day before ... */
    uint32_t minutes_still;     /* since the last step             */
} activity_t;

typedef enum {
    MOTION_EVT_RAISE,           /* raise-to-wake gesture           */
    MOTION_EVT_FLICK,           /* quick wrist twist               */
    MOTION_EVT_GOAL,            /* step goal reached today         */
    MOTION_EVT_IDLE_NUDGE,      /* 50 minutes without moving       */
    MOTION_EVT_NEW_DAY,         /* midnight passed                 */
} motion_event_t;

typedef void (*motion_event_cb_t)(motion_event_t evt);

/** Start the sensor and the sampling task. */
esp_err_t motion_init(motion_event_cb_t cb);

/** Latest sample (copy). */
void motion_get(motion_sample_t *out);

/** Steps and history (copy). */
void activity_get(activity_t *out);

/** Body data for distance and calories, plus the daily goal. */
void activity_set_profile(uint16_t goal, uint16_t height_cm, uint16_t weight_kg);

/** Write today's counters to flash (call before deep sleep). */
void activity_save(void);

/** Reset today's step count (settings menu). */
void activity_reset_today(void);

/** Arm the sensor for deep sleep: wake on movement, or sleep fully. */
void motion_prepare_deep_sleep(bool wake_on_motion);

/** Raise-to-wake sensitivity: 0 = low (big deliberate lift), 1 = normal,
 *  2 = high (small lift wakes it). Also sets the deep-sleep motion threshold. */
void motion_set_raise_sensitivity(uint8_t level);

/** Screen rotation in quarter turns (0-3), same as display_set_rotation().
 *  Pitch / roll (spirit level, tilt game) are turned to match the screen. */
void motion_set_rotation(uint8_t quarter_turns);

/** After waking from deep sleep by GPIO13: was it a raise-to-look? */
bool motion_woke_by_raise(void);

#ifdef __cplusplus
}
#endif
