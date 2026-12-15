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

## Power modes (1.2+)

Settings → **Power mode**, or the app's Battery tab. All three keep the clock,
alarms, timer and stopwatch working.

| | Performance | Normal (default) | Low power |
|---|---|---|---|
| CPU | 80–240 MHz | 80–240 MHz | 40–80 MHz |
| Deep sleep | never (light sleep only) | after your "Deep sleep after" time | 10 s after the screen goes off |
| Motion sensor (steps, raise, games) | always | always | **off** (wake with a button) |
| Location logging | as set | as set | **paused** |
| Bluetooth "Auto" | always visible | visible 2 min after use | visible only while the screen is on (+20 s) |
| GPS clock sync | every 6 h | daily | **only if the clock was not set by the phone or GPS for 3 days** |
| Brightness | as set | as set | at most 40 % |
| Battery reading in deep sleep | every 10 min | every 30 min | every 60 min |

The table lives in `PROFILES[]` in `main/power.c`; change a number there to tune a mode.

## Where the battery goes (1.2+)

`main/power.c` counts, per day, the seconds with the screen on (and its
brightness), awake with the screen off, in deep sleep, with the GPS on,
connected to the phone, advertising, and with the buzzer sounding
(`components/battery/usage.c`, 7 days kept, saved hourly). The app reads
them with the `POWER` command together with the battery history, turns the
times into estimated mAh per part and shows the charge / discharge curve.

## Smooth or Eco animation (1.3+)

While the screen is on, **Smooth** (the default) holds the processor at its
full 240 MHz with a "power-management lock" (`display_set_smooth()` in
`components/display/display.c`). Without it the power manager would slow the
CPU to 80 MHz and nap between frames, which makes the second hand and page
slides stutter. The lock is released the moment the screen turns off, so
standby, light sleep and deep sleep cost exactly what they did in 1.2.

The price: roughly 10-20 mA more **only while the screen is lit**. With the
screen on about 30 minutes a day that is around 5-10 mAh a day, a few percent
of the battery. **Eco** (Settings > Animation, or the app) gives that back.
**Low power mode always uses Eco**, whatever the setting says.

The screen link speed (80 MHz fast / 40 MHz safe) changes how quickly a
frame travels to the screen, not the battery use in any noticeable way.

## Raise to wake calibration (1.2+)

The standard detector only checks "screen turned to face up". Wrists and
habits differ, so Settings → **Calibrate raise** (or the app) teaches the
watch your own movement:

1. **Wear it right:** on top of the wrist, screen up, buttons towards your
   hand, strap snug (a loose watch rotates and confuses the sensor).
2. **Rest:** let the arm rest as it usually does (at your side or on the
   desk), keep still, press BTN2.
3. **Look:** raise and turn the wrist to read the watch exactly as you
   normally do, hold it, press BTN2.
4. **Practice:** lower the arm and raise it to look, 3 times, at your normal
   speed. Each recognised raise beeps; the ring shows how close you are to
   the "look" pose.

From this the watch stores your look direction, how far the arm moves and
how fast (`raisecal` in NVS). Afterwards a raise counts when the screen
reaches your look pose, stays there for 0.12 s, and was clearly away from it
within your usual raise time. Low / Normal / High sensitivity still loosens
or tightens it. Hold BTN1 to cancel; the app's **Reset** goes back to the
standard detector. Redo it after changing wrist or screen rotation.

## Turning the watch off and on (1.4+)

The watch has no power switch, so **"off" is the deepest sleep the chip has,
with every alarm clock removed.**

| | How |
|---|---|
| **Turn off** | hold **both** buttons for **3 s** ("Turning off" appears, a short beep), then let go. Or app → Tools → Watch power → **Turn watch off**. |
| **Turn on** | hold **both** buttons for **about 3 s** until the screen lights and the start-up tune plays. |
| **Restart** | app → Tools → Watch power → **Restart watch**. (Before 1.4, holding both buttons for 5 s restarted the watch; that gesture now turns it off.) |
| **Emergency way back** | any real reset starts the watch normally: a reset from the PC over USB (`idf.py monitor`, esptool), a cable flash, or the battery being disconnected. |

**While off:** screen, GPS, Bluetooth and the motion sensor are all off, and
nothing wakes the chip on a timer. So **alarms, the countdown timer, hourly
chime, step counting and location logging stop** until you turn it on. The
clock keeps running (the chip's RTC counts on), so the time is right when it
comes back.

**Why "about 3 s" to turn on, and what a single press does.** The ESP32-S3
can only be woken by "*any* of these pins goes low"; the "*all* pins low" mode
existed only on the original ESP32. So any press of either button wakes the
chip. The firmware then (screen still dark) checks: are both buttons down,
and do they stay down for 1.5 s? If yes, it starts normally. If not, it goes
straight back to sleep. Starting the chip takes about 0.9 s before our code
runs, so the whole hold is about 2.5 to 3 s. An accidental press in a pocket
costs about 1 s of the chip running (roughly 0.01 mAh), nothing more.

Both pins *can* wake the chip: GPIO0 and GPIO1 are "RTC" pins on the
ESP32-S3 (GPIO0 to GPIO21 all are). GPIO0 is also the BOOT pin, but it is only
read for that at a real power-on or reset, not when waking from deep sleep, so
holding SW1 to turn the watch on does not drop it into download mode.

Code: `power_shutdown()`, `power_off_check()` and `off_sleep()` in
`main/power.c`; the "off" note is a variable in RTC memory (`s_off_note`) that
survives deep sleep but is wiped by a reset.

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
| Button | GPIO0, GPIO1 (ext1, any low) | screen on. When the watch is **off**: start only if both are held (see above) |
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
