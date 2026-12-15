/*
 * =============================================================================
 *  gnss.c  -  RYS8830 power, commands, PPS and clock sync
 * =============================================================================
 *
 *  The GNSS task
 *  -------------
 *  One FreeRTOS task owns the UART. In a loop it:
 *    1. reads bytes and cuts them into lines,
 *    2. hands "$..." lines to the NMEA parser and "[XXX] ..." lines to the
 *       command queue (they are answers to our commands),
 *    3. sends the next queued command once the previous one was answered,
 *    4. switches the module on/off when the set of "users" changes.
 *
 *  Start-up sequence (each command waits for its "[XXX] Done" answer):
 *      @GSTP            go to Idle; @GNS and @BSSL are only accepted in Idle
 *      @GTIM ...        tell it the UTC time (if our clock is trustworthy)
 *      @GPOS ...        and roughly where we are (last fix): faster start
 *      @GNS 0x8F        use GPS + GLONASS + SBAS + QZSS + Galileo
 *      @BSSL 0x2D       send GGA + GSA + GSV + RMC sentences
 *      @GPPS 1          1 pulse per second on the PPS pin
 *      @GSR             hot start (falls back to warm/cold if needed)
 *  Power-off sequence:
 *      @GSTP, @BUP      stop, save ephemeris/position to the module's flash,
 *                       then cut its power with GPIO5.
 *
 *  Clock sync with PPS
 *  -------------------
 *  The PPS pin rises exactly at the start of each UTC second. Our interrupt
 *  stores esp_timer_get_time() (microseconds since boot) at that instant.
 *  When the RMC sentence for that second arrives (~100-300 ms later) we
 *  know: "the second T began X microseconds ago", so the clock is set to
 *  T + X. That is accurate to well under a millisecond.
 * =============================================================================
 */
#include "gnss.h"
#include "nmea.h"
#include "gnss_sim.h"
#include "board_pins.h"
#include "timekeeper.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_pm.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_attr.h"

static const char *TAG = "gnss";

#define GNSS_UART       UART_NUM_1
#define RX_BUF          4096
#define CMD_TIMEOUT_US  (1500 * 1000)
#define BOOT_WAIT_US    (1000 * 1000)
#define SYNC_EVERY_S    600            /* re-sync the clock every 10 minutes */
#define QUEUE_MAX       12

static SemaphoreHandle_t s_lock;
static gnss_state_t      s_st;          /* protected by s_lock */
static gnss_event_cb_t   s_cb;
static esp_pm_lock_handle_t s_pm;
static volatile uint8_t  s_users;
static volatile int64_t  s_pps_us;      /* time of the last PPS edge */
static volatile uint32_t s_pps_count;

/* Hint for a faster start, kept through deep sleep. */
static RTC_DATA_ATTR double s_hint_lat, s_hint_lon;
static RTC_DATA_ATTR float  s_hint_alt;
static RTC_DATA_ATTR bool   s_hint_ok;

/* Command queue (only touched by the GNSS task, except raw commands). */
static char     s_q[QUEUE_MAX][40];
static int      s_q_len, s_q_pos;
static bool     s_waiting;
static int64_t  s_sent_us, s_send_after_us;
static bool     s_off_when_done;
static char     s_raw[40];
static volatile bool s_raw_pending;
static volatile bool s_sim;             /* GPS demo mode */

static void IRAM_ATTR pps_isr(void *arg)
{
    (void)arg;
    s_pps_us = esp_timer_get_time();
    s_pps_count++;
}

static void emit(gnss_event_t e)
{
    if (s_cb) {
        s_cb(e);
    }
}

static void queue_cmd(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void queue_cmd(const char *fmt, ...)
{
    if (s_q_len >= QUEUE_MAX) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_q[s_q_len++], sizeof(s_q[0]), fmt, ap);
    va_end(ap);
}

