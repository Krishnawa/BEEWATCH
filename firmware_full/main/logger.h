/*
 * =============================================================================
 *  logger.h  -  "store my location every N minutes"
 * =============================================================================
 *  Every interval (Settings or the phone app: 1, 5, 15, 30, 60 min) the
 *  logger switches the GNSS on, waits for a good fix (up to 2 minutes),
 *  saves one point to the track log and switches the GNSS off again.
 *  Between points the watch can be in deep sleep: a timer wakes it up.
 *  With intervals under 3 minutes the GNSS simply stays on.
 *
 *  The logger also runs the daily "set the clock from the satellites" job.
 * =============================================================================
 */
#pragma once
#include <stdbool.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

void   logger_init(void);
void   logger_tick(void);              /* once a second               */
void   logger_settings_changed(void);  /* interval changed            */
void   logger_mark_now(void);          /* take a point right away     */
void   logger_sync_time_now(void);     /* GNSS clock sync right away  */
bool   logger_busy(void);              /* GNSS job running: stay awake */
time_t logger_next_wake(void);         /* UTC of the next job, 0 = none */
time_t logger_last_point(void);

#ifdef __cplusplus
}
#endif
