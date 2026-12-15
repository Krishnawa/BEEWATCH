/*
 * =============================================================================
 *  power.h  -  screen on/off and deep sleep
 * =============================================================================
 *  Three power levels (details: docs/06-POWER-AND-DEEP-SLEEP.md):
 *    ACTIVE      screen on, LVGL drawing, CPU 80-240 MHz          ~ 25-45 mA
 *    SCREEN OFF  backlight + panel asleep, CPU naps between tasks ~ 3-8 mA
 *    DEEP SLEEP  only the RTC + MPU-6050 watcher run              ~ 0.1-0.3 mA
 *  The main loop calls power_tick() once a second; it decides.
 * =============================================================================
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <stdbool.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WAKE_POWER_ON,       /* battery connected / reset button / flashing */
    WAKE_BUTTON,
    WAKE_MOTION,         /* MPU-6050 felt movement */
    WAKE_TIMER,          /* alarm, timer, location log, battery sample */
    WAKE_OTHER,
} wake_reason_t;

/** Work out why we booted. Call first thing in app_main. */
wake_reason_t power_wake_reason(void);
const char   *power_wake_reason_name(void);

/** Someone touched the watch: restart the screen-off countdown. */
void power_user_activity(void);

/** Turn the screen on/off now (handles LVGL pause and brightness). */
void power_screen(bool on);
bool power_screen_is_on(void);

/** Keep the screen on (games, alarm ringing, flashlight) while true. */
void power_keep_screen_on(bool keep);

/** Stay awake but dark for a short while (headless wake-ups). */
void power_set_headless(bool headless);

/** While dark after a motion wake-up: steps keep us awake a bit longer. */
void power_extend_headless(void);

/** Once a second: screen timeout and deep-sleep decision. */
void power_tick(void);

/* ---- Power modes ----------------------------------------------------------
 *  PERFORMANCE: everything on, no deep sleep (light sleep only), Bluetooth
 *               always visible, motion and steps always, battery read often.
 *  NORMAL:      peripherals only when needed (the settings decide), deep
 *               sleep after the set time. The default.
 *  LOW:         just keep and show the time: CPU at 80 MHz, no motion sensor
 *               (no steps, no raise-to-wake), no location logging, dimmer
 *               screen, deep sleep 10 s after the screen goes off, Bluetooth
 *               only while the screen is on. The GPS is used ONLY to set the
 *               clock when it has not been set (phone or GPS) for 3 days.
 * ------------------------------------------------------------------------- */
typedef struct {
    const char *name;
    uint16_t cpu_max_mhz, cpu_min_mhz;
    bool     deep_sleep;          /* allowed at all                          */
    uint16_t deep_sleep_cap_s;    /* at most this long before sleeping (0 = setting) */
    bool     motion;              /* MPU-6050 running (steps, raise, games)   */
    bool     logging;             /* location logging allowed                */
    bool     ble_always;          /* advertise all the time                  */
    uint16_t ble_linger_s;        /* Auto Bluetooth: visible after screen-off */
    uint16_t battery_wake_s;      /* deep sleep: wake to read the battery     */
    uint8_t  max_brightness;
    uint32_t gps_sync_every_s;    /* clock sync from GPS                      */
} power_profile_t;

const power_profile_t *power_profile(void);
/** Apply the current mode (CPU speed, motion sensor ...). */
void power_apply_mode(void);
/** Low mode: is a GPS clock sync needed (no phone / GPS sync for 3 days)? */
bool power_gps_sync_needed(time_t now);

/** Usage bookkeeping: call once at boot (after the clock) and every second. */
void power_usage_boot(void);
void power_usage_tick(void);

/** Go to deep sleep right now (critical battery). Never returns. */
void power_deep_sleep_now(bool allow_motion_wake);

/* ---- "Off" (1.4) -----------------------------------------------------------
 *  The watch has no power switch, so "off" is the deepest sleep the chip
 *  has, with every timer wake-up removed: no alarms, no logging, no motion
 *  wake. Only the two buttons can wake it, and then only if BOTH are held.
 * ------------------------------------------------------------------------- */

/** Turn the watch off (both buttons held, or SHUTDOWN from the app).
 *  Waits until the buttons are let go, then sleeps. Never returns. */
void power_shutdown(void);

/** Call FIRST in app_main. If the watch was switched off, check whether
 *  both buttons are being held: if not, go straight back to sleep (never
 *  returns). Returns true if the watch was just switched ON this way. */
bool power_off_check(void);

#ifdef __cplusplus
}
#endif
