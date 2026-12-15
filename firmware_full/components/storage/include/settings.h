/*
 * =============================================================================
 *  settings.h  -  user settings and alarms, kept in flash (NVS)
 * =============================================================================
 *
 *  NVS ("non-volatile storage") is ESP-IDF's small key/value database in the
 *  "nvs" flash partition. We store each struct below as one "blob" (a block
 *  of bytes) under a short key. A version number guards against loading an
 *  old layout after a firmware update: if it does not match, defaults are used.
 *
 *  Usage:
 *      settings_t *s = settings_get();   // pointer to the live copy in RAM
 *      s->brightness = 80;
 *      settings_save();                  // write it to flash
 *
 *  Writing flash wears it out slowly (~100 000 writes per sector), so we only
 *  save when the user changes something, not every second.
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_VERSION  4

/* 1.3.0: ADVENTURE (3) was replaced by CHRONO, and INFO was added.
 * CHRONO = premium analog with sub-dials, INFO = premium digital dashboard. */
typedef enum { FACE_ANALOG = 0, FACE_DIGITAL, FACE_HYBRID, FACE_CHRONO, FACE_INFO, FACE_COUNT } face_t;
typedef enum { BLE_MODE_OFF = 0, BLE_MODE_AUTO, BLE_MODE_ALWAYS } ble_mode_t;
/* 0 = Normal so that settings saved by 1.1.0 (zeros here) mean Normal. */
typedef enum { POWER_NORMAL = 0, POWER_PERFORMANCE, POWER_LOW, POWER_MODE_COUNT } power_mode_t;

typedef struct {
    uint8_t  version;
    uint8_t  brightness;         /* backlight, percent (5-100)                 */
    uint8_t  face;               /* face_t                                     */
    uint8_t  screen_timeout_s;   /* screen turns off after this idle time      */
    uint16_t deep_sleep_s;       /* deep sleep after screen-off; 0 = never     */
    int16_t  tz_offset_min;      /* local time - UTC, minutes (India = +330)   */
    uint8_t  ble_mode;           /* ble_mode_t                                 */
    uint8_t  accent;             /* colour theme index                         */
    bool     raise_to_wake;
    bool     hourly_chime;
    bool     muted;
    bool     time_24h;
    bool     gps_daily_sync;     /* switch GNSS on once a day to fix the clock */
    uint8_t  volume;             /* buzzer loudness, percent (10-100)          */
    uint16_t step_goal;
    uint16_t track_interval_s;   /* location logging interval; 0 = off         */
    uint16_t height_cm;          /* for stride length / distance               */
    uint16_t weight_kg;          /* for calories                               */
    /* ---- added in version 4 (older saved settings get defaults here) ---- */
    uint8_t  rotation;           /* screen rotation, quarter turns 0-3         */
    uint8_t  raise_sens;         /* raise-to-wake: 0 low, 1 normal, 2 high     */
    uint8_t  power_mode;         /* power_mode_t (added in 1.2.0)              */
    /* ---- added in 1.3.0 (zero = default, so older saves need no change) -- */
    bool     fps_overlay;        /* show the live FPS / CPU counter            */
    bool     display_eco;        /* false = smooth (CPU at full speed while on) */
    bool     spi_safe;           /* true = SPI at 40 MHz instead of 80 MHz     */
    uint8_t  spare[2];           /* room for new settings without a reset      */
} settings_t;

#define ALARM_COUNT 4

typedef struct {
    uint8_t hour;                /* 0-23 local time                            */
    uint8_t minute;
    uint8_t days;                /* bit0 = Monday ... bit6 = Sunday; 0 = once  */
    bool    enabled;
} alarm_t;

/** Initialise NVS (erasing it if its format is too old) and load everything. */
esp_err_t settings_init(void);

/** The live settings in RAM. Change fields, then call settings_save(). */
settings_t *settings_get(void);
esp_err_t   settings_save(void);
void        settings_reset_defaults(void);

/** The alarms, ALARM_COUNT of them. Call alarms_save() after changing. */
alarm_t  *alarms_get(void);
esp_err_t alarms_save(void);

/** Generic helpers for other components: store / load any small struct. */
esp_err_t storage_save_blob(const char *key, const void *data, size_t len);
esp_err_t storage_load_blob(const char *key, void *data, size_t len);

#ifdef __cplusplus
}
#endif
