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
static bool cal_active(void);                  /* a saved raise calibration exists */
static uint8_t s_raise_sens = 1;               /* 0 low, 1 normal, 2 high */
static volatile bool s_active = true;          /* false in Low power mode */
static bool    s_sensor_asleep;
static uint8_t s_rot;                          /* screen quarter turns    */

/* thresholds per sensitivity: face-up now, face-up before, deep-sleep MOT_THR */
static const float   RAISE_UP[3]   = { 0.78f, 0.65f, 0.52f };
static const float   RAISE_FROM[3] = { 0.15f, 0.25f, 0.38f };
static const uint8_t WAKE_THR[3]   = { 20, 12, 7 };

void motion_set_raise_sensitivity(uint8_t level) { s_raise_sens = level > 2 ? 2 : level; }
void motion_set_rotation(uint8_t q)              { s_rot = q & 3; }
void motion_set_active(bool on)                  { s_active = on; }
bool motion_is_active(void)                      { return s_active; }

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
    if (!cal_active() &&
        m->face_up > RAISE_UP[s_raise_sens] && min_face < RAISE_FROM[s_raise_sens] && fabsf(mag - 1.0f) < 0.35f &&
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


/* ---- Raise-to-wake calibration (see motion.h) ------------------------------
 * Everything here uses the RAW sensor axes (before the screen rotation), so
 * changing the rotation later does not spoil a calibration.
 * g = gravity direction (unit vector, gently low-passed). "Closeness" to the
 * look pose = dot(g, look) = cosine of the angle between them.
 */
#define CAL_MAGIC   0xCA11B0A7u
#define RH          100                        /* 2 s of history at 50 Hz */

typedef struct {
    uint32_t magic;
    float    rest[3], look[3];
    float    look_cos;          /* "looking" when dot(g, look) > this     */
    float    from_cos;          /* ... and it was below this just before  */
    uint16_t window_ms;         /* how far back "just before" reaches     */
    uint16_t pad;
} raise_cal_t;

static raise_cal_t s_cal;                      /* saved calibration        */
static volatile raise_cal_step_t s_cal_step;
static float    s_g[3] = { 0, 0, 1 };          /* smoothed gravity (raw axes) */
static float    s_avg[3] = { 0, 0, 1 };        /* slower average for captures */
static float    s_close;                       /* dot(g, look) right now  */
static float    s_rh[RH];                      /* history of closeness    */
static int      s_rh_i;
static int      s_hold;                        /* samples in the look pose */
/* practice bookkeeping */
static uint8_t  s_prac_n;
static bool     s_prac_armed;
static int64_t  s_prac_left_ms, s_cal_t0;
static float    s_prac_start_max, s_prac_arrive_min, s_prac_sum[3];
static uint32_t s_prac_dur_max;

static bool cal_active(void) { return s_cal.magic == CAL_MAGIC; }

static void norm3(float *v)
{
    float m = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (m > 1e-3f) { v[0] /= m; v[1] /= m; v[2] /= m; }
}

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* Thresholds after the sensitivity setting is applied. */
static float cal_look_cos(void)
{
    static const float adj[3] = { +0.03f, 0.0f, -0.05f };
    float v = s_cal.look_cos + adj[s_raise_sens];
    return v > 0.98f ? 0.98f : v;
}
static float cal_from_cos(void)
{
    static const float adj[3] = { -0.08f, 0.0f, +0.10f };
    return s_cal.from_cos + adj[s_raise_sens];
}

void motion_cal_start(void)
{
    s_cal_step = CAL_REST;
    s_cal_t0 = esp_timer_get_time() / 1000;
    ESP_LOGI(TAG, "raise calibration: REST");
}

void motion_cal_cancel(void) { s_cal_step = CAL_IDLE; }

void motion_cal_clear(void)
{
    memset(&s_cal, 0, sizeof(s_cal));
    storage_save_blob("raisecal", &s_cal, sizeof(s_cal));
}

void motion_cal_capture(void)
{
    if (s_cal_step == CAL_REST) {
        memcpy(s_cal.rest, s_avg, sizeof(s_avg));
        norm3(s_cal.rest);
        s_cal_step = CAL_LOOK;
        ESP_LOGI(TAG, "rest = %.2f %.2f %.2f", s_cal.rest[0], s_cal.rest[1], s_cal.rest[2]);
    } else if (s_cal_step == CAL_LOOK) {
        float look[3] = { s_avg[0], s_avg[1], s_avg[2] };
        norm3(look);
        if (dot3(look, s_cal.rest) > 0.9f) {
            ESP_LOGW(TAG, "look pose is the same as rest: raise your wrist more");
            return;                              /* stay in LOOK */
        }
        memcpy(s_cal.look, look, sizeof(look));
        s_prac_n = 0;
        s_prac_armed = false;
        s_prac_start_max = -1.0f;
        s_prac_arrive_min = 1.0f;
        s_prac_dur_max = 0;
        memcpy(s_prac_sum, look, sizeof(look));
        s_cal_t0 = esp_timer_get_time() / 1000;
        s_cal_step = CAL_PRACTICE;
        ESP_LOGI(TAG, "look = %.2f %.2f %.2f, now practise", look[0], look[1], look[2]);
    }
}

void motion_cal_status(raise_cal_status_t *out)
{
    out->step = s_cal_step;
    out->practice_done = s_prac_n;
    float c = (s_close - 0.3f) / 0.65f;
    out->closeness = c < 0 ? 0 : c > 1 ? 1 : c;
    out->calibrated = s_cal.magic == CAL_MAGIC;
}

static void cal_finish(void)
{
    norm3(s_prac_sum);
    memcpy(s_cal.look, s_prac_sum, sizeof(s_prac_sum));
    /* accept a little more than the widest arrival we saw */
    float lc = s_prac_arrive_min - 0.06f;
    s_cal.look_cos = lc < 0.75f ? 0.75f : lc > 0.94f ? 0.94f : lc;
    /* you always came from at least this far away: demand most of it */
    float fc = s_prac_start_max + 0.12f;
    s_cal.from_cos = fc < 0.30f ? 0.30f : fc > 0.80f ? 0.80f : fc;
    uint32_t w = s_prac_dur_max * 3 / 2;
    s_cal.window_ms = (uint16_t)(w < 600 ? 600 : w > 2000 ? 2000 : w);
    s_cal.magic = CAL_MAGIC;
    storage_save_blob("raisecal", &s_cal, sizeof(s_cal));
    s_cal_step = CAL_DONE;
    ESP_LOGI(TAG, "raise calibrated: look_cos %.2f from_cos %.2f window %u ms",
             s_cal.look_cos, s_cal.from_cos, s_cal.window_ms);
    emit(MOTION_EVT_CAL_DONE);
}

/* Runs at 50 Hz with the raw sample. Returns true if a calibrated raise
 * was detected. */
static bool raise_update(float rx, float ry, float rz, float mag, int64_t now_ms)
{
    const float a = 0.30f, b = 0.08f;
    float v[3] = { rx, ry, rz };
    norm3(v);
    for (int i = 0; i < 3; i++) {
        s_g[i] += a * (v[i] - s_g[i]);
        s_avg[i] += b * (v[i] - s_avg[i]);
    }
    float g[3] = { s_g[0], s_g[1], s_g[2] };
    norm3(g);

    bool have = s_cal.magic == CAL_MAGIC || s_cal_step == CAL_PRACTICE;
    s_close = have ? dot3(g, s_cal.look) : 0.0f;
    s_rh[s_rh_i] = s_close;
    s_rh_i = (s_rh_i + 1) % RH;

    /* ---- practice: learn from three real raises ---- */
    if (s_cal_step == CAL_PRACTICE) {
        if (now_ms - s_cal_t0 > 90000) {
            s_cal_step = CAL_FAILED;
            emit(MOTION_EVT_CAL_FAILED);
            return false;
        }
        if (s_close < 0.65f) {                       /* away from the look pose */
            s_prac_armed = true;
            s_prac_left_ms = now_ms;                 /* last moment still "away" */
            s_hold = 0;
        } else if (s_prac_armed && s_close > 0.88f) {
            if (++s_hold >= 15) {                    /* held 0.3 s: arrived */
                /* how far away was the arm in the second before? */
                float far = 1.0f;
                for (int i = 0; i < 50; i++) {
                    float c = s_rh[(s_rh_i - 1 - i + RH) % RH];
                    if (c < far) far = c;
                }
                if (far > s_prac_start_max) s_prac_start_max = far;
                if (s_close < s_prac_arrive_min) s_prac_arrive_min = s_close;
                uint32_t dur = (uint32_t)(now_ms - s_prac_left_ms) + 300;
                if (dur > s_prac_dur_max) s_prac_dur_max = dur;
                for (int i = 0; i < 3; i++) s_prac_sum[i] += g[i];
                s_prac_n++;
                s_prac_armed = false;
                s_hold = 0;
                ESP_LOGI(TAG, "practice raise %u: from %.2f, arrive %.2f, %lu ms",
                         s_prac_n, far, s_close, (unsigned long)dur);
                emit(MOTION_EVT_CAL_PROGRESS);
                if (s_prac_n >= CAL_PRACTICE_COUNT) {
                    cal_finish();
                }
            }
        } else {
            s_hold = 0;
        }
        return false;
    }

    /* ---- normal use: the calibrated detector ---- */
    if (s_cal.magic != CAL_MAGIC || s_cal_step != CAL_IDLE) {
        return false;
    }
    if (s_close > cal_look_cos()) {
        s_hold++;
    } else {
        s_hold = 0;
    }
    if (s_hold == 6 && fabsf(mag - 1.0f) < 0.4f) {   /* in the pose for 0.12 s */
        int n = s_cal.window_ms / 20;
        if (n > RH - 8) n = RH - 8;
        float far = 1.0f;
        for (int i = 6; i < n + 6; i++) {
            float c = s_rh[(s_rh_i - 1 - i + RH) % RH];
            if (c < far) far = c;
        }
        if (far < cal_from_cos()) {
            return true;
        }
    }
    return false;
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
        if (!s_active) {
            /* Low power mode: sensor fully asleep (about 5 uA), no steps,
             * no gestures. Check again twice a second. */
            if (!s_sensor_asleep) {
                mpu_write(MPU_PWR_MGMT_1, 0x40);
                s_sensor_asleep = true;
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            wake = xTaskGetTickCount();
            continue;
        }
        if (s_sensor_asleep) {
            mpu_configure_active();
            s_sensor_asleep = false;
        }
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
        float rx = m.ax, ry = m.ay, rz = m.az;     /* raw axes for calibration */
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
        float mag = sqrtf(rx * rx + ry * ry + rz * rz);
        if (raise_update(rx, ry, rz, mag, now_ms) && now_ms - s_last_raise_ms > 1500) {
            s_last_raise_ms = now_ms;
            emit(MOTION_EVT_RAISE);
        }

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

    if (storage_load_blob("raisecal", &s_cal, sizeof(s_cal)) != ESP_OK || s_cal.magic != CAL_MAGIC) {
        memset(&s_cal, 0, sizeof(s_cal));
    } else {
        ESP_LOGI(TAG, "using the saved raise-to-wake calibration");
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
    if (!s_active) {
        wake_on_motion = false;          /* Low power: sensor stays off */
    }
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
    if (s_cal.magic != CAL_MAGIC) {
        storage_load_blob("raisecal", &s_cal, sizeof(s_cal));   /* not loaded yet at this point */
    }
    if (s_cal.magic == CAL_MAGIC) {
        norm3(v);
        return dot3(v, s_cal.look) > cal_look_cos() - 0.08f;
    }
    return v[MOTION_FACE_AXIS] * MOTION_FACE_SIGN > 0.55f;
}
