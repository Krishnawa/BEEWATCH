/*
 * =============================================================================
 *  ble.c  -  NimBLE GATT server for the BEEWATCH app
 * =============================================================================
 *
 *  Two tasks are involved:
 *   - the NimBLE "host" task (created by nimble_port_freertos_init) runs the
 *     Bluetooth protocol and calls our access callbacks when the phone reads
 *     or writes something. Those callbacks must return quickly.
 *   - our "ble_work" task does the slow things: building the STATUS JSON,
 *     streaming the location log, running commands. The access callback just
 *     drops commands into a queue for it.
 * =============================================================================
 */
#include "ble.h"
#include "ble_ota.h"
#include "settings.h"
#include "tracklog.h"
#include "gnss.h"
#include "timekeeper.h"
#include "battery.h"
#include "motion.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "ble";

/* ---- UUIDs ---------------------------------------------------------------
 *  be0e000X-8a3c-4f1e-9b6a-6d2f3c5a7e10, X = 1 service, 2 status, 3 command,
 *  4 log, 5 event, 6 ota, 7 sky, 8 config, 9 power. NimBLE wants the 16 bytes in reverse order.
 * ------------------------------------------------------------------------ */
#define BEE_UUID(x) BLE_UUID128_INIT(0x10, 0x7e, 0x5a, 0x3c, 0x2f, 0x6d, 0x6a, 0x9b, \
                                     0x1e, 0x4f, 0x3c, 0x8a, (x), 0x00, 0x0e, 0xbe)
static const ble_uuid128_t UUID_SVC    = BEE_UUID(0x01);
static const ble_uuid128_t UUID_STATUS = BEE_UUID(0x02);
static const ble_uuid128_t UUID_CMD    = BEE_UUID(0x03);
static const ble_uuid128_t UUID_LOG    = BEE_UUID(0x04);
static const ble_uuid128_t UUID_EVENT  = BEE_UUID(0x05);
static const ble_uuid128_t UUID_OTA    = BEE_UUID(0x06);
static const ble_uuid128_t UUID_SKY    = BEE_UUID(0x07);
static const ble_uuid128_t UUID_CFG    = BEE_UUID(0x08);
static const ble_uuid128_t UUID_PWR    = BEE_UUID(0x09);

static uint16_t h_status, h_log, h_event, h_sky, h_cfg, h_pwr;   /* attribute handles */

static ble_event_cb_t s_cb;
static QueueHandle_t  s_cmd_q;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static bool     s_sub_status, s_sub_log, s_sub_event, s_sub_sky, s_sub_cfg, s_sub_pwr;
static volatile bool s_pwr_req;     /* "POWER" asked: send history + usage */
static bool     s_want_adv, s_adv;
static uint8_t  s_own_addr_type;
static uint16_t s_mtu = 23;
static volatile bool s_status_dirty, s_cfg_dirty;

/* log download state (ble_work task) */
static bool     s_log_active;
static uint32_t s_log_next;

typedef struct { char text[96]; } cmd_t;

static void emit(ble_event_t e, const char *arg)
{
    if (s_cb) {
        s_cb(e, arg);
    }
}

/* ---- STATUS JSON --------------------------------------------------------- */
static int build_status(char *out, size_t len)
{
    battery_state_t b;
    battery_get(&b);
    gnss_state_t g;
    gnss_get(&g);
    activity_t a;
    activity_get(&a);
    settings_t *s = settings_get();
    const esp_app_desc_t *app = esp_app_get_description();
    /* 1.3.0: temperature of the motion-sensor chip inside the watch (NOT the
     * air: it is warmed by the wrist). -99 = sensor not answering. */
    motion_sample_t m;
    motion_get(&m);
    int chip_temp = m.ok ? (int)(m.temp_c + (m.temp_c >= 0 ? 0.5f : -0.5f)) : -99;
    return snprintf(out, len,
        "{\"t\":%lld,\"tz\":%d,\"bat\":%u,\"mv\":%u,\"chg\":%d,"
        "\"gps\":%d,\"lat\":%.6f,\"lon\":%.6f,\"alt\":%.0f,\"spd\":%.1f,"
        "\"sats\":%u,\"view\":%u,\"hdop\":%.1f,\"steps\":%lu,"
        "\"log\":%lu,\"trk\":%u,\"fw\":\"%s\",\"ota\":%d,\"crs\":%d,\"sim\":%d,\"tmp\":%d}",
        (long long)time(NULL), s->tz_offset_min, b.percent, b.mv, b.charging,
        (int)g.status, g.lat, g.lon, g.alt_m, g.speed_kmh,
        g.sats_used, g.sats_in_view, g.hdop, (unsigned long)a.steps_today,
        (unsigned long)tracklog_count(), s->track_interval_s, app->version,
        ble_ota_percent(), (int)g.course_deg, g.simulated ? 1 : 0, chip_temp);
}

