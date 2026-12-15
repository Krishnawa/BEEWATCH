# 06 – Power and deep sleep

## The three levels

| Level | What is running | Current (estimate) |
|---|---|---|
| **Active** | screen + backlight, LVGL drawing, CPU 80–240 MHz | 25–45 mA (backlight is the biggest part) |
| **Screen off** | panel in "sleep in", LVGL paused, CPU naps between tasks; motion sampling, Bluetooth if on | 3–8 mA |
| **Deep sleep** | only the RTC (clock + 8 KB memory), the MPU-6050 in cycle mode, LDO quiescent current | ~0.15–0.3 mA |
| + GNSS on | RYS8830 tracking | + ~10 mA |

With a 250 mAh battery: ~1 h of screen-on time per 40 mAh; a day of normal use
(50 looks, deep sleep between) is roughly 15–25 mAh; logging every 5 minutes
outdoors adds roughly 1 h of GNSS per 12 h → ~20 mAh/day. These are estimates;
measure with a USB power meter and update this table.

## The rules (`main/power.c`)

1. **Screen off** after *Settings → Screen timeout* (default 8 s) without a
   button press. Games, flashlight, alarms ringing, find-me and firmware
   updates keep it on.
2. **Deep sleep** after *Settings → Deep sleep after* more seconds (default 60;
   "Never" switches it off) if **none** of these is true:
   - Bluetooth set to "Always on", or the phone is connected, or an update runs
   - the logger is waiting for a fix, or logging is faster than every 3 minutes
   - the phone or the daily clock sync is using the GNSS
   - a tune is playing or an alarm is ringing
3. **Headless wake-ups** (timer, or motion that was not a raise) go back to
   sleep after 15 s, or as soon as their job is done. Walking keeps the watch
   awake (steps are counted), so steps are not lost.

## Wake-up sources

| Source | Pins / setting | What the watch does |
|---|---|---|
| Button | GPIO0, GPIO1 (ext1, any low) | screen on |
| Motion | GPIO13 from the MPU-6050 (ext1, any low) | facing you → screen on; else count steps quietly |
| Timer | earliest of: alarm, snooze, countdown end, next log point, daily GPS sync, hourly chime, battery sample (30 min) | do the job; ring for alarms/timer |

Before sleeping the firmware also:
- puts the MPU-6050 in cycle mode (or full sleep if raise-to-wake is off),
- saves steps and the battery history to flash,
- switches the GNSS off (`@BUP` first, so the next fix is fast),
- holds GPIO36 low so the battery divider cannot leak,
- waits until no button is held (else it would wake at once).

## Things that cost power on this board (from the hardware report)

- The battery divider is switched on the low side, so a little current can
  still leak into GPIO14. Measure the deep-sleep current; if it is above
  ~0.4 mA, this is the first suspect.
- R22 (220 Ω on the charger STAT LED) draws ~15 mA while charging; harmless
  but it slows charging (45 mA charge current).
- The ME6217 LDO has ~100 µA quiescent current; that sets the floor.

## Light sleep and the USB console

Power management lets the CPU nap ("light sleep") whenever every task is
waiting. While USB is plugged in, napping is disabled so `idf.py monitor` keeps
working (`CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION`). In deep sleep the USB port
disappears; that is normal.
