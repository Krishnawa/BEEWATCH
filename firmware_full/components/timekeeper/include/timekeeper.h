/*
 * =============================================================================
 *  timekeeper.h  -  what time is it, and how sure are we?
 * =============================================================================
 *
 *  The ESP32-S3 has a real-time counter that keeps running in deep sleep,
 *  clocked by the 32.768 kHz crystal on the board. ESP-IDF turns it into the
 *  normal C clock: time(), gettimeofday(), localtime_r().
 *
 *  That clock only needs to be SET now and then. Sources, best first:
 *    1. GNSS: UTC from the satellites, aligned to the PPS pulse (< 1 ms)
 *    2. Phone: the app sends its clock when it connects
 *    3. Firmware build time: a rough guess so the watch is never at 1970
 *
 *  Time zone: we store the offset from UTC in minutes (India = +330) and
 *  build a POSIX "TZ" string from it, e.g. "UTC-05:30" (POSIX signs are
 *  reversed: west of Greenwich is positive).
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TIME_SRC_NONE = 0,   /* never set: showing the firmware build time */
    TIME_SRC_BUILD,
    TIME_SRC_PHONE,
    TIME_SRC_GNSS,
} time_source_t;

/** Apply the time zone; if the clock was never set, use the build time. */
void timekeeper_init(int16_t tz_offset_min);

/** Change the time zone (minutes east of UTC). */
void timekeeper_set_tz(int16_t tz_offset_min);
int16_t timekeeper_get_tz(void);

/** Set the clock to this UTC time. */
void timekeeper_set_utc(time_t utc, uint32_t usec, time_source_t src);

/** true once the clock was set from GNSS or the phone. */
bool timekeeper_is_valid(void);
time_source_t timekeeper_source(void);
const char *timekeeper_source_name(void);
/** UTC time of the last successful sync (0 = never). */
time_t timekeeper_last_sync(void);

/** Local time, broken down (year, month, hour ...). */
void timekeeper_local(struct tm *out);

/** Milliseconds within the current second (for smooth second hands). */
uint32_t timekeeper_millis(void);

/* ---- Astronomy (astro.c) --------------------------------------------------- */

/** Sunrise / sunset for a place and local date, in minutes after local
 *  midnight. Returns false at polar day/night. */
bool astro_sun_times(double lat, double lon, int year, int month, int day,
                     int16_t tz_offset_min, int *rise_min, int *set_min);

/** Moon phase 0.0 = new, 0.25 = first quarter, 0.5 = full, 0.75 = last quarter. */
double astro_moon_phase(time_t utc);

/** Lit fraction of the moon, 0..1. */
double astro_moon_illumination(double phase);

/** A name like "Waxing crescent". */
const char *astro_moon_name(double phase);

/** Days between 1970-01-01 and a calendar date (Howard Hinnant's method). */
int64_t days_from_civil(int y, int m, int d);

#ifdef __cplusplus
}
#endif
