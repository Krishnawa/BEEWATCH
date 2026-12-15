/*
 * =============================================================================
 *  timekeeper.c
 * =============================================================================
 *  RTC_DATA_ATTR puts a variable in the 8 KB "RTC slow memory", which stays
 *  powered during deep sleep. So the source and last-sync time survive
 *  sleeping, but not a full power cut (then they start at zero again).
 * =============================================================================
 */
#include "timekeeper.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "esp_attr.h"
#include "esp_log.h"

static const char *TAG = "time";

static RTC_DATA_ATTR time_source_t s_src;
static RTC_DATA_ATTR time_t        s_last_sync;
static int16_t s_tz;

/* __DATE__ is "Dec 15 2026", __TIME__ is "10:22:01" (compile time, local). */
static time_t build_time_utc(int16_t tz)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = { 0 };
    int d = 1, y = 2026, hh = 0, mm = 0, ss = 0;
    sscanf(__DATE__, "%3s %d %d", mon, &d, &y);
    sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
    const char *p = strstr(months, mon);
    int m = p ? (int)(p - months) / 3 + 1 : 1;
    return (time_t)(days_from_civil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss - tz * 60);
}

void timekeeper_set_tz(int16_t tz_offset_min)
{
    s_tz = tz_offset_min;
    int a = abs(tz_offset_min);
    char buf[24];
    /* POSIX: "UTC-05:30" means 5:30 EAST of UTC. */
    snprintf(buf, sizeof(buf), "UTC%c%02d:%02d", tz_offset_min >= 0 ? '-' : '+', a / 60, a % 60);
    setenv("TZ", buf, 1);
    tzset();
    ESP_LOGI(TAG, "time zone %s (UTC%+d min)", buf, tz_offset_min);
}

int16_t timekeeper_get_tz(void) { return s_tz; }

void timekeeper_init(int16_t tz_offset_min)
{
    timekeeper_set_tz(tz_offset_min);
    time_t now = time(NULL);
    if (s_src == TIME_SRC_NONE || now < 1700000000) {
        /* Cold power-up: the counter starts at 1970. Use the build time. */
        struct timeval tv = { .tv_sec = build_time_utc(tz_offset_min) };
        settimeofday(&tv, NULL);
        s_src = TIME_SRC_BUILD;
        ESP_LOGW(TAG, "clock not set yet: using the firmware build time");
    }
}

void timekeeper_set_utc(time_t utc, uint32_t usec, time_source_t src)
{
    struct timeval tv = { .tv_sec = utc, .tv_usec = (suseconds_t)usec };
    struct timeval before;
    gettimeofday(&before, NULL);
    settimeofday(&tv, NULL);
    long drift_ms = (long)((before.tv_sec - utc) * 1000 + (before.tv_usec - (long)usec) / 1000);
    if (src != s_src || labs(drift_ms) > 500) {
        ESP_LOGI(TAG, "clock set from %s (was off by %ld ms)",
                 src == TIME_SRC_GNSS ? "GNSS" : src == TIME_SRC_PHONE ? "phone" : "build", drift_ms);
    }
    /* A phone sync never overrides a fresher GNSS sync's "source" label. */
    if (!(src == TIME_SRC_PHONE && s_src == TIME_SRC_GNSS && utc - s_last_sync < 6 * 3600)) {
        s_src = src;
    }
    s_last_sync = utc;
}

bool timekeeper_is_valid(void)        { return s_src == TIME_SRC_GNSS || s_src == TIME_SRC_PHONE; }
time_source_t timekeeper_source(void) { return s_src; }
time_t timekeeper_last_sync(void)     { return s_last_sync; }

const char *timekeeper_source_name(void)
{
    switch (s_src) {
    case TIME_SRC_GNSS:  return "GNSS";
    case TIME_SRC_PHONE: return "Phone";
    case TIME_SRC_BUILD: return "Build";
    default:             return "None";
    }
}

void timekeeper_local(struct tm *out)
{
    time_t now = time(NULL);
    localtime_r(&now, out);
}

uint32_t timekeeper_millis(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint32_t)(tv.tv_usec / 1000);
}