/* ---- CONFIG JSON: every setting, keys as used by "SET key value" ----------- */
static int build_config(char *out, size_t len)
{
    settings_t *s = settings_get();
    return snprintf(out, len,
        "{\"bri\":%u,\"face\":%u,\"acc\":%u,\"tmo\":%u,\"dslp\":%u,\"tz\":%d,"
        "\"ble\":%u,\"raise\":%d,\"rsens\":%u,\"chime\":%d,\"mute\":%d,\"h24\":%d,"
        "\"gsync\":%d,\"goal\":%u,\"trk\":%u,\"hgt\":%u,\"wgt\":%u,\"vol\":%u,"
        "\"rot\":%u,\"sim\":%d,\"pwr\":%u,\"fps\":%d,\"eco\":%d,\"spi\":%d}",
        s->brightness, s->face, s->accent, s->screen_timeout_s, s->deep_sleep_s,
        s->tz_offset_min, s->ble_mode, s->raise_to_wake, s->raise_sens, s->hourly_chime,
        s->muted, s->time_24h, s->gps_daily_sync, s->step_goal, s->track_interval_s,
        s->height_cm, s->weight_kg, s->volume, s->rotation, gnss_is_simulation(), s->power_mode,
        s->fps_overlay, s->display_eco, s->spi_safe);
}

/* ---- SKY: [count][count x 7 bytes: sys, prn, elev, az lo, az hi, snr, used] */
#define SKY_MAX 34
static int build_sky(uint8_t *out)
{
    gnss_state_t g;
    gnss_get(&g);
    int n = g.nsats < SKY_MAX ? g.nsats : SKY_MAX;
    out[0] = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        const gnss_sat_t *s = &g.sats[i];
        uint8_t *p = out + 1 + i * 7;
        p[0] = s->sys;
        p[1] = s->prn;
        p[2] = (uint8_t)s->elev;
        p[3] = (uint8_t)(s->az & 0xFF);
        p[4] = (uint8_t)(s->az >> 8);
        p[5] = s->snr;
        p[6] = s->used ? 1 : 0;
    }
    return 1 + n * 7;
}

