/*
 * =============================================================================
 *  clockapps.c  -  alarms, countdown timer, stopwatch, hourly chime
 * =============================================================================
 */
#include "clockapps.h"
#include "app.h"
#include "settings.h"
#include "timekeeper.h"

#include <string.h>
#include <sys/time.h>
#include "esp_attr.h"
#include "esp_log.h"

static const char *TAG = "clockapps";

static const uint32_t PRESETS[] = { 60, 180, 300, 600, 900, 1500, 1800, 3600 };
#define NPRESETS (sizeof(PRESETS) / sizeof(PRESETS[0]))

typedef struct {
    uint32_t magic;
    /* stopwatch: start time in ms of the real-time clock */
    bool     sw_running;
    int64_t  sw_start_ms;
    int64_t  sw_acc_ms;
    uint8_t  sw_nlaps;
    int64_t  sw_laps[STOPWATCH_LAPS];
    int64_t  sw_last_lap_ms;
    /* countdown */
    bool     cd_running, cd_paused;
    uint8_t  cd_preset;
    time_t   cd_end_utc;
    int32_t  cd_left_s;            /* when paused */
    /* alarms */
    int32_t  alarm_fired_key;      /* day*1440 + minute of the last ring */
    time_t   snooze_until;
    int8_t   ringing;              /* alarm index, -1 = none */
    /* chime */
    int32_t  chime_key;
} clock_store_t;

#define CLK_MAGIC 0xC10C4A55
static RTC_DATA_ATTR clock_store_t s;

static int64_t now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

void clockapps_init(void)
{
    if (s.magic != CLK_MAGIC) {
        memset(&s, 0, sizeof(s));
        s.magic = CLK_MAGIC;
        s.cd_preset = 2;                       /* 5 minutes */
        s.ringing = -1;
    }
}

/* ---- stopwatch ----------------------------------------------------------- */
void stopwatch_get(stopwatch_t *out)
{
    out->running = s.sw_running;
    out->elapsed_ms = s.sw_acc_ms + (s.sw_running ? now_ms() - s.sw_start_ms : 0);
    out->nlaps = s.sw_nlaps;
    memcpy(out->laps, s.sw_laps, sizeof(out->laps));
}

void stopwatch_start_stop(void)
{
    if (s.sw_running) {
        s.sw_acc_ms += now_ms() - s.sw_start_ms;
        s.sw_running = false;
    } else {
        s.sw_start_ms = now_ms();
        s.sw_running = true;
    }
}

void stopwatch_lap_or_reset(void)
{
    if (s.sw_running) {
        stopwatch_t sw;
        stopwatch_get(&sw);
        memmove(&s.sw_laps[1], &s.sw_laps[0], sizeof(int64_t) * (STOPWATCH_LAPS - 1));
        s.sw_laps[0] = sw.elapsed_ms - s.sw_last_lap_ms;   /* this lap only */
        s.sw_last_lap_ms = sw.elapsed_ms;
        if (s.sw_nlaps < STOPWATCH_LAPS) {
            s.sw_nlaps++;
        }
    } else {
        s.sw_acc_ms = 0;
        s.sw_nlaps = 0;
        s.sw_last_lap_ms = 0;
        memset(s.sw_laps, 0, sizeof(s.sw_laps));
    }
}

/* ---- countdown ------------------------------------------------------------ */
void countdown_get(countdown_t *out)
{
    out->running = s.cd_running;
    out->paused = s.cd_paused;
    out->preset_s = PRESETS[s.cd_preset % NPRESETS];
    if (s.cd_running && !s.cd_paused) {
        long left = (long)(s.cd_end_utc - time(NULL));
        out->remaining_s = left > 0 ? (int32_t)left : 0;
    } else if (s.cd_running) {
        out->remaining_s = s.cd_left_s;
    } else {
        out->remaining_s = (int32_t)out->preset_s;
    }
}

void countdown_start_pause(void)
{
    if (!s.cd_running) {
        s.cd_running = true;
        s.cd_paused = false;
        s.cd_end_utc = time(NULL) + (time_t)PRESETS[s.cd_preset % NPRESETS];
    } else if (s.cd_paused) {
        s.cd_paused = false;
        s.cd_end_utc = time(NULL) + s.cd_left_s;
    } else {
        countdown_t c;
        countdown_get(&c);
        s.cd_left_s = c.remaining_s;
        s.cd_paused = true;
    }
}

void countdown_next_preset(void)
{
    if (!s.cd_running) {
        s.cd_preset = (uint8_t)((s.cd_preset + 1) % NPRESETS);
    }
}

