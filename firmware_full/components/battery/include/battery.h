/*
 * =============================================================================
 *  battery.h  -  how full is the battery?
 * =============================================================================
 *
 *  A lithium battery's voltage tells us roughly how full it is:
 *  4.20 V = full, about 3.70 V = half, 3.30 V = empty (the watch must stop).
 *  We switch a 1:2 voltage divider on (GPIO36), measure it with the ADC
 *  (GPIO14), and switch it off again so it does not drain the battery.
 *
 *  While charging, the charger pushes the voltage up, so the percentage reads
 *  high; the screen then shows "charging" instead of trusting the number.
 *
 *  Every 10 minutes one point goes into a 24-hour history (144 points) for
 *  the battery graph. The history lives in RTC memory (kept in deep sleep)
 *  and is copied to flash every hour.
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BATTERY_HISTORY 144

typedef struct {
    uint16_t mv;            /* battery voltage in millivolts      */
    uint8_t  percent;       /* 0-100                              */
    bool     charging;      /* charger STAT pin is low            */
    int16_t  hours_left;    /* estimate from the history, -1 = ?  */
    float    drain_pct_h;   /* % per hour (discharging)           */
} battery_state_t;

typedef struct {
    uint32_t utc;
    uint16_t mv;
    uint8_t  percent;
    uint8_t  charging;
} battery_point_t;
_Static_assert(sizeof(battery_point_t) == 8, "battery_point_t is sent to the phone: 8 bytes");

typedef enum {
    BATTERY_EVT_LOW,            /* fell below 10 %                 */
    BATTERY_EVT_CRITICAL,       /* below 3 %: go to deep sleep     */
    BATTERY_EVT_CHARGING,       /* charger started                 */
    BATTERY_EVT_CHARGE_DONE,    /* charger stopped (full / unplugged) */
} battery_event_t;

typedef void (*battery_event_cb_t)(battery_event_t evt);

esp_err_t battery_init(battery_event_cb_t cb);

/** Latest values (measured every 30 s while awake). */
void battery_get(battery_state_t *out);

/** Measure now (e.g. right after waking from deep sleep). */
void battery_measure_now(void);

/** Copy the history, oldest first. Returns the number of points. */
int battery_history(battery_point_t *out, int max);

/** Save the history to flash (before deep sleep). */
void battery_save(void);

/* ---- Power usage per day (usage.c) ---------------------------------------- */
#define POWER_DAYS 7

typedef struct {
    uint32_t day;          /* local day number (days since 1970)         */
    uint32_t screen_s;     /* screen on                                  */
    uint32_t bri_sum;      /* brightness % x seconds while on (average)  */
    uint32_t awake_s;      /* awake with the screen off (CPU naps)       */
    uint32_t deep_s;       /* in deep sleep                              */
    uint32_t gps_s;        /* GNSS receiver powered                      */
    uint32_t ble_s;        /* phone connected                            */
    uint32_t adv_s;        /* advertising (visible), not connected       */
    uint32_t buzz_s;       /* buzzer sounding                            */
    uint16_t wakes;        /* wake-ups from deep sleep                   */
    uint8_t  mode;         /* power mode used most recently              */
    uint8_t  pad;
} power_day_t;
_Static_assert(sizeof(power_day_t) == 40, "power_day_t is sent to the phone: 40 bytes");

void         battery_usage_init(void);
/** Today's record (rolls the days over when the date changes). */
power_day_t *battery_usage_today(uint32_t day);
/** Copy the days, [0] = today. Returns how many. */
int          battery_usage_get(power_day_t *out, int max);
/** Remember when deep sleep began / get it back after waking (0 = none). */
void         battery_usage_sleeping(uint32_t utc);
uint32_t     battery_usage_woke(void);
/** Save to flash (at most hourly unless force). */
void         battery_usage_save(bool force);

/** Voltage -> percent, using a typical Li-ion discharge curve. */
uint8_t battery_percent_from_mv(uint16_t mv);

#ifdef __cplusplus
}
#endif
