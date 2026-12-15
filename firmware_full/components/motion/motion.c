/*
 * =============================================================================
 *  motion.c  -  sampling task, gestures, step counter, daily history
 * =============================================================================
 */
#include "motion.h"
#include "mpu6050.h"
#include "settings.h"           /* storage_save_blob / storage_load_blob */

#include <math.h>
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_attr.h"

static const char *TAG = "motion";

#define SAMPLE_MS 20                          /* 50 Hz */

static motion_event_cb_t s_cb;
static SemaphoreHandle_t s_lock;
static motion_sample_t   s_sample;

/* ---- Activity data. Kept in RTC memory (survives deep sleep) and saved to
 *      flash on each new day and before deep sleep. ---------------------- */
typedef struct {
    uint32_t magic;
    int32_t  day;                             /* days since 1970, local   */
    uint32_t steps;
    uint16_t active_min;
    uint8_t  goal_sent;
    uint8_t  nudge_sent;
    uint32_t history[ACTIVITY_DAYS];
    int64_t  last_step_utc;
} activity_store_t;

#define ACT_MAGIC 0xBEE57E95
static RTC_DATA_ATTR activity_store_t s_act;
static uint32_t s_goal = 8000, s_height = 170, s_weight = 65;
static float    s_cadence;

static void emit(motion_event_t e)
{
    if (s_cb) {
        s_cb(e);
    }
}

static int32_t local_day(void)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    /* tm_gmtoff is not available everywhere; compute from yday + year. */
    return (int32_t)((t.tm_year - 70) * 366 + t.tm_yday);   /* unique per day, monotonic */
}

void activity_save(void)
{
    storage_save_blob("activity", &s_act, sizeof(s_act));
}

void activity_reset_today(void)
{
    s_act.steps = 0;
    s_act.goal_sent = 0;
    activity_save();
}

static void check_new_day(void)
{
    if (time(NULL) < 1700000000) {
        return;                               /* clock not set yet */
    }
    int32_t d = local_day();
    if (s_act.day == 0) {
        s_act.day = d;
        return;
    }
    if (d != s_act.day) {
        int shift = d - s_act.day;
        if (shift < 0 || shift > 400) {
            shift = 1;                        /* clock jumped: treat as one day */
        }
        for (int k = 0; k < shift && k < ACTIVITY_DAYS; k++) {
            memmove(&s_act.history[1], &s_act.history[0], sizeof(uint32_t) * (ACTIVITY_DAYS - 1));
            s_act.history[0] = (k == 0) ? s_act.steps : 0;
        }
        s_act.day = d;
        s_act.steps = 0;
        s_act.active_min = 0;
        s_act.goal_sent = 0;
        activity_save();
        emit(MOTION_EVT_NEW_DAY);
    }
}

/* ---- Step detector -------------------------------------------------------
 *  1. magnitude of acceleration (1 g at rest, wiggles while walking)
 *  2. smoothed ("low-pass") version, and a slow "baseline"
 *  3. a step = the smoothed value rises 0.12 g above the baseline
 *  4. steps only count after 4 in a row with a walking rhythm
 *     (0.28 - 2 s apart). That ignores single arm movements.
 * ------------------------------------------------------------------------ */
static float    s_lp = 1.0f, s_base = 1.0f;
static bool     s_above;
static int64_t  s_last_step_ms;
static uint8_t  s_pending;
static uint32_t s_steps_this_min;

static void add_steps(uint32_t n)
{
    s_act.steps += n;
    s_steps_this_min += n;
    s_act.last_step_utc = time(NULL);
    s_act.nudge_sent = 0;
    if (!s_act.goal_sent && s_act.steps >= s_goal) {
        s_act.goal_sent = 1;
        emit(MOTION_EVT_GOAL);
    }
}

static void step_detector(const motion_sample_t *m, int64_t now_ms)
{
    float mag = sqrtf(m->ax * m->ax + m->ay * m->ay + m->az * m->az);
    s_lp += 0.25f * (mag - s_lp);
    s_base += 0.02f * (s_lp - s_base);
    float d = s_lp - s_base;

    if (!s_above && d > 0.12f) {
        s_above = true;
        int64_t dt = now_ms - s_last_step_ms;
        if (dt > 280) {
            if (dt < 2000) {
                if (s_pending < 4) {
                    if (++s_pending == 4) {
                        add_steps(4);
                    }
                } else {
                    add_steps(1);
                }
                s_cadence = s_cadence * 0.7f + (60000.0f / (float)dt) * 0.3f;
            } else {
                s_pending = 1;
            }
            s_last_step_ms = now_ms;
        }
    } else if (s_above && d < 0.04f) {
        s_above = false;
    }
    if (now_ms - s_last_step_ms > 3000) {
        s_cadence = 0;
    }
}