static int notify(uint16_t handle, const void *data, size_t len)
{
    if (s_conn == BLE_HS_CONN_HANDLE_NONE) {
        return BLE_HS_ENOTCONN;
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
    if (!om) {
        return BLE_HS_ENOMEM;
    }
    return ble_gatts_notify_custom(s_conn, handle, om);
}

void ble_send_event(const char *text)
{
    if (s_sub_event) {
        notify(h_event, text, strlen(text));
    }
}

void ble_status_changed(void) { s_status_dirty = true; }
void ble_config_changed(void) { s_cfg_dirty = true; }

/* ---- GATT access callbacks ---------------------------------------------- */
static int access_cb(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn;
    (void)attr;
    const ble_uuid_t *uuid = ctxt->chr->uuid;

    if (ble_uuid_cmp(uuid, &UUID_STATUS.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        char buf[300];
        int n = build_status(buf, sizeof(buf));
        return os_mbuf_append(ctxt->om, buf, (uint16_t)n) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ble_uuid_cmp(uuid, &UUID_CMD.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        cmd_t c = { 0 };
        uint16_t n = 0;
        ble_hs_mbuf_to_flat(ctxt->om, c.text, sizeof(c.text) - 1, &n);
        c.text[n] = '\0';
        xQueueSend(s_cmd_q, &c, 0);
        return 0;
    }
    if (ble_uuid_cmp(uuid, &UUID_OTA.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        static uint8_t chunk[512];
        uint16_t n = 0;
        ble_hs_mbuf_to_flat(ctxt->om, chunk, sizeof(chunk), &n);
        return ble_ota_write(chunk, n) == ESP_OK ? 0 : BLE_ATT_ERR_UNLIKELY;
    }
    if (ble_uuid_cmp(uuid, &UUID_CFG.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        char buf[320];
        int n = build_config(buf, sizeof(buf));
        return os_mbuf_append(ctxt->om, buf, (uint16_t)n) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        return 0;                       /* LOG / EVENT / SKY: notify only, empty read */
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def s_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &UUID_SVC.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            { .uuid = &UUID_STATUS.u, .access_cb = access_cb, .val_handle = &h_status,
              .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY },
            { .uuid = &UUID_CMD.u, .access_cb = access_cb,
              .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP },
            { .uuid = &UUID_LOG.u, .access_cb = access_cb, .val_handle = &h_log,
              .flags = BLE_GATT_CHR_F_NOTIFY },
            { .uuid = &UUID_EVENT.u, .access_cb = access_cb, .val_handle = &h_event,
              .flags = BLE_GATT_CHR_F_NOTIFY },
            { .uuid = &UUID_OTA.u, .access_cb = access_cb,
              .flags = BLE_GATT_CHR_F_WRITE },
            { .uuid = &UUID_SKY.u, .access_cb = access_cb, .val_handle = &h_sky,
              .flags = BLE_GATT_CHR_F_NOTIFY },
            { .uuid = &UUID_CFG.u, .access_cb = access_cb, .val_handle = &h_cfg,
              .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY },
            { .uuid = &UUID_PWR.u, .access_cb = access_cb, .val_handle = &h_pwr,
              .flags = BLE_GATT_CHR_F_NOTIFY },
            { 0 }
        },
    },
    { 0 }
};

/* ---- Advertising ---------------------------------------------------------- */
static int gap_event(struct ble_gap_event *ev, void *arg);

static void adv_start(void)
{
    if (s_adv || s_conn != BLE_HS_CONN_HANDLE_NONE || !s_want_adv) {
        return;
    }
    struct ble_hs_adv_fields f = { 0 };
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    const char *name = ble_svc_gap_device_name();
    f.name = (const uint8_t *)name;
    f.name_len = (uint8_t)strlen(name);
    f.name_is_complete = 1;
    ble_gap_adv_set_fields(&f);

    /* The 128-bit service UUID goes into the scan response (it does not
     * fit next to the name in the 31-byte advertisement). */
    struct ble_hs_adv_fields rsp = { 0 };
    rsp.uuids128 = (ble_uuid128_t *)&UUID_SVC;
    rsp.num_uuids128 = 1;
    rsp.uuids128_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&rsp);

    struct ble_gap_adv_params p = { 0 };
    p.conn_mode = BLE_GAP_CONN_MODE_UND;
    p.disc_mode = BLE_GAP_DISC_MODE_GEN;
    p.itvl_min = BLE_GAP_ADV_ITVL_MS(300);        /* gentle on the battery */
    p.itvl_max = BLE_GAP_ADV_ITVL_MS(500);
    int rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &p, gap_event, NULL);
    s_adv = (rc == 0);
    if (rc != 0) {
        ESP_LOGW(TAG, "advertising failed: %d", rc);
    }
}

static void adv_stop(void)
{
    if (s_adv) {
        ble_gap_adv_stop();
        s_adv = false;
    }
}

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status == 0) {
            s_conn = ev->connect.conn_handle;
            s_adv = false;
            ESP_LOGI(TAG, "phone connected");
            emit(BLE_EVT_CONNECTED, NULL);
        } else {
            s_adv = false;
            adv_start();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "phone disconnected (reason %d)", ev->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        s_sub_status = s_sub_log = s_sub_event = s_sub_sky = s_sub_cfg = s_sub_pwr = false;
        s_pwr_req = false;
        s_log_active = false;
        s_mtu = 23;
        ble_ota_abort();
        emit(BLE_EVT_DISCONNECTED, NULL);
        adv_start();
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        s_adv = false;
        adv_start();
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (ev->subscribe.attr_handle == h_status) s_sub_status = ev->subscribe.cur_notify;
        if (ev->subscribe.attr_handle == h_log)    s_sub_log    = ev->subscribe.cur_notify;
        if (ev->subscribe.attr_handle == h_event)  s_sub_event  = ev->subscribe.cur_notify;
        if (ev->subscribe.attr_handle == h_sky)    s_sub_sky    = ev->subscribe.cur_notify;
        if (ev->subscribe.attr_handle == h_cfg)    s_sub_cfg    = ev->subscribe.cur_notify;
        if (ev->subscribe.attr_handle == h_pwr)    s_sub_pwr    = ev->subscribe.cur_notify;
        s_status_dirty = true;
        s_cfg_dirty = true;
        break;
    case BLE_GAP_EVENT_MTU:
        s_mtu = ev->mtu.value;
        ESP_LOGI(TAG, "MTU %u", s_mtu);
        break;
    default:
        break;
    }
    return 0;
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    ESP_LOGI(TAG, "Bluetooth ready");
    adv_start();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "stack reset, reason %d", reason);
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();                 /* returns only when stopped */
    nimble_port_freertos_deinit();
}

