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

/** Go to deep sleep right now (critical battery). Never returns. */
void power_deep_sleep_now(bool allow_motion_wake);

#ifdef __cplusplus
}
#endif
