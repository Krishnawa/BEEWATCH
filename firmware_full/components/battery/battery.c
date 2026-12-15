/*
 * =============================================================================
 *  battery.c
 * =============================================================================
 *  ADC = Analog to Digital Converter: turns a voltage (0-3.1 V with 12 dB
 *  attenuation) into a number. Every chip is slightly different, so ESP-IDF
 *  ships a "calibration" that uses factory data burned into the chip
 *  (eFuse) to convert the raw number into accurate millivolts.
 * =============================================================================
 */
#include "battery.h"
#include "board_pins.h"
#include "settings.h"

#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_attr.h"

static const char *TAG = "battery";

#define MEASURE_EVERY_MS  30000
#define HISTORY_EVERY_S   600           /* one graph point per 10 minutes */

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t         s_cali;
static adc_channel_t             s_chan;
static adc_unit_t                s_unit;
static SemaphoreHandle_t         s_lock;
static battery_event_cb_t        s_cb;
static battery_state_t           s_state = { .hours_left = -1 };

typedef struct {
    uint32_t magic;
    uint16_t head, count;
    battery_point_t pts[BATTERY_HISTORY];
    uint8_t  low_sent;
} battery_store_t;
#define BAT_MAGIC 0xBA77E201
static RTC_DATA_ATTR battery_store_t s_hist;
static uint32_t s_last_saved_utc;

uint8_t battery_percent_from_mv(uint16_t mv)
{
    static const uint16_t V[] = { 3300, 3500, 3600, 3700, 3750, 3800, 3850, 3920, 4000, 4080, 4180 };
    static const uint8_t  P[] = { 0,    5,    10,   20,   30,   40,   50,   60,   70,   85,   100  };
    if (mv <= V[0]) {
        return 0;
    }
    for (int i = 1; i < 11; i++) {
        if (mv <= V[i]) {
            return (uint8_t)(P[i - 1] + (mv - V[i - 1]) * (P[i] - P[i - 1]) / (V[i] - V[i - 1]));
        }
    }
    return 100;
}

static uint16_t read_mv(void)
{
    gpio_set_level(BOARD_BAT_SENSE_EN, 1);     /* connect the divider */
    vTaskDelay(pdMS_TO_TICKS(3));              /* let it settle       */
    int sum = 0, n = 0;
    for (int i = 0; i < 16; i++) {
        int raw, mv;
        if (adc_oneshot_read(s_adc, s_chan, &raw) == ESP_OK) {
            if (s_cali && adc_cali_raw_to_voltage(s_cali, raw, &mv) == ESP_OK) {
                sum += mv;
            } else {
                sum += raw * 3100 / 4095;      /* uncalibrated guess */
            }
            n++;
        }
    }
    gpio_set_level(BOARD_BAT_SENSE_EN, 0);     /* disconnect: saves power */
    return n ? (uint16_t)(sum / n * BOARD_BAT_DIVIDER) : 0;
}

static void add_history_point(void)
{
    uint32_t now = (uint32_t)time(NULL);
    if (s_hist.count > 0) {
        int last = (s_hist.head + BATTERY_HISTORY - 1) % BATTERY_HISTORY;
        if (now - s_hist.pts[last].utc < HISTORY_EVERY_S && now >= s_hist.pts[last].utc) {
            return;
        }
    }
    s_hist.pts[s_hist.head] = (battery_point_t){
        .utc = now, .mv = s_state.mv, .percent = s_state.percent, .charging = s_state.charging,
    };
    s_hist.head = (s_hist.head + 1) % BATTERY_HISTORY;
    if (s_hist.count < BATTERY_HISTORY) {
        s_hist.count++;
    }
    if (now - s_last_saved_utc >= 3600) {
        battery_save();
        s_last_saved_utc = now;
    }
}

/* Drain rate: compare now with the oldest point of the current discharge
 * (at least 1 hour back). */
static void estimate(void)
{
    s_state.hours_left = -1;
    s_state.drain_pct_h = 0;
    if (s_state.charging || s_hist.count < 3) {
        return;
    }
    int idx = (s_hist.head + BATTERY_HISTORY - 1) % BATTERY_HISTORY;
    const battery_point_t *newest = &s_hist.pts[idx];
    const battery_point_t *oldest = newest;
    for (int i = 1; i < s_hist.count; i++) {
        const battery_point_t *p = &s_hist.pts[(idx + BATTERY_HISTORY - i) % BATTERY_HISTORY];
        if (p->charging) {
            break;
        }
        oldest = p;
    }
    float hours = (float)(newest->utc - oldest->utc) / 3600.0f;
    if (hours < 1.0f || oldest->percent <= newest->percent) {
        return;
    }
    s_state.drain_pct_h = (float)(oldest->percent - newest->percent) / hours;
    s_state.hours_left = (int16_t)((float)s_state.percent / s_state.drain_pct_h);
}