/* ---- Gestures ------------------------------------------------------------ */
#define HIST 25                                /* 0.5 s of face_up values */
static float   s_face_hist[HIST];
static int     s_face_i;
static int64_t s_last_raise_ms, s_last_flick_ms;
static uint8_t s_raise_sens = 1;               /* 0 low, 1 normal, 2 high */
static uint8_t s_rot;                          /* screen quarter turns    */

/* thresholds per sensitivity: face-up now, face-up before, deep-sleep MOT_THR */
static const float   RAISE_UP[3]   = { 0.78f, 0.65f, 0.52f };
static const float   RAISE_FROM[3] = { 0.15f, 0.25f, 0.38f };
static const uint8_t WAKE_THR[3]   = { 20, 12, 7 };

void motion_set_raise_sensitivity(uint8_t level) { s_raise_sens = level > 2 ? 2 : level; }
void motion_set_rotation(uint8_t q)              { s_rot = q & 3; }

static void gestures(const motion_sample_t *m, int64_t now_ms)
{
    s_face_hist[s_face_i] = m->face_up;
    s_face_i = (s_face_i + 1) % HIST;

    /* Raise: screen now facing up (> 0.65 g) but it was not, within the
     * last half second (< 0.25 g), and the arm is not shaking hard. */
    float min_face = 2.0f;
    for (int i = 0; i < HIST; i++) {
        if (s_face_hist[i] < min_face) {
            min_face = s_face_hist[i];
        }
    }
    float mag = sqrtf(m->ax * m->ax + m->ay * m->ay + m->az * m->az);
    if (m->face_up > RAISE_UP[s_raise_sens] && min_face < RAISE_FROM[s_raise_sens] && fabsf(mag - 1.0f) < 0.35f &&
        now_ms - s_last_raise_ms > 1500) {
        s_last_raise_ms = now_ms;
        emit(MOTION_EVT_RAISE);
    }

    /* Flick: a fast twist around the forearm axis. */
    float g = fmaxf(fabsf(m->gx), fabsf(m->gy));
    if (g > 320.0f && now_ms - s_last_flick_ms > 1200) {
        s_last_flick_ms = now_ms;
        emit(MOTION_EVT_FLICK);
    }
}

/* ---- The 50 Hz task ------------------------------------------------------ */
static void motion_task(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    int64_t minute_start = esp_timer_get_time() / 1000;
    int fails = 0;

    while (true) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(SAMPLE_MS));
        uint8_t b[14];
        if (mpu_read(MPU_ACCEL_XOUT_H, b, sizeof(b)) != ESP_OK) {
            if (++fails == 50) {
                ESP_LOGW(TAG, "sensor not answering");
                mpu_configure_active();
                fails = 0;
            }
            continue;
        }
        fails = 0;
#define S16(i) ((int16_t)((b[i] << 8) | b[(i) + 1]))
        motion_sample_t m = { .ok = true, .who_am_i = s_sample.who_am_i };
        m.ax = S16(0) / 8192.0f;
        m.ay = S16(2) / 8192.0f;
        m.az = S16(4) / 8192.0f;
        m.temp_c = S16(6) / 340.0f + 36.53f;
        m.gx = S16(8) / 65.5f;
        m.gy = S16(10) / 65.5f;
        m.gz = S16(12) / 65.5f;
