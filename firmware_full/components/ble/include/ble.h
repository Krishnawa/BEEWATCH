/*
 * =============================================================================
 *  ble.h  -  Bluetooth Low Energy link to the phone app
 * =============================================================================
 *
 *  BLE in a nutshell
 *  -----------------
 *  - The watch "advertises": it shouts "I am BEEWATCH" a few times a second.
 *  - The phone app scans, finds it and connects.
 *  - The watch offers a "GATT service": a folder of "characteristics", which
 *    are small values the phone can read, write, or subscribe to
 *    ("notifications" = the watch pushes new values by itself).
 *
 *  Our service (all UUIDs and message formats: docs/05-BLUETOOTH-PROTOCOL.md)
 *    STATUS   read/notify  JSON: time, battery, GPS position, steps ...
 *    COMMAND  write        text commands: "FIND", "TIME 1765...", "LOG 0" ...
 *    LOG      notify       binary location-log records during a download
 *    EVENT    notify       text events from the watch: "FINDPHONE", "OTA OK"
 *    OTA      write        firmware image chunks
 *    SKY      notify       binary satellite list (sky view), every 2 s
 *    CONFIG   read/notify  JSON: every setting; change with "SET key value"
 *    POWER    notify       battery history + power usage per day, after "POWER"
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Things the phone asked for that the main app handles. */
typedef enum {
    BLE_EVT_CONNECTED,
    BLE_EVT_DISCONNECTED,
    BLE_EVT_FIND_START,          /* phone: "make my watch beep"     */
    BLE_EVT_FIND_STOP,
    BLE_EVT_NOTIFY,              /* phone sent a message to show    */
    BLE_EVT_WEATHER,             /* phone sent weather              */
    BLE_EVT_TRACK_INTERVAL,      /* logging interval changed        */
    BLE_EVT_TIME_SET,            /* clock / time zone set by phone  */
    BLE_EVT_MARK,                /* "log my position now"           */
    BLE_EVT_OTA_PROGRESS,        /* firmware update running         */
    BLE_EVT_SETTINGS,            /* phone changed settings: apply   */
    BLE_EVT_GPS_DEMO,            /* GPS demo switched on/off        */
    BLE_EVT_CAL_RAISE,           /* open raise-to-wake calibration  */
    BLE_EVT_REBOOT,              /* phone: "restart the watch" (1.4) */
    BLE_EVT_SHUTDOWN,            /* phone: "turn the watch off" (1.4) */
} ble_event_t;

/** arg: text for NOTIFY/WEATHER, else NULL. Called from the BLE task. */
typedef void (*ble_event_cb_t)(ble_event_t evt, const char *arg);

/** Start the Bluetooth stack (advertising starts with ble_set_advertising). */
esp_err_t ble_init(ble_event_cb_t cb);

/** Advertise (be visible) or not. A connection stays up either way. */
void ble_set_advertising(bool on);

bool ble_is_connected(void);
bool ble_is_advertising(void);

/** Send a text event to the phone, e.g. "FINDPHONE". */
void ble_send_event(const char *text);

/** Push the settings JSON again (after they changed on the watch). */
void ble_config_changed(void);

/** Push a fresh STATUS now (otherwise every 2 s while subscribed). */
void ble_status_changed(void);

/** Firmware update progress, 0-100, or -1 when none is running. */
int ble_ota_progress(void);

#ifdef __cplusplus
}
#endif
