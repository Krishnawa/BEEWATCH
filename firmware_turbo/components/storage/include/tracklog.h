/*
 * =============================================================================
 *  tracklog.h  -  the location log ("where was my watch?")
 * =============================================================================
 *
 *  Every logging interval the watch stores one 16-byte point in the file
 *  /data/track.bin on the FAT partition. 832 KB of flash holds about 50 000
 *  points: one point every 5 minutes for half a year. When it is full, the
 *  oldest half is dropped.
 *
 *  The phone app downloads the points over Bluetooth (see
 *  docs/05-BLUETOOTH-PROTOCOL.md) and draws them on a map.
 * =============================================================================
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** One logged position. Exactly 16 bytes, little-endian, no padding. */
typedef struct __attribute__((packed)) {
    uint32_t utc;        /* seconds since 1970-01-01 UTC                     */
    int32_t  lat_e7;     /* latitude  x 10 000 000 (north positive)          */
    int32_t  lon_e7;     /* longitude x 10 000 000 (east positive)           */
    int16_t  alt_m;      /* altitude above mean sea level, metres            */
    uint8_t  sats;       /* satellites used; bit 7 set = GPS demo (simulated) */
    uint8_t  hdop_x10;   /* horizontal dilution of precision x 10 (smaller = better) */
} track_point_t;

_Static_assert(sizeof(track_point_t) == 16, "track_point_t must be 16 bytes");

/** Mount the FAT partition at /data (formats it the very first time). */
esp_err_t tracklog_init(void);

/** Add one point at the end. */
esp_err_t tracklog_append(const track_point_t *p);

/** Number of points stored. */
uint32_t tracklog_count(void);

/** Read up to `max` points starting at `index` (0 = oldest). Returns how many. */
int tracklog_read(uint32_t index, track_point_t *out, int max);

/** The newest point, if any. */
bool tracklog_last(track_point_t *out);

/** Delete all points. */
esp_err_t tracklog_clear(void);

/** Free space in points. */
uint32_t tracklog_free_points(void);

#ifdef __cplusplus
}
#endif
