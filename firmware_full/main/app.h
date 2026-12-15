/*
 * =============================================================================
 *  app.h  -  the central "letterbox" of the watch
 * =============================================================================
 *
 *  Many things happen in different tasks: a button is pressed (buttons
 *  timer), the GPS gets a fix (gnss task), the phone wants the watch to beep
 *  (Bluetooth task), an alarm time is reached (main loop) ...
 *
 *  Instead of every task changing the screen or the buzzer directly (which
 *  would need lots of locking), they all post a small "event" into ONE queue.
 *  The main loop in main.c takes events out one by one and reacts. Only the
 *  main loop changes the UI, so there are no surprises.
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    APP_EVT_BUTTON,         /* a = button_id_t, b = button_event_type_t */
    APP_EVT_RAISE,
    APP_EVT_FLICK,
    APP_EVT_STEP_GOAL,
    APP_EVT_MOVE_NUDGE,
    APP_EVT_NEW_DAY,
    APP_EVT_GNSS_FIX,
    APP_EVT_GNSS_LOST,
    APP_EVT_GNSS_POWER,
    APP_EVT_TIME_SYNCED,    /* a = 1 GNSS, 2 phone */
    APP_EVT_BAT_LOW,
    APP_EVT_BAT_CRITICAL,
    APP_EVT_CHARGING,
    APP_EVT_CHARGE_DONE,
    APP_EVT_BLE_CONNECTED,
    APP_EVT_BLE_DISCONNECTED,
    APP_EVT_FIND_START,
    APP_EVT_FIND_STOP,
    APP_EVT_PHONE_MESSAGE,  /* text in app_get_message()  */
    APP_EVT_WEATHER,        /* data in app_get_weather()  */
    APP_EVT_TRACK_CHANGED,
    APP_EVT_MARK_POSITION,
    APP_EVT_ALARM,          /* a = alarm index          */
    APP_EVT_TIMER_DONE,
    APP_EVT_CHIME,
    APP_EVT_LOGGED,         /* a location point was saved */
    APP_EVT_OTA,
    APP_EVT_SETTINGS,       /* settings changed (a = 1: by the phone) */
    APP_EVT_CAL,            /* raise calibration: a = 0 open, 1 progress, 2 done, 3 failed */
    APP_EVT_REBOOT,         /* the app asked for a restart (1.4)      */
    APP_EVT_SHUTDOWN,       /* the app asked to turn the watch off (1.4) */
} app_evt_type_t;

typedef struct {
    app_evt_type_t type;
    int a, b;
} app_evt_t;

/** Post an event from any task (never blocks). */
void app_post(app_evt_type_t type, int a, int b);

/* ---- Small shared data from the phone ---------------------------------- */
typedef struct {
    bool  valid;
    int   temp_c;
    int   code;            /* WMO weather code (0 clear, 3 cloudy, 61 rain ...) */
    char  text[24];
    time_t when;
} weather_t;

void app_get_weather(weather_t *out);
void app_get_message(char *out, int len);

/** Push every setting to the hardware: volume, rotation, raise-to-wake,
 *  brightness, time zone, Bluetooth, GPS demo, and redraw the face.
 *  Safe from the UI (the LVGL lock is recursive) and from the main loop. */
void app_apply_settings(void);

/** Why we started: power-on, button, raise, timer ... (for the About page). */
const char *app_wake_reason(void);

#ifdef __cplusplus
}
#endif