static void power_on(void)
{
    ESP_LOGI(TAG, "power ON");
    esp_pm_lock_acquire(s_pm);                 /* UART needs the chip awake */
    gpio_set_level(BOARD_GPS_RST, 1);          /* run (not reset)           */
    gpio_set_level(BOARD_GPS_EN, 1);           /* power switch Q8 on        */
    uart_flush_input(GNSS_UART);

    s_q_len = s_q_pos = 0;
    s_waiting = false;
    s_off_when_done = false;
    queue_cmd("@GSTP");
    if (timekeeper_is_valid()) {
        time_t now = time(NULL) + 1;
        struct tm u;
        gmtime_r(&now, &u);
        queue_cmd("@GTIM %d %d %d %d %d %d", u.tm_year + 1900, u.tm_mon + 1, u.tm_mday,
                  u.tm_hour, u.tm_min, u.tm_sec);
    }
    if (s_hint_ok) {
        queue_cmd("@GPOS %ld %ld %ld", (long)(s_hint_lat * 1e6), (long)(s_hint_lon * 1e6),
                  (long)(s_hint_alt * 10));
    }
    queue_cmd("@GNS 0x8F");
    queue_cmd("@BSSL 0x2D");
    queue_cmd("@GPPS 1");
    queue_cmd("@GSR");
    s_send_after_us = esp_timer_get_time() + BOOT_WAIT_US;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint8_t users = s_st.users;
    memset(&s_st, 0, sizeof(s_st));
    s_st.users = users;
    s_st.status = GNSS_STARTING;
    s_st.ttff_s = -1;
    xSemaphoreGive(s_lock);
    emit(GNSS_EVT_POWER);
}

static void begin_power_off(void)
{
    ESP_LOGI(TAG, "power OFF (saving backup data first)");
    s_q_len = s_q_pos = 0;
    s_waiting = false;
    queue_cmd("@GSTP");
    queue_cmd("@BUP");
    s_off_when_done = true;
    s_send_after_us = 0;
}

static void finish_power_off(void)
{
    gpio_set_level(BOARD_GPS_EN, 0);
    s_off_when_done = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool had_fix = s_st.status >= GNSS_FIX_2D;
    s_st.status = GNSS_OFF;
    s_st.nsats = 0;
    s_st.sats_used = 0;
    s_st.sats_in_view = 0;
    xSemaphoreGive(s_lock);
    esp_pm_lock_release(s_pm);
    if (had_fix) {
        emit(GNSS_EVT_FIX_LOST);
    }
    emit(GNSS_EVT_POWER);
}

static void sim_stop_state(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool had_fix = s_st.status >= GNSS_FIX_2D;
    s_st.status = GNSS_OFF;
    s_st.simulated = false;
    s_st.nsats = s_st.sats_used = s_st.sats_in_view = 0;
    s_st.speed_kmh = 0;
    xSemaphoreGive(s_lock);
    if (had_fix) emit(GNSS_EVT_FIX_LOST);
    emit(GNSS_EVT_POWER);
}

static void handle_reply(const char *line)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strlcpy(s_st.last_reply, line, sizeof(s_st.last_reply));
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "<< %s", line);
    /* "[GNS] Done" answers "@GNS ...": compare the 3 letters. */
    if (s_waiting && s_q_pos < s_q_len && strncmp(line + 1, s_q[s_q_pos] + 1, 3) == 0) {
        s_waiting = false;
        s_q_pos++;
        s_send_after_us = esp_timer_get_time() + 30 * 1000;
    }
}

static void handle_nmea(char *line)
{
    static time_t last_sync;
    nmea_result_t r;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    gnss_status_t before = s_st.status;
    bool ok = nmea_parse(line, &s_st, &r);
    if (ok && r.was_rmc) {
        if (s_st.status == GNSS_STARTING) {
            s_st.status = GNSS_SEARCHING;      /* sentences flowing = running */
        }
        if (r.fix_valid && s_st.status < GNSS_FIX_2D) {
            s_st.status = GNSS_FIX_2D;          /* GSA will refine to 3D */
        } else if (!r.fix_valid && s_st.status >= GNSS_FIX_2D) {
            s_st.status = GNSS_SEARCHING;
        }
        if (r.fix_valid) {
            s_st.fix_utc = r.have_utc ? r.utc : time(NULL);
            if (s_st.ttff_s < 0) {
                s_st.ttff_s = (int32_t)s_st.on_seconds;
            }
            s_hint_lat = s_st.lat;
            s_hint_lon = s_st.lon;
            s_hint_alt = s_st.alt_m;
            s_hint_ok  = true;
        }
    }
    gnss_status_t after = s_st.status;
    xSemaphoreGive(s_lock);

    if (before < GNSS_FIX_2D && after >= GNSS_FIX_2D) {
        ESP_LOGI(TAG, "FIX acquired");
        emit(GNSS_EVT_FIX);
    } else if (before >= GNSS_FIX_2D && after < GNSS_FIX_2D) {
        ESP_LOGI(TAG, "fix lost");
        emit(GNSS_EVT_FIX_LOST);
    }

    /* Clock sync (only with a valid fix: then the module's time is real). */
    if (ok && r.have_utc && r.fix_valid && (last_sync == 0 || r.utc - last_sync >= SYNC_EVERY_S)) {
        int64_t since_pps = esp_timer_get_time() - s_pps_us;
        uint32_t usec;
        if (s_pps_us != 0 && since_pps >= 0 && since_pps < 950000) {
            usec = (uint32_t)since_pps;      /* PPS: precise */
        } else {
            usec = 150000;                   /* no PPS: typical sentence delay */
        }
        timekeeper_set_utc(r.utc, usec, TIME_SRC_GNSS);
        last_sync = r.utc;
        emit(GNSS_EVT_TIME_SYNCED);
    }
}