void battery_measure_now(void)
{
    uint16_t mv = read_mv();
    bool chg = gpio_get_level(BOARD_CHG_STAT) == 0;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool was_chg = s_state.charging;
    /* Smooth a little so the number does not jump around. */
    s_state.mv = (s_state.mv == 0) ? mv : (uint16_t)((s_state.mv * 3 + mv) / 4);
    s_state.percent = battery_percent_from_mv(s_state.mv);
    s_state.charging = chg;
    add_history_point();
    estimate();
    uint8_t pct = s_state.percent;
    xSemaphoreGive(s_lock);

    if (chg && !was_chg) {
        if (s_cb) s_cb(BATTERY_EVT_CHARGING);
        s_hist.low_sent = 0;
    } else if (!chg && was_chg) {
        if (s_cb) s_cb(BATTERY_EVT_CHARGE_DONE);
    }
    if (!chg && pct <= 3 && s_state.mv > 2500) {
        if (s_cb) s_cb(BATTERY_EVT_CRITICAL);
    } else if (!chg && pct < 10 && !s_hist.low_sent) {
        s_hist.low_sent = 1;
        if (s_cb) s_cb(BATTERY_EVT_LOW);
    }
}

static void battery_task(void *arg)
{
    (void)arg;
    while (true) {
        battery_measure_now();
        /* Check the charger pin more often than the voltage. */
        for (int i = 0; i < MEASURE_EVERY_MS / 2000; i++) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            bool chg = gpio_get_level(BOARD_CHG_STAT) == 0;
            if (chg != s_state.charging) {
                break;
            }
        }
    }
}

esp_err_t battery_init(battery_event_cb_t cb)
{
    s_cb = cb;
    s_lock = xSemaphoreCreateMutex();

    if (s_hist.magic != BAT_MAGIC) {
        if (storage_load_blob("bathist", &s_hist, sizeof(s_hist)) != ESP_OK || s_hist.magic != BAT_MAGIC) {
            memset(&s_hist, 0, sizeof(s_hist));
            s_hist.magic = BAT_MAGIC;
        }
    }

    gpio_hold_dis(BOARD_BAT_SENSE_EN);      /* power.c held it low in deep sleep */
    gpio_config_t en = { .pin_bit_mask = 1ULL << BOARD_BAT_SENSE_EN, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&en);
    gpio_set_level(BOARD_BAT_SENSE_EN, 0);
    gpio_config_t st = {
        .pin_bit_mask = 1ULL << BOARD_CHG_STAT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&st);

    esp_err_t err = adc_oneshot_io_to_channel(BOARD_BAT_SENSE, &s_unit, &s_chan);
    if (err != ESP_OK) {
        return err;
    }
    adc_oneshot_unit_init_cfg_t ucfg = { .unit_id = s_unit };
    err = adc_oneshot_new_unit(&ucfg, &s_adc);
    if (err != ESP_OK) {
        return err;
    }
    adc_oneshot_chan_cfg_t ccfg = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    adc_oneshot_config_channel(s_adc, s_chan, &ccfg);

    adc_cali_curve_fitting_config_t cal = {
        .unit_id = s_unit, .chan = s_chan, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cal, &s_cali) != ESP_OK) {
        ESP_LOGW(TAG, "no ADC calibration data in eFuse; readings less accurate");
        s_cali = NULL;
    }

    battery_measure_now();
    ESP_LOGI(TAG, "battery %u mV (%u %%)%s", s_state.mv, s_state.percent,
             s_state.charging ? ", charging" : "");
    xTaskCreate(battery_task, "battery", 3072, NULL, 3, NULL);
    return ESP_OK;
}

void battery_get(battery_state_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_state;
    xSemaphoreGive(s_lock);
}

int battery_history(battery_point_t *out, int max)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_hist.count < max ? s_hist.count : max;
    int start = (s_hist.head + BATTERY_HISTORY - n) % BATTERY_HISTORY;
    for (int i = 0; i < n; i++) {
        out[i] = s_hist.pts[(start + i) % BATTERY_HISTORY];
    }
    xSemaphoreGive(s_lock);
    return n;
}

void battery_save(void)
{
    storage_save_blob("bathist", &s_hist, sizeof(s_hist));
}
