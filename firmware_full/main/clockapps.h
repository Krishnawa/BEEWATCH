/*
 * =============================================================================
 *  clockapps.h  -  alarms, countdown timer, stopwatch, hourly chime
 * =============================================================================
 *  All of their state lives in RTC memory, so a running stopwatch or timer
 *  keeps counting while the watch is in deep sleep (they are based on the
 *  real-time clock, not on a counter we increment).
 * =============================================================================
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STOPWATCH_LAPS 5

typedef struct {
    bool     running;
    int64_t  elapsed_ms;               /* total, including the running part */
    uint8_t  nlaps;
    int64_t  laps[STOPWATCH_LAPS];     /* lap times, newest first           */
} stopwatch_t;

typedef struct {
    bool     running;
    bool     paused;
    uint32_t preset_s;                 /* the chosen length                 */
    int32_t  remaining_s;
} countdown_t;

void clockapps_init(void);

/** Once a second from the main loop: fires alarms / timer / chime events. */
void clockapps_tick(void);

/** UTC time of the next thing that must wake the watch, or 0. */
time_t clockapps_next_wake(void);

/* stopwatch */
void stopwatch_get(stopwatch_t *out);
void stopwatch_start_stop(void);
void stopwatch_lap_or_reset(void);

/* countdown timer */
void countdown_get(countdown_t *out);
void countdown_start_pause(void);
void countdown_next_preset(void);
void countdown_reset(void);

/* alarms */
void alarm_snooze(int minutes);
void alarm_dismiss(void);
bool alarm_is_ringing(void);
/** Minutes until the next enabled alarm, or -1. */
int  alarm_minutes_to_next(void);

#ifdef __cplusplus
}
#endif