/* ---- Commands (ble_work task) -------------------------------------------- */
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))

/* "SET key value": change one setting. Returns false for unknown keys. */
static bool apply_setting(const char *k, long v)
{
    settings_t *s = settings_get();
    if      (!strcmp(k, "bri"))   s->brightness = (uint8_t)CLAMP(v, 5, 100);
    else if (!strcmp(k, "face"))  s->face = (uint8_t)CLAMP(v, 0, FACE_COUNT - 1);
    else if (!strcmp(k, "acc"))   s->accent = (uint8_t)CLAMP(v, 0, 5);
    else if (!strcmp(k, "tmo"))   s->screen_timeout_s = (uint8_t)CLAMP(v, 3, 120);
    else if (!strcmp(k, "dslp"))  s->deep_sleep_s = (uint16_t)CLAMP(v, 0, 3600);
    else if (!strcmp(k, "tz")) {
        s->tz_offset_min = (int16_t)CLAMP(v, -720, 840);
        timekeeper_set_tz(s->tz_offset_min);
    }
    else if (!strcmp(k, "ble"))   s->ble_mode = (uint8_t)CLAMP(v, 0, 2);
    else if (!strcmp(k, "raise")) s->raise_to_wake = v != 0;
    else if (!strcmp(k, "rsens")) s->raise_sens = (uint8_t)CLAMP(v, 0, 2);
    else if (!strcmp(k, "chime")) s->hourly_chime = v != 0;
    else if (!strcmp(k, "mute"))  s->muted = v != 0;
    else if (!strcmp(k, "h24"))   s->time_24h = v != 0;
    else if (!strcmp(k, "gsync")) s->gps_daily_sync = v != 0;
    else if (!strcmp(k, "goal"))  s->step_goal = (uint16_t)CLAMP(v, 1000, 50000);
    else if (!strcmp(k, "trk")) {
        long t = CLAMP(v, 0, 65535);
        if (t > 0 && t < 10) t = 10;
        s->track_interval_s = (uint16_t)t;
        emit(BLE_EVT_TRACK_INTERVAL, NULL);
    }
    else if (!strcmp(k, "hgt"))   s->height_cm = (uint16_t)CLAMP(v, 100, 230);
    else if (!strcmp(k, "wgt"))   s->weight_kg = (uint16_t)CLAMP(v, 25, 250);
    else if (!strcmp(k, "vol"))   s->volume = (uint8_t)CLAMP(v, 10, 100);
    else if (!strcmp(k, "rot"))   s->rotation = (uint8_t)(v & 3);
    else if (!strcmp(k, "pwr"))   s->power_mode = (uint8_t)CLAMP(v, 0, POWER_MODE_COUNT - 1);
    else if (!strcmp(k, "fps"))   s->fps_overlay = v != 0;     /* 1.3.0 */
    else if (!strcmp(k, "eco"))   s->display_eco = v != 0;     /* 1.3.0 */
    else if (!strcmp(k, "spi"))   s->spi_safe = v != 0;        /* 1.3.0, needs a restart */
    else return false;
    return true;
}