void countdown_reset(void)
{
    s.cd_running = false;
    s.cd_paused = false;
}

/* ---- alarms --------------------------------------------------------------- */
/* Does alarm `a` ring on this weekday? tm_wday: 0 = Sunday. Our bits: bit0 = Mon. */
static bool alarm_on_day(const alarm_t *a, int tm_wday)
{
    if (a->days == 0) {
        return true;                              /* "once": next occurrence */
    }
    int bit = (tm_wday + 6) % 7;                  /* Monday = 0 ... Sunday = 6 */
    return (a->days >> bit) & 1;
}

void alarm_snooze(int minutes)
{
    if (s.ringing >= 0) {
        s.snooze_until = time(NULL) + minutes * 60;
        s.ringing = -1;
    }
}

void alarm_dismiss(void)
{
    s.ringing = -1;
    s.snooze_until = 0;
}

bool alarm_is_ringing(void) { return s.ringing >= 0; }

int alarm_minutes_to_next(void)
{
    if (!timekeeper_is_valid() && timekeeper_source() != TIME_SRC_BUILD) {
        return -1;
    }
    struct tm t;
    timekeeper_local(&t);
    int now_min = t.tm_hour * 60 + t.tm_min;
    int best = -1;
    alarm_t *al = alarms_get();
    for (int i = 0; i < ALARM_COUNT; i++) {
        if (!al[i].enabled) {
            continue;
        }
        for (int d = 0; d < 8; d++) {
            int wday = (t.tm_wday + d) % 7;
            int at = d * 1440 + al[i].hour * 60 + al[i].minute;
            if (at <= now_min) {
                continue;
            }
            if (alarm_on_day(&al[i], wday)) {
                int diff = at - now_min;
                if (best < 0 || diff < best) {
                    best = diff;
                }
                break;
            }
        }
    }
    return best;
}

/* ---- once a second ---------------------------------------------------------- */
void clockapps_tick(void)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    int32_t day = (t.tm_year - 70) * 366 + t.tm_yday;
    int32_t key = day * 1440 + t.tm_hour * 60 + t.tm_min;

    /* Countdown finished? */
    if (s.cd_running && !s.cd_paused && now >= s.cd_end_utc) {
        s.cd_running = false;
        ESP_LOGI(TAG, "timer done");
        app_post(APP_EVT_TIMER_DONE, 0, 0);
    }

    /* Snoozed alarm due? */
    if (s.snooze_until && now >= s.snooze_until) {
        s.snooze_until = 0;
        s.ringing = 0;
        app_post(APP_EVT_ALARM, 0, 0);
    }

    /* Alarms: compare hh:mm once per minute. */
    if (key != s.alarm_fired_key) {
        alarm_t *al = alarms_get();
        for (int i = 0; i < ALARM_COUNT; i++) {
            if (al[i].enabled && al[i].hour == t.tm_hour && al[i].minute == t.tm_min &&
                alarm_on_day(&al[i], t.tm_wday)) {
                s.alarm_fired_key = key;
                s.ringing = (int8_t)i;
                if (al[i].days == 0) {
                    al[i].enabled = false;            /* one-shot alarm */
                    alarms_save();
                }
                ESP_LOGI(TAG, "alarm %d", i);
                app_post(APP_EVT_ALARM, i, 0);
                break;
            }
        }
    }

    /* Hourly chime at hh:00, not at night (22:00-07:59). */
    settings_t *st = settings_get();
    if (st->hourly_chime && t.tm_min == 0 && t.tm_sec < 30 && key != s.chime_key &&
        t.tm_hour >= 8 && t.tm_hour < 22) {
        s.chime_key = key;
        app_post(APP_EVT_CHIME, t.tm_hour, 0);
    }
}

time_t clockapps_next_wake(void)
{
    time_t now = time(NULL);
    time_t best = 0;
#define CONSIDER(x) do { time_t _v = (x); if (_v > now && (best == 0 || _v < best)) best = _v; } while (0)

    if (s.cd_running && !s.cd_paused) {
        CONSIDER(s.cd_end_utc);
    }
    if (s.snooze_until) {
        CONSIDER(s.snooze_until);
    }
    int m = alarm_minutes_to_next();
    if (m >= 0) {
        struct tm t;
        localtime_r(&now, &t);
        CONSIDER(now - t.tm_sec + (time_t)m * 60);
    }
    if (settings_get()->hourly_chime) {
        struct tm t;
        localtime_r(&now, &t);
        CONSIDER(now - t.tm_sec - t.tm_min * 60 + 3600);
    }
#undef CONSIDER
    return best;
}