static void gnss_task(void *arg)
{
    (void)arg;
    static char line[160];
    size_t len = 0;
    uint8_t buf[128];
    bool powered = false;
    int64_t last_second = esp_timer_get_time();

    bool sim_running = false;
    uint32_t sim_t = 0;

    while (true) {
        /* --- GPS demo: pretend data, real receiver stays off --- */
        if (s_sim && !powered) {
            bool want_sim = s_users != 0;
            if (want_sim && !sim_running) {
                gnss_sim_start(s_hint_lat, s_hint_lon, s_hint_alt, s_hint_ok);
                sim_running = true;
                sim_t = 0;
                xSemaphoreTake(s_lock, portMAX_DELAY);
                s_st.on_seconds = 0;
                s_st.ttff_s = -1;
                xSemaphoreGive(s_lock);
                emit(GNSS_EVT_POWER);
            }
            if (!want_sim && sim_running) {
                sim_running = false;
                sim_stop_state();
            }
            if (sim_running) {
                xSemaphoreTake(s_lock, portMAX_DELAY);
                gnss_status_t before = s_st.status;
                gnss_sim_step(&s_st, sim_t);
                s_st.on_seconds = sim_t++;
                gnss_status_t after = s_st.status;
                xSemaphoreGive(s_lock);
                if (before < GNSS_FIX_2D && after >= GNSS_FIX_2D) emit(GNSS_EVT_FIX);
            }
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (sim_running) {                     /* demo switched off */
            sim_running = false;
            sim_stop_state();
        }

        /* --- power decisions --- */
        bool want = s_users != 0 && !s_sim;   /* demo on: real one powers off */
        if (want && !powered && !s_off_when_done) {
            power_on();
            powered = true;
        } else if (!want && powered && !s_off_when_done) {
            begin_power_off();
        }

        if (!powered) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        /* --- receive --- */
        int n = uart_read_bytes(GNSS_UART, buf, sizeof(buf), pdMS_TO_TICKS(40));
        for (int i = 0; i < n; i++) {
            char c = (char)buf[i];
            if (c == '\r') {
                continue;
            }
            if (c == '\n') {
                line[len] = '\0';
                if (len > 0) {
                    if (line[0] == '$') {
                        handle_nmea(line);
                    } else if (line[0] == '[') {
                        handle_reply(line);
                    } else {
                        ESP_LOGI(TAG, "<< %s", line);   /* e.g. @VER answer */
                    }
                }
                len = 0;
            } else if (len < sizeof(line) - 1) {
                line[len++] = c;
            } else {
                len = 0;                                /* garbage: drop */
            }
        }

        int64_t now = esp_timer_get_time();

        /* --- raw command from the phone / debugging --- */
        if (s_raw_pending && !s_waiting && s_q_pos >= s_q_len) {
            s_q_len = s_q_pos = 0;
            queue_cmd("%s", s_raw);
            s_raw_pending = false;
        }

        /* --- send the next command --- */
        if (s_q_pos < s_q_len && !s_waiting && now >= s_send_after_us) {
            ESP_LOGI(TAG, ">> %s", s_q[s_q_pos]);
            uart_write_bytes(GNSS_UART, s_q[s_q_pos], strlen(s_q[s_q_pos]));
            uart_write_bytes(GNSS_UART, "\r\n", 2);
            s_waiting = true;
            s_sent_us = now;
        }
        if (s_waiting && now - s_sent_us > CMD_TIMEOUT_US) {
            ESP_LOGW(TAG, "no answer to %s", s_q[s_q_pos]);
            s_waiting = false;
            s_q_pos++;
        }
        if (s_off_when_done && s_q_pos >= s_q_len && !s_waiting) {
            finish_power_off();
            powered = false;
        }

        /* --- once a second: counters --- */
        if (now - last_second >= 1000000) {
            last_second += 1000000;
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_st.on_seconds++;
            s_st.pps_count = s_pps_count;
            xSemaphoreGive(s_lock);
        }
    }
}

esp_err_t gnss_init(gnss_event_cb_t cb)
{
    s_cb = cb;
    s_lock = xSemaphoreCreateMutex();
    s_st.status = GNSS_OFF;
    s_st.ttff_s = -1;

    /* Power and reset pins: start with the module OFF. */
    const gpio_config_t out = {
        .pin_bit_mask = (1ULL << BOARD_GPS_EN) | (1ULL << BOARD_GPS_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&out), TAG, "gpio out");
    gpio_set_level(BOARD_GPS_EN, 0);
    gpio_set_level(BOARD_GPS_RST, 1);

    /* PPS input with a rising-edge interrupt. */
    const gpio_config_t pps = {
        .pin_bit_mask = 1ULL << BOARD_GPS_PPS,
        .mode = GPIO_MODE_INPUT,
        .intr_type = GPIO_INTR_POSEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&pps), TAG, "gpio pps");
    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {   /* already installed = fine */
        return err;
    }
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(BOARD_GPS_PPS, pps_isr, NULL), TAG, "pps isr");

    /* UART1 at 115200 8N1. */
    const uart_config_t uc = {
        .baud_rate = BOARD_GPS_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_driver_install(GNSS_UART, RX_BUF, 0, 0, NULL, 0), TAG, "uart");
    ESP_RETURN_ON_ERROR(uart_param_config(GNSS_UART, &uc), TAG, "uart cfg");
    ESP_RETURN_ON_ERROR(uart_set_pin(GNSS_UART, BOARD_GPS_TX, BOARD_GPS_RX,
                                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE), TAG, "uart pins");

    ESP_RETURN_ON_ERROR(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "gnss", &s_pm), TAG, "pm");
    BaseType_t ok = xTaskCreatePinnedToCore(gnss_task, "gnss", 4096, NULL, 6, NULL, 0);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ESP_LOGI(TAG, "GNSS ready (off until requested)");
    return ESP_OK;
}