static void run_command(char *c)
{
    ESP_LOGI(TAG, "cmd: %s", c);
    settings_t *s = settings_get();

    if (strncmp(c, "TIME ", 5) == 0) {
        long long utc = 0;
        int tz = s->tz_offset_min;
        sscanf(c + 5, "%lld %d", &utc, &tz);
        if (utc > 1700000000LL) {
            timekeeper_set_utc((time_t)utc, 0, TIME_SRC_PHONE);
        }
        if (tz != s->tz_offset_min && tz >= -720 && tz <= 840) {
            s->tz_offset_min = (int16_t)tz;
            timekeeper_set_tz((int16_t)tz);
            settings_save();
        }
        emit(BLE_EVT_TIME_SET, NULL);
    } else if (strcmp(c, "FIND") == 0) {
        emit(BLE_EVT_FIND_START, NULL);
    } else if (strcmp(c, "FIND STOP") == 0) {
        emit(BLE_EVT_FIND_STOP, NULL);
    } else if (strncmp(c, "TRACK ", 6) == 0) {
        int sec = atoi(c + 6);
        if (sec < 0) sec = 0;
        if (sec > 0 && sec < 10) sec = 10;
        if (sec > 65535) sec = 65535;
        s->track_interval_s = (uint16_t)sec;
        settings_save();
        emit(BLE_EVT_TRACK_INTERVAL, NULL);
    } else if (strcmp(c, "GPS ON") == 0) {
        gnss_request(GNSS_USER_PHONE, true);
    } else if (strcmp(c, "GPS OFF") == 0) {
        gnss_request(GNSS_USER_PHONE, false);
    } else if (strcmp(c, "LOG CLEAR") == 0) {
        tracklog_clear();
        ble_send_event("LOG CLEARED");
    } else if (strncmp(c, "LOG ", 4) == 0) {
        s_log_next = (uint32_t)strtoul(c + 4, NULL, 10);
        s_log_active = true;
    } else if (strcmp(c, "MARK") == 0) {
        emit(BLE_EVT_MARK, NULL);
    } else if (strncmp(c, "NOTIFY ", 7) == 0) {
        emit(BLE_EVT_NOTIFY, c + 7);
    } else if (strncmp(c, "WEATHER ", 8) == 0) {
        emit(BLE_EVT_WEATHER, c + 8);
    } else if (strncmp(c, "HINT ", 5) == 0) {
        double lat = 0, lon = 0;
        if (sscanf(c + 5, "%lf %lf", &lat, &lon) == 2) {
            gnss_set_hint_position(lat, lon, 0);
        }
    } else if (strncmp(c, "GNSS ", 5) == 0) {
        gnss_send_raw(c + 5);
    } else if (strncmp(c, "OTA BEGIN ", 10) == 0) {
        esp_err_t e = ble_ota_begin((uint32_t)strtoul(c + 10, NULL, 10));
        ble_send_event(e == ESP_OK ? "OTA READY" : "OTA FAIL");
        emit(BLE_EVT_OTA_PROGRESS, NULL);
    } else if (strcmp(c, "OTA END") == 0) {
        esp_err_t e = ble_ota_end();
        ble_send_event(e == ESP_OK ? "OTA OK" : "OTA FAIL");
        if (e == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(1500));
            esp_restart();
        }
    } else if (strcmp(c, "OTA ABORT") == 0) {
        ble_ota_abort();
    } else if (strncmp(c, "SET ", 4) == 0) {
        char key[12] = "";
        long v = 0;
        bool spi_before = s->spi_safe;
        if (sscanf(c + 4, "%11s %ld", key, &v) == 2 && apply_setting(key, v)) {
            settings_save();
            if (s->spi_safe != spi_before) {
                /* the screen's SPI clock is chosen at start-up */
                ble_send_event("RESTARTING");
                vTaskDelay(pdMS_TO_TICKS(400));
                esp_restart();
            }
            s_cfg_dirty = true;
            s_status_dirty = true;
            emit(BLE_EVT_SETTINGS, key);
        } else {
            ble_send_event("ERR bad setting");
        }
    } else if (strcmp(c, "POWER") == 0) {
        s_pwr_req = true;
    } else if (strcmp(c, "CAL RAISE") == 0) {
        emit(BLE_EVT_CAL_RAISE, NULL);
    } else if (strcmp(c, "CAL CLEAR") == 0) {
        motion_cal_clear();
        ble_send_event("CAL CLEARED");
    } else if (strcmp(c, "GET CFG") == 0) {
        s_cfg_dirty = true;
    } else if (strcmp(c, "SIM ON") == 0 || strcmp(c, "SIM OFF") == 0) {
        gnss_set_simulation(c[5] == 'N');
        s_cfg_dirty = true;
        emit(BLE_EVT_GPS_DEMO, NULL);
    } else if (strcmp(c, "REBOOT") == 0) {
        /* 1.4: answer first, then let the main loop restart (it saves the
         * step count and shows "Restarting"). */
        ble_send_event("REBOOTING");
        emit(BLE_EVT_REBOOT, NULL);
    } else if (strcmp(c, "SHUTDOWN") == 0) {
        ble_send_event("SHUTTING DOWN");
        emit(BLE_EVT_SHUTDOWN, NULL);
    } else {
        ble_send_event("ERR unknown command");
    }
}

