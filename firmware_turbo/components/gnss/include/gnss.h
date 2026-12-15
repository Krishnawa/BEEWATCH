/*
 * =============================================================================
 *  gnss.h  -  satellite positioning (RYS8830 module)
 * =============================================================================
 *
 *  Words you will meet (full glossary: Arduino/LCD_GPS_time/GNSS_COMMANDS.md)
 *    GNSS   Global Navigation Satellite System: GPS (USA), GLONASS (Russia),
 *           Galileo (EU), BeiDou (China), QZSS (Japan), SBAS (correction sats)
 *    Fix    the receiver knows where it is. 2D = no altitude, 3D = with altitude
 *    TTFF   Time To First Fix: seconds from power-on to the first fix
 *    HDOP   how good the satellite geometry is. < 2 is great, > 5 is poor
 *    SNR    signal strength of one satellite in dB-Hz. > 30 is good
 *    PPS    a pulse on GPIO7 exactly at the start of every UTC second
 *    NMEA   the text sentences the module sends: $GNRMC, $GPGSV ...
 *
 *  Several parts of the firmware may want the receiver on at the same time
 *  (the GPS screen, the location logger, the daily clock sync). Each one
 *  "requests" it with its own bit; the power stays on while any bit is set.
 *
 *  gnss_get() copies the latest state; it is safe from any task.
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNSS_MAX_SATS 40

/** Who wants the receiver on (bits, combine with |). */
typedef enum {
    GNSS_USER_SCREEN  = 1 << 0,   /* the GPS page is open             */
    GNSS_USER_LOGGER  = 1 << 1,   /* the location logger needs a fix  */
    GNSS_USER_TIMESYNC= 1 << 2,   /* daily clock sync                 */
    GNSS_USER_PHONE   = 1 << 3,   /* the phone app asked for live GPS */
    GNSS_USER_GAME    = 1 << 4,
    GNSS_USER_FACE    = 1 << 5,   /* (unused since 1.3.0)              */
} gnss_user_t;

typedef enum {
    GNSS_SYS_GPS = 0, GNSS_SYS_GLONASS, GNSS_SYS_GALILEO, GNSS_SYS_BEIDOU,
    GNSS_SYS_QZSS, GNSS_SYS_SBAS, GNSS_SYS_COUNT
} gnss_system_t;

typedef struct {
    uint8_t  sys;        /* gnss_system_t                   */
    uint8_t  prn;        /* satellite number                */
    int8_t   elev;       /* degrees above horizon, 0-90     */
    uint8_t  snr;        /* dB-Hz, 0 = not tracked          */
    uint16_t az;         /* compass direction, 0-359        */
    bool     used;       /* used in the position solution   */
} gnss_sat_t;

typedef enum {
    GNSS_OFF = 0,        /* power off                       */
    GNSS_STARTING,       /* sending start-up commands       */
    GNSS_SEARCHING,      /* running, no fix yet             */
    GNSS_FIX_2D,
    GNSS_FIX_3D,
} gnss_status_t;

typedef struct {
    gnss_status_t status;
    double   lat, lon;           /* degrees, + = north / east        */
    float    alt_m;              /* metres above sea level           */
    float    speed_kmh, course_deg;
    float    hdop, pdop;
    uint8_t  sats_used;
    uint8_t  sats_in_view;
    uint8_t  used_per_sys[GNSS_SYS_COUNT];
    uint8_t  nsats;
    gnss_sat_t sats[GNSS_MAX_SATS];
    uint32_t on_seconds;         /* since power-on                   */
    int32_t  ttff_s;             /* -1 until the first fix           */
    uint32_t pps_count;
    uint32_t nmea_ok, nmea_bad;
    time_t   fix_utc;            /* UTC of the last valid fix         */
    uint8_t  users;              /* gnss_user_t bits                  */
    char     last_reply[32];     /* last "[XXX] Done" style answer    */
    bool     simulated;          /* data comes from the GPS demo      */
} gnss_state_t;

typedef enum {
    GNSS_EVT_FIX,                /* fix acquired (play a sound, green UI) */
    GNSS_EVT_FIX_LOST,
    GNSS_EVT_TIME_SYNCED,        /* system clock set from satellites      */
    GNSS_EVT_POWER,              /* turned on or off                      */
} gnss_event_t;

typedef void (*gnss_event_cb_t)(gnss_event_t evt);

/** Set up UART, pins and the GNSS task. The receiver stays off. */
esp_err_t gnss_init(gnss_event_cb_t cb);

/** Ask for the receiver on (on = true) or say you no longer need it. */
void gnss_request(gnss_user_t user, bool on);

/** Copy the current state. */
void gnss_get(gnss_state_t *out);

/** true if the receiver has a fix right now. */
bool gnss_has_fix(void);

/** Send a raw command such as "@GCD" (cold start). For experiments. */
void gnss_send_raw(const char *cmd);

/** GPS demo: pretend data instead of the receiver (for testing indoors).
 *  Only produces data while someone requests the GNSS, like the real one. */
void gnss_set_simulation(bool on);
bool gnss_is_simulation(void);

/** Remember a position for a faster next start (e.g. from the phone). */
void gnss_set_hint_position(double lat, double lon, float alt_m);

const char *gnss_system_name(gnss_system_t s);
const char *gnss_status_name(gnss_status_t s);

#ifdef __cplusplus
}
#endif
