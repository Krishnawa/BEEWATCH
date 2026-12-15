/*
 * =============================================================================
 *  ble_ota.c  -  firmware update over Bluetooth
 * =============================================================================
 *  The flash holds two app slots (ota_0 and ota_1, see partitions.csv). We
 *  always run from one and write the update into the OTHER one, so a broken
 *  or interrupted update can never leave the watch without a working app.
 *
 *  1. "OTA BEGIN <size>"   esp_ota_begin() on the free slot
 *  2. chunks on OTA char   esp_ota_write() (erases flash as it goes)
 *  3. "OTA END"            esp_ota_end() checks the image (SHA-256),
 *                          esp_ota_set_boot_partition() picks it, reboot
 *  4. after the reboot     main.c calls esp_ota_mark_app_valid_cancel_rollback()
 *                          once everything started fine. If the new image
 *                          crashes before that, the bootloader rolls back.
 * =============================================================================
 */
#include "ble_ota.h"
#include "esp_ota_ops.h"
#include "esp_log.h"

static const char *TAG = "ble_ota";

static esp_ota_handle_t      s_handle;
static const esp_partition_t *s_part;
static uint32_t s_size, s_written;
static bool     s_active;

esp_err_t ble_ota_begin(uint32_t size)
{
    if (s_active) {
        ble_ota_abort();
    }
    s_part = esp_ota_get_next_update_partition(NULL);
    if (!s_part || size == 0 || size > s_part->size) {
        ESP_LOGE(TAG, "no slot or bad size %lu", (unsigned long)size);
        return ESP_ERR_INVALID_SIZE;
    }
    /* SEQUENTIAL_WRITES: erase sector by sector while writing, instead of
     * erasing 1.5 MB up front (which would stall Bluetooth for seconds). */
    esp_err_t err = esp_ota_begin(s_part, OTA_WITH_SEQUENTIAL_WRITES, &s_handle);
    if (err != ESP_OK) {
        return err;
    }
    s_size = size;
    s_written = 0;
    s_active = true;
    ESP_LOGI(TAG, "update started: %lu bytes -> %s", (unsigned long)size, s_part->label);
    return ESP_OK;
}

esp_err_t ble_ota_write(const uint8_t *data, size_t len)
{
    if (!s_active) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = esp_ota_write(s_handle, data, len);
    if (err == ESP_OK) {
        s_written += len;
    } else {
        ESP_LOGE(TAG, "write failed: %s", esp_err_to_name(err));
        ble_ota_abort();
    }
    return err;
}

esp_err_t ble_ota_end(void)
{
    if (!s_active) {
        return ESP_ERR_INVALID_STATE;
    }
    s_active = false;
    if (s_written != s_size) {
        ESP_LOGE(TAG, "got %lu of %lu bytes", (unsigned long)s_written, (unsigned long)s_size);
        esp_ota_abort(s_handle);
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t err = esp_ota_end(s_handle);           /* validates the image */
    if (err == ESP_OK) {
        err = esp_ota_set_boot_partition(s_part);
    }
    ESP_LOGI(TAG, "update %s", err == ESP_OK ? "OK, reboot to start it" : esp_err_to_name(err));
    return err;
}

void ble_ota_abort(void)
{
    if (s_active) {
        esp_ota_abort(s_handle);
        s_active = false;
        ESP_LOGW(TAG, "update aborted");
    }
}

int ble_ota_percent(void)
{
    if (!s_active || s_size == 0) {
        return -1;
    }
    return (int)((uint64_t)s_written * 100 / s_size);
}