/* POWER: send the battery history and the usage per day.
 *   0x01 usage : [1][index][power_day_t, 40 bytes]          index 0 = today
 *   0x02 history: [2][n][n x battery_point_t, 8 bytes]       oldest first
 *   0x03 end    : [3][mode][percent][charging][mv u16][hours_left i16][drain %/h x100 u16]
 */
static void power_send(void)
{
    if (!s_sub_pwr) {
        s_pwr_req = false;
        return;
    }
    uint8_t pkt[244];
    power_day_t days[POWER_DAYS];
    int nd = battery_usage_get(days, POWER_DAYS);
    for (int i = 0; i < nd; i++) {
        pkt[0] = 1;
        pkt[1] = (uint8_t)i;
        memcpy(pkt + 2, &days[i], sizeof(power_day_t));
        while (notify(h_pwr, pkt, 2 + sizeof(power_day_t)) == BLE_HS_ENOMEM) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    static battery_point_t hist[BATTERY_HISTORY];
    int nh = battery_history(hist, BATTERY_HISTORY);
    int per = ((int)s_mtu - 3 - 2) / (int)sizeof(battery_point_t);
    if (per > 29) per = 29;
    if (per < 1) per = 1;
    for (int i = 0; i < nh; i += per) {
        int n = nh - i < per ? nh - i : per;
        pkt[0] = 2;
        pkt[1] = (uint8_t)n;
        memcpy(pkt + 2, &hist[i], (size_t)n * sizeof(battery_point_t));
        while (notify(h_pwr, pkt, 2 + (size_t)n * sizeof(battery_point_t)) == BLE_HS_ENOMEM) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    battery_state_t b;
    battery_get(&b);
    uint16_t drain = (uint16_t)(b.drain_pct_h > 0 ? b.drain_pct_h * 100.0f : 0);
    pkt[0] = 3;
    pkt[1] = settings_get()->power_mode;
    pkt[2] = b.percent;
    pkt[3] = b.charging;
    memcpy(pkt + 4, &b.mv, 2);
    memcpy(pkt + 6, &b.hours_left, 2);
    memcpy(pkt + 8, &drain, 2);
    notify(h_pwr, pkt, 10);
    s_pwr_req = false;
    ESP_LOGI(TAG, "power report sent (%d days, %d battery points)", nd, nh);
}

/* Send log records: [uint32 first index][N x 16-byte track_point_t].
 * Ends with [0xFFFFFFFF][uint32 total]. */
static void log_step(void)
{
    if (!s_sub_log) {
        return;
    }
    uint8_t pkt[4 + 14 * sizeof(track_point_t)];
    int per = ((int)s_mtu - 3 - 4) / (int)sizeof(track_point_t);
    if (per > 14) per = 14;
    if (per < 1) per = 1;

    for (int burst = 0; burst < 8 && s_log_active; burst++) {
        uint32_t total = tracklog_count();
        if (s_log_next >= total) {
            uint32_t end[2] = { 0xFFFFFFFFu, total };
            if (notify(h_log, end, sizeof(end)) == 0) {
                s_log_active = false;
                ESP_LOGI(TAG, "log sent (%lu points)", (unsigned long)total);
            }
            return;
        }
        int n = tracklog_read(s_log_next, (track_point_t *)(pkt + 4), per);
        memcpy(pkt, &s_log_next, 4);
        int rc = notify(h_log, pkt, 4 + (size_t)n * sizeof(track_point_t));
        if (rc != 0) {
            return;                     /* buffers full: try again shortly */
        }
        s_log_next += (uint32_t)n;
    }
}

static void work_task(void *arg)
{
    (void)arg;
    int64_t last_status = 0;
    cmd_t c;
    while (true) {
        TickType_t wait = s_log_active ? pdMS_TO_TICKS(15) : pdMS_TO_TICKS(200);
        if (xQueueReceive(s_cmd_q, &c, wait) == pdTRUE) {
            run_command(c.text);
        }
        if (s_log_active) {
            log_step();
        }
        if (s_pwr_req && !s_log_active) {
            power_send();
        }
        int64_t now = esp_timer_get_time();
        if (s_sub_status && (s_status_dirty || now - last_status > 2000000)) {
            char buf[300];
            int n = build_status(buf, sizeof(buf));
            if (n > (int)s_mtu - 3) {
                n = (int)s_mtu - 3;    /* phone should have raised the MTU */
            }
            notify(h_status, buf, (size_t)n);
            last_status = now;
            s_status_dirty = false;
        }
        static int64_t last_sky;
        if (s_sub_sky && now - last_sky > 2000000) {
            uint8_t sky[1 + SKY_MAX * 7];
            int n = build_sky(sky);
            if (n > (int)s_mtu - 3) {
                n = 1 + (((int)s_mtu - 4) / 7) * 7;
                sky[0] = (uint8_t)((n - 1) / 7);
            }
            notify(h_sky, sky, (size_t)n);
            last_sky = now;
        }
        if (s_sub_cfg && s_cfg_dirty) {
            char buf[320];
            int n = build_config(buf, sizeof(buf));
            if (n <= (int)s_mtu - 3 && notify(h_cfg, buf, (size_t)n) == 0) {
                s_cfg_dirty = false;
            } else if (n > (int)s_mtu - 3) {
                s_cfg_dirty = false;    /* too small MTU: the app reads it instead */
            }
        }
        if (s_want_adv && !s_adv && s_conn == BLE_HS_CONN_HANDLE_NONE && ble_hs_synced()) {
            adv_start();
        }
    }
}

esp_err_t ble_init(ble_event_cb_t cb)
{
    s_cb = cb;
    s_cmd_q = xQueueCreate(8, sizeof(cmd_t));

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble init failed: %s", esp_err_to_name(err));
        return err;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_gatts_count_cfg(s_services);
    if (rc == 0) {
        rc = ble_gatts_add_svcs(s_services);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT setup failed: %d", rc);
        return ESP_FAIL;
    }
    ble_svc_gap_device_name_set("BEEWATCH");

    nimble_port_freertos_init(host_task);
    xTaskCreatePinnedToCore(work_task, "ble_work", 6144, NULL, 4, NULL, 0);
    return ESP_OK;
}

void ble_set_advertising(bool on)
{
    s_want_adv = on;
    if (!on) {
        adv_stop();
    }
    /* starting happens in work_task, which knows when the stack is ready */
}

bool ble_is_connected(void)   { return s_conn != BLE_HS_CONN_HANDLE_NONE; }
bool ble_is_advertising(void) { return s_adv; }
int  ble_ota_progress(void)   { return ble_ota_percent(); }