void gnss_request(gnss_user_t user, bool on)
{
    uint8_t u = s_users;
    u = on ? (uint8_t)(u | user) : (uint8_t)(u & ~user);
    s_users = u;
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_st.users = u;
        xSemaphoreGive(s_lock);
    }
}

void gnss_set_simulation(bool on)
{
    s_sim = on;
    ESP_LOGI(TAG, "GPS demo %s", on ? "ON" : "off");
}

bool gnss_is_simulation(void) { return s_sim; }

void gnss_get(gnss_state_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_st;
    xSemaphoreGive(s_lock);
}

bool gnss_has_fix(void)
{
    return s_st.status >= GNSS_FIX_2D;     /* single byte read: no lock needed */
}

void gnss_send_raw(const char *cmd)
{
    strlcpy(s_raw, cmd, sizeof(s_raw));
    s_raw_pending = true;
}

void gnss_set_hint_position(double lat, double lon, float alt_m)
{
    s_hint_lat = lat;
    s_hint_lon = lon;
    s_hint_alt = alt_m;
    s_hint_ok  = true;
}

const char *gnss_system_name(gnss_system_t s)
{
    static const char *names[] = { "GPS", "GLONASS", "Galileo", "BeiDou", "QZSS", "SBAS" };
    return (s < GNSS_SYS_COUNT) ? names[s] : "?";
}

const char *gnss_status_name(gnss_status_t s)
{
    switch (s) {
    case GNSS_OFF:       return "OFF";
    case GNSS_STARTING:  return "STARTING";
    case GNSS_SEARCHING: return "SEARCHING";
    case GNSS_FIX_2D:    return "2D FIX";
    case GNSS_FIX_3D:    return "3D FIX";
    }
    return "?";
}
