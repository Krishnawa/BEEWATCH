/*
 * =============================================================================
 *  usage.c  -  where did the battery go? Seconds per state, per day
 * =============================================================================
 *  main/power.c adds one second to the right counters every second while the
 *  watch is awake, and the whole deep-sleep time after each wake-up. The
 *  phone app turns these times into estimated milliamp-hours per part
 *  (screen, GPS, Bluetooth, CPU, sleep) and an estimated battery life.
 *
 *  Kept in RTC memory (survives deep sleep) and saved to flash at most once
 *  an hour and before deep sleep, so a reset loses at most an hour.
 * =============================================================================
 */
#include "battery.h"
#include "settings.h"

#include <string.h>
#include "esp_attr.h"
#include "esp_timer.h"

#define USE_MAGIC 0x05E0DA71u

typedef struct {
    uint32_t    magic;
    uint32_t    sleep_start;            /* UTC when deep sleep began, 0 = awake */
    power_day_t d[POWER_DAYS];          /* [0] = today                          */
} usage_store_t;

static RTC_DATA_ATTR usage_store_t s_u;
static int64_t s_saved_us;

void battery_usage_init(void)
{
    if (s_u.magic != USE_MAGIC) {
        if (storage_load_blob("pusage", &s_u, sizeof(s_u)) != ESP_OK || s_u.magic != USE_MAGIC) {
            memset(&s_u, 0, sizeof(s_u));
            s_u.magic = USE_MAGIC;
        }
        s_u.sleep_start = 0;            /* a reset is not a sleep */
    }
    s_saved_us = esp_timer_get_time();
}

power_day_t *battery_usage_today(uint32_t day)
{
    if (s_u.d[0].day != day) {
        if (s_u.d[0].day != 0 && day > s_u.d[0].day) {
            uint32_t shift = day - s_u.d[0].day;
            if (shift >= POWER_DAYS) {
                memset(s_u.d, 0, sizeof(s_u.d));
            } else {
                memmove(&s_u.d[shift], &s_u.d[0], sizeof(power_day_t) * (POWER_DAYS - shift));
                memset(&s_u.d[0], 0, sizeof(power_day_t) * shift);
            }
        } else if (day < s_u.d[0].day) {
            memset(s_u.d, 0, sizeof(s_u.d));   /* clock went backwards a lot */
        }
        s_u.d[0].day = day;
    }
    return &s_u.d[0];
}

int battery_usage_get(power_day_t *out, int max)
{
    int n = 0;
    for (int i = 0; i < POWER_DAYS && n < max; i++) {
        if (s_u.d[i].day != 0) {
            out[n++] = s_u.d[i];
        }
    }
    return n;
}

void battery_usage_sleeping(uint32_t utc)
{
    s_u.sleep_start = utc;
    battery_usage_save(false);
}

uint32_t battery_usage_woke(void)
{
    uint32_t start = s_u.sleep_start;
    s_u.sleep_start = 0;
    return start;
}

void battery_usage_save(bool force)
{
    int64_t now = esp_timer_get_time();
    if (force || now - s_saved_us > 3600LL * 1000000) {
        storage_save_blob("pusage", &s_u, sizeof(s_u));
        s_saved_us = now;
    }
}
