/* ble_ota.h - private: firmware update over BLE. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

esp_err_t ble_ota_begin(uint32_t size);
esp_err_t ble_ota_write(const uint8_t *data, size_t len);
esp_err_t ble_ota_end(void);           /* verify + select the new image */
void      ble_ota_abort(void);
int       ble_ota_percent(void);       /* -1 = idle */