#undef S16
        /* Turn X/Y with the screen so "up" on the display stays "up". */
        for (uint8_t q = 0; q < s_rot; q++) {
            float t = m.ax; m.ax = -m.ay; m.ay = t;
            t = m.gx; m.gx = -m.gy; m.gy = t;
        }
        m.pitch = atan2f(m.ax, sqrtf(m.ay * m.ay + m.az * m.az)) * 57.2958f;
        m.roll  = atan2f(m.ay, sqrtf(m.ax * m.ax + m.az * m.az)) * 57.2958f;
        float axis = MOTION_FACE_AXIS == 0 ? m.ax : MOTION_FACE_AXIS == 1 ? m.ay : m.az;
        m.face_up = axis * MOTION_FACE_SIGN;

        int64_t now_ms = esp_timer_get_time() / 1000;
        step_detector(&m, now_ms);
        gestures(&m, now_ms);

        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_sample = m;
        xSemaphoreGive(s_lock);

        /* Once a minute: active minutes, new day, inactivity nudge. */
        if (now_ms - minute_start >= 60000) {
            minute_start = now_ms;
            if (s_steps_this_min > 60) {
                s_act.active_min++;
            }
            s_steps_this_min = 0;
            check_new_day();

            time_t now = time(NULL);
            struct tm t;
            localtime_r(&now, &t);
            if (!s_act.nudge_sent && t.tm_hour >= 9 && t.tm_hour < 21 &&
                s_act.last_step_utc > 0 && now - s_act.last_step_utc > 50 * 60) {
                s_act.nudge_sent = 1;
                emit(MOTION_EVT_IDLE_NUDGE);
            }
        }
    }
}

esp_err_t motion_init(motion_event_cb_t cb)
{
    s_cb = cb;
    s_lock = xSemaphoreCreateMutex();

    /* Activity: RTC memory if we come back from deep sleep, else flash. */
    if (s_act.magic != ACT_MAGIC) {
        if (storage_load_blob("activity", &s_act, sizeof(s_act)) != ESP_OK || s_act.magic != ACT_MAGIC) {
            memset(&s_act, 0, sizeof(s_act));
            s_act.magic = ACT_MAGIC;
        }
    }
    if (s_act.last_step_utc == 0) {
        s_act.last_step_utc = time(NULL);
    }

    esp_err_t err = mpu_open();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C setup failed: %s", esp_err_to_name(err));
        return err;
    }
    uint8_t who = 0;
    if (mpu_read(MPU_WHO_AM_I, &who, 1) != ESP_OK || who == 0x00 || who == 0xFF) {
        ESP_LOGE(TAG, "MPU-6050 not found on I2C (SDA %d, SCL %d)", 3, 4);
        return ESP_ERR_NOT_FOUND;
    }
    s_sample.who_am_i = who;
    ESP_LOGI(TAG, "MPU-6050 found, WHO_AM_I = 0x%02X", who);
    ESP_ERROR_CHECK_WITHOUT_ABORT(mpu_configure_active());

    xTaskCreatePinnedToCore(motion_task, "motion", 4096, NULL, 7, NULL, 0);
    return ESP_OK;
}

void motion_get(motion_sample_t *out)
{
    if (!s_lock) {
        memset(out, 0, sizeof(*out));
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_sample;
    xSemaphoreGive(s_lock);
}

void activity_set_profile(uint16_t goal, uint16_t height_cm, uint16_t weight_kg)
{
    s_goal = goal ? goal : 8000;
    s_height = height_cm ? height_cm : 170;
    s_weight = weight_kg ? weight_kg : 65;
}

void activity_get(activity_t *out)
{
    check_new_day();
    out->steps_today = s_act.steps;
    out->goal = s_goal;
    out->cadence_spm = s_cadence;
    /* Stride is about 41.5 % of body height. */
    out->distance_m = (uint32_t)((float)s_act.steps * (float)s_height * 0.415f / 100.0f);
    /* Walking burns roughly 0.57 kcal per kg per km. */
    out->kcal = (uint32_t)((float)s_weight * 0.57f * (float)out->distance_m / 1000.0f);
    out->active_min = s_act.active_min;
    memcpy(out->history, s_act.history, sizeof(out->history));
    time_t now = time(NULL);
    out->minutes_still = (s_act.last_step_utc > 0 && now > s_act.last_step_utc)
                         ? (uint32_t)((now - s_act.last_step_utc) / 60) : 0;
}

void motion_prepare_deep_sleep(bool wake_on_motion)
{
    activity_save();
    mpu_configure_sleep(wake_on_motion, WAKE_THR[s_raise_sens]);
}

bool motion_woke_by_raise(void)
{
    /* Called right after boot. The sensor is still in cycle mode; read one
     * sample to see where the screen points. */
    uint8_t b[6];
    if (mpu_read(MPU_ACCEL_XOUT_H, b, 6) != ESP_OK) {
        return true;                     /* unsure: show the screen */
    }
    float v[3];
    for (int i = 0; i < 3; i++) {
        v[i] = (int16_t)((b[2 * i] << 8) | b[2 * i + 1]) / 8192.0f;
    }
    return v[MOTION_FACE_AXIS] * MOTION_FACE_SIGN > 0.55f;
}
