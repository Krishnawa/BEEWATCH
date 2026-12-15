/*
 * =============================================================================
 *  settings.c  -  load and save settings + alarms in NVS
 * =============================================================================
 */
#include "settings.h"

#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"

static const char *TAG = "settings";
static const char *NS  = "beewatch";     /* NVS "namespace" (a folder name) */

static settings_t s_settings;
static alarm_t    s_alarms[ALARM_COUNT];

void settings_reset_defaults(void)
{
    s_settings = (settings_t){
        .version          = SETTINGS_VERSION,
        .brightness       = 60,
        .face             = FACE_ANALOG,
        .screen_timeout_s = 8,
        .deep_sleep_s     = 60,
        .tz_offset_min    = 330,          /* India (UTC+5:30); change in Settings */
        .ble_mode         = BLE_MODE_AUTO,
        .accent           = 0,
        .raise_to_wake    = true,
        .hourly_chime     = false,
        .muted            = false,
        .time_24h         = true,
        .gps_daily_sync   = true,
        .step_goal        = 8000,
        .track_interval_s = 0,
        .height_cm        = 170,
        .weight_kg        = 65,
        .volume           = 80,
        .rotation         = 0,
        .raise_sens       = 1,
    };
}

esp_err_t storage_save_blob(const char *key, const void *data, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, key, data, len);
    if (err == ESP_OK) {
        err = nvs_commit(h);          /* actually write to flash */
    }
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "save '%s' failed: %s", key, esp_err_to_name(err));
    }
    return err;
}

esp_err_t storage_load_blob(const char *key, void *data, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &h);
    if (err != ESP_OK) {
        return err;
    }
    size_t got = len;
    err = nvs_get_blob(h, key, data, &got);
    nvs_close(h);
    if (err == ESP_OK && got != len) {
        return ESP_ERR_INVALID_SIZE;  /* stored by an older firmware */
    }
    return err;
}

esp_err_t settings_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS needs erasing (%s)", esp_err_to_name(err));
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        return err;
    }

    settings_reset_defaults();
    /* Load whatever was saved. An older, shorter struct (version 3) is
     * copied over the defaults, so new fields keep their default values. */
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t buf[sizeof(settings_t) + 16];
        size_t got = sizeof(buf);
        if (nvs_get_blob(h, "settings", buf, &got) == ESP_OK && got >= 24 &&
            (buf[0] == SETTINGS_VERSION || buf[0] == 3)) {
            uint8_t old = buf[0];
            memcpy(&s_settings, buf, got < sizeof(s_settings) ? got : sizeof(s_settings));
            s_settings.version = SETTINGS_VERSION;
            if (old == 3) {
                s_settings.volume = 80;       /* was a reserved byte */
            }
            ESP_LOGI(TAG, "settings loaded (v%u)", old);
        } else {
            ESP_LOGI(TAG, "using default settings");
        }
        nvs_close(h);
    }
    if (s_settings.volume < 10 || s_settings.volume > 100) s_settings.volume = 80;
    if (s_settings.face >= FACE_COUNT) s_settings.face = FACE_ANALOG;
    s_settings.rotation &= 3;
    if (s_settings.raise_sens > 2) s_settings.raise_sens = 1;
    if (s_settings.power_mode >= POWER_MODE_COUNT) s_settings.power_mode = POWER_NORMAL;

    memset(s_alarms, 0, sizeof(s_alarms));
    if (storage_load_blob("alarms", s_alarms, sizeof(s_alarms)) != ESP_OK) {
        /* Sensible starting alarms, all switched off. */
        s_alarms[0] = (alarm_t){ 6, 30, 0x1F, false };   /* weekdays 06:30 */
        s_alarms[1] = (alarm_t){ 8, 0,  0x60, false };   /* weekend  08:00 */
        s_alarms[2] = (alarm_t){ 13, 0, 0,    false };
        s_alarms[3] = (alarm_t){ 22, 0, 0x7F, false };
    }
    return ESP_OK;
}

settings_t *settings_get(void) { return &s_settings; }
esp_err_t settings_save(void)  { return storage_save_blob("settings", &s_settings, sizeof(s_settings)); }
alarm_t *alarms_get(void)      { return s_alarms; }
esp_err_t alarms_save(void)    { return storage_save_blob("alarms", s_alarms, sizeof(s_alarms)); }
