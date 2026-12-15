/*
 * =============================================================================
 *  logger.c  -  location logging + daily GNSS clock sync
 * =============================================================================
 *  A small state machine, stepped once a second by the main loop:
 *
 *     IDLE --(interval elapsed / "mark now")--> WAITING_FIX
 *     WAITING_FIX --(good fix, held 5 s)--> save point --> IDLE
 *     WAITING_FIX --(no fix in 120 s)-----> give up -----> IDLE
 *
 *  "Good fix" = 3D fix (or 2D after 60 s) and HDOP below 4.
 * =============================================================================
 */
#include "logger.h"
#include "app.h"
#include "settings.h"
#include "power.h"
#include "tracklog.h"
#include "gnss.h"
#include "timekeeper.h"

#include <math.h>
#include "esp_attr.h"
#include "esp_log.h"

static const char *TAG = "logger";

#define FIX_TIMEOUT_S     120
#define SETTLE_S          5
#define CONTINUOUS_BELOW  180       /* intervals shorter than this keep GNSS on */
#define TIMESYNC_EVERY_S  (24 * 3600)
#define TIMESYNC_TIMEOUT  180

typedef struct {
    uint32_t magic;
    time_t   next_log;
    time_t   last_point;
    time_t   next_timesync;
} logger_store_t;
#define LOG_MAGIC 0x10660E12
static RTC_DATA_ATTR logger_store_t s;

static bool   s_waiting;            /* job running: waiting for a fix */
static time_t s_job_start;
static int    s_good_for;
static bool   s_sync_job;
static time_t s_sync_start;

void logger_init(void)
{
    if (s.magic != LOG_MAGIC) {
        s.magic = LOG_MAGIC;
        s.next_log = 0;
        s.last_point = 0;
        s.next_timesync = time(NULL) + 60;     /* first sync soon after power-on */
        track_point_t last;
        if (tracklog_last(&last)) {
            s.last_point = last.utc;
            gnss_set_hint_position(last.lat_e7 / 1e7, last.lon_e7 / 1e7, last.alt_m);
        }
    }
    logger_settings_changed();
}

/* The logging interval in use: Low power mode pauses logging. */
static uint16_t interval(void)
{
    return power_profile()->logging ? settings_get()->track_interval_s : 0;
}

void logger_settings_changed(void)
{
    uint16_t iv = interval();
    if (iv == 0) {
        s.next_log = 0;
        if (s_waiting) {
            s_waiting = false;
            gnss_request(GNSS_USER_LOGGER, false);
        }
        ESP_LOGI(TAG, "location logging OFF");
    } else {
        if (!s_waiting && iv >= CONTINUOUS_BELOW) {
            gnss_request(GNSS_USER_LOGGER, false);
        }
        if (s.next_log == 0 || s.next_log > time(NULL) + iv) {
            s.next_log = time(NULL) + 5;
        }
        ESP_LOGI(TAG, "location logging every %u s", iv);
    }
}

void logger_mark_now(void)
{
    if (!s_waiting) {
        s_waiting = true;
        s_job_start = time(NULL);
        s_good_for = 0;
        gnss_request(GNSS_USER_LOGGER, true);
    }
}

void logger_sync_time_now(void)
{
    s.next_timesync = time(NULL);
}

static void save_point(const gnss_state_t *g)
{
    track_point_t p = {
        .utc = (uint32_t)time(NULL),
        .lat_e7 = (int32_t)lround(g->lat * 1e7),
        .lon_e7 = (int32_t)lround(g->lon * 1e7),
        .alt_m = (int16_t)lroundf(g->alt_m),
        /* bit 7 marks points from the GPS demo, so the app can tell them apart */
        .sats = (uint8_t)((g->sats_used & 0x7F) | (g->simulated ? 0x80 : 0)),
        .hdop_x10 = (uint8_t)fminf(g->hdop * 10.0f, 255.0f),
    };
    if (tracklog_append(&p) == ESP_OK) {
        s.last_point = p.utc;
        ESP_LOGI(TAG, "point %lu saved: %.6f, %.6f, %d m, %u sats",
                 (unsigned long)tracklog_count(), g->lat, g->lon, p.alt_m, p.sats);
        app_post(APP_EVT_LOGGED, 0, 0);
    }
}

void logger_tick(void)
{
    time_t now = time(NULL);
    uint16_t iv = interval();

    /* --- start a logging job when due --- */
    if (iv > 0 && !s_waiting && s.next_log && now >= s.next_log) {
        logger_mark_now();
        s.next_log = now + iv;
    }

    /* --- logging job running --- */
    if (s_waiting) {
        gnss_state_t g;
        gnss_get(&g);
        long age = (long)(now - s_job_start);
        bool good = (g.status == GNSS_FIX_3D || (g.status == GNSS_FIX_2D && age > 60)) &&
                    g.hdop > 0 && g.hdop < 4.0f;
        s_good_for = good ? s_good_for + 1 : 0;

        bool done = false;
        if (s_good_for >= SETTLE_S) {
            save_point(&g);
            done = true;
        } else if (age > FIX_TIMEOUT_S) {
            ESP_LOGW(TAG, "no fix within %d s, skipping this point", FIX_TIMEOUT_S);
            done = true;
        }
        if (done) {
            s_waiting = false;
            /* Short interval: leave the receiver running between points. */
            bool keep = iv > 0 && iv < CONTINUOUS_BELOW;
            gnss_request(GNSS_USER_LOGGER, keep);
            if (keep) {
                s_job_start = now;
            }
        }
    }

    /* --- daily clock sync from the satellites --- */
    if (settings_get()->gps_daily_sync && !s_sync_job && now >= s.next_timesync &&
        power_gps_sync_needed(now)) {
        s_sync_job = true;
        s_sync_start = now;
        gnss_request(GNSS_USER_TIMESYNC, true);
    }
    if (s_sync_job) {
        bool synced = timekeeper_source() == TIME_SRC_GNSS &&
                      timekeeper_last_sync() >= s_sync_start - 1;
        if (synced || now - s_sync_start > TIMESYNC_TIMEOUT) {
            s_sync_job = false;
            gnss_request(GNSS_USER_TIMESYNC, false);
            /* success: again tomorrow; failure (indoors?): try in 3 hours */
            s.next_timesync = now + (synced ? (time_t)power_profile()->gps_sync_every_s : 3 * 3600);
            ESP_LOGI(TAG, "GNSS clock sync %s", synced ? "done" : "failed (no fix)");
        }
    }
}

bool logger_busy(void)
{
    uint16_t iv = interval();
    return s_waiting || s_sync_job || (iv > 0 && iv < CONTINUOUS_BELOW);
}

time_t logger_next_wake(void)
{
    time_t best = 0;
    if (interval() > 0 && s.next_log) {
        best = s.next_log;
    }
    time_t sync_at = s.next_timesync;
    if (!power_gps_sync_needed(sync_at)) {
        /* the phone (or GPS) set the clock recently: no need to wake for it */
        sync_at = timekeeper_last_sync() + (time_t)power_profile()->gps_sync_every_s;
    }
    if (settings_get()->gps_daily_sync && (best == 0 || sync_at < best)) {
        best = sync_at;
    }
    return best;
}

time_t logger_last_point(void) { return s.last_point; }
