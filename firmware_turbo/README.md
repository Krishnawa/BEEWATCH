# BEEWATCH MK-2 TURBO firmware (high frame-rate edition)

This folder is a copy of [`firmware_full`](../firmware_full) with **every
speed setting turned up**. The features, buttons, settings, Bluetooth
protocol and app are exactly the same; only *how fast it draws* differs.
Everything below the line is the normal firmware_full README, and the guides
live in [`firmware_full/docs`](../firmware_full/docs) (start with
[08-WHATS-NEW](../firmware_full/docs/08-WHATS-NEW.md)).

## What is different from firmware_full

| | firmware_full (Standard) | firmware_turbo |
|---|---|---|
| Who draws a frame | one processor core | **both cores** at the same time (LVGL with FreeRTOS, 2 drawing threads) |
| Compiler | size-optimised app, speed-optimised graphics library | **everything speed-optimised** (-O2) |
| Flash memory read | 2 data lines (DIO) | **4 data lines (QIO)**: code and fonts load twice as fast |
| PSRAM | 40 MHz | **80 MHz** |
| CPU caches | 16 KB code / 32 KB data | **32 KB code / 64 KB data** |
| Drawing buffers | 2 x 60 lines | **2 x 80 lines** (fewer pieces per frame) |
| App size | about 1.3 MB (15 % room left) | about 1.35 MB (11 % room left) |
| Version string | `1.3.1` | `1.3.1-turbo` (shown in the app, so it knows which edition to update) |

**Why it is a separate folder:** these settings are faster but less
conservative. Two drawing threads and the faster memory modes are common on
ESP32-S3 boards, but this exact combination has not run on your watch yet.
If anything misbehaves, flash `firmware_full` again and nothing is lost
(settings and the location log are kept in flash).

## How to put it on the watch

- **By cable (recommended the first time):** `idf.py -p PORT flash` in this
  folder, or flash `beewatch_turbo_merged_0x0.bin` from the GitHub release at
  `0x0`. Only a cable flash writes the new bootloader, which is what switches
  the flash to the 4-line (QIO) mode.
- **Over Bluetooth:** app -> Tools -> Check GitHub -> **Switch watch to
  Turbo**. Everything except the QIO flash mode takes effect this way.
- **Back to Standard:** app -> Tools -> Check GitHub -> **Switch watch to
  Standard**, or flash firmware_full by cable.
- **If the watch does not start after a cable flash:** your flash chip may not
  support QIO. Flash `firmware_full` by cable; it uses the safe DIO mode.

## Fixed in 1.3.1-turbo.2

The first Turbo build reached 48+ fps but the buttons, face changes,
Bluetooth commands and OTA stopped working while a face was animating. The
two drawing threads ran at a higher priority than the watch's main loop
(which handles buttons, settings and update commands) and kept both cores
busy, so the main loop never ran. They now run at the lowest priority:
everything else goes first and drawing uses the time that is left.
(`CONFIG_LV_DRAW_THREAD_PRIO=0` in `sdkconfig.defaults`.)

## What to expect

On the Chrono face with the FPS counter on, the second hand should now
report close to 60 fps (Standard 1.3.1 should already be well above the old
18). Page slides gain the most from the second core. The counter's "ms"
number is the time per redraw: the lower, the more headroom.

---

This folder is the **complete watch firmware** from the firmware plan. It
uses every part of the board and builds on the verified bring-up project in
[`../firmware/`](../firmware/) (same pin map, same display and button drivers).
`firmware/` stays as the simple hardware test; this is the everyday watch.

The phone side is the Android app in [`../android_app/`](../android_app/).

> **Status:** compiles cleanly with ESP-IDF v6.1.1 + LVGL 9.6 (about 1.2 MB,
> 21 % of the app slot free). Not yet tested on the watch: follow the test
> checklist in [docs/04-BUILD-FLASH-TEST.md](docs/04-BUILD-FLASH-TEST.md).

## What it does

| Area | Features |
|---|---|
| **Watch faces** | Analog, Digital (big 1.4x digits), Hybrid, and two premium faces (1.3): **Chrono** (analog with sub-dials for steps, battery and GPS satellites, a date window, temperature + altitude and your coordinates) and **Info** (big digital time inside a sweeping seconds ring, coordinates with the age of the fix, tiles for altitude, temperature, satellites and steps). Hands and the seconds ring move every frame (up to 60 fps); an optional FPS counter shows the real rate. Step-goal ring around the edge, battery arc, Bluetooth / GPS / alarm / charging icons, date, weather from the phone. Flashlight. |
| **GPS (RYS8830)** | Position page with coordinates, altitude, speed, satellites used / in view, HDOP, time to first fix. **Turns green when there is a fix**, amber while searching. Sky view (where each satellite is, colour per system), signal-strength bars. |
| **Time** | Clock set from GPS (aligned to the PPS pulse, < 1 ms) or from the phone. Daily automatic GPS clock sync. Time zones. 12 / 24 h. Keeps time in deep sleep with the 32.768 kHz crystal. |
| **Alarms** | 4 alarms, days of the week, snooze. Wake the watch from deep sleep exactly on time. |
| **Stopwatch & timer** | Stopwatch with laps; countdown timer with presets. Both keep running in deep sleep. Hourly chime. |
| **Activity (MPU-6050)** | Step counter, distance, calories, active minutes, 7-day chart, daily goal with a tune, "time to move" nudge. Raise-to-wake with **calibration to your own gesture** (Settings → Calibrate raise, steps in [docs/06](docs/06-POWER-AND-DEEP-SLEEP.md#raise-to-wake-calibration-12)), wrist flick, spirit level. |
| **Battery** | Voltage, %, charging state, hours-left estimate, **24-hour graph** (percent or voltage). |
| **Location tracking** | Saves your position every 1 / 5 / 15 / 30 / 60 min to flash (~48 000 points) even while the watch deep-sleeps between points. |
| **Bluetooth (NimBLE)** | Android app: **every setting from the phone**, live satellites, journeys, live position + battery + steps, **find my watch (beeps)**, find my phone, download the location log for the map, set the clock and time zone, change the tracking interval, send messages and weather, **firmware update over Bluetooth**. |
| **Sun & moon** | Sunrise, sunset, daylight length, sun position arc, moon phase. |
| **Mini games** | Bee Dash (one-button flyer), Pollen Tilt (tilt to steer), Reflex (reaction time). Best scores saved. |
| **Power** | **Three power modes**: Performance (everything on, no deep sleep), Normal, Low power (just the time; GPS only if the clock could not be set any other way for 3 days). Usage per day (screen-on time, GPS, Bluetooth, sleep) for the app's battery page. Screen off after a few seconds, CPU naps (light sleep), **deep sleep** after a minute with wake-up by button, by raising your wrist, or by timer (alarm, timer, next location point, battery sample). |
| **Sound** | First-power-on melody, alarm / timer / find-me tunes, game sounds, mute, **volume** 10–100 %. |
| **Display** | Brightness, **rotation 0/90/180/270°** (180° = other wrist; the level and tilt game turn with it), 6 theme colours. |
| **GPS demo** | Settings → GPS demo (or the app) makes the watch invent a ride and a sky full of satellites, to try the GPS page, the faces and the app's map indoors. Points logged in demo mode are marked. |

## Button controls

| | Short press | Long press (0.6 s) | Hold (2 s) |
|---|---|---|---|
| **BTN1** (SW1, GPIO0) | Next page | Previous page | Watch face |
| **BTN2** (SW2, GPIO1) | Page action (see below) | Second page action | |
| **Both for 3 s** | Turn the watch **off**. Off: hold both ~3 s to turn **on** (1.4) | | |

When the screen is off, any press only wakes it.

| Page | BTN2 short | BTN2 long |
|---|---|---|
| Watch face | Next face style (analog → digital → hybrid → chrono → info) | Flashlight on/off |
| GPS | Position → Sky → Signals | Save this position to the log now |
| Activity | Today ↔ 7-day chart | |
| Stopwatch | Start / stop | Lap (running) / reset (stopped) |
| Timer | Start / pause | Next preset (stopped) / cancel (running) |
| Alarms | Select next alarm | Edit it (then BTN1 = next field, BTN2 = +1, hold BTN1 = save) |
| Battery | Graph: percent ↔ voltage | |
| Phone | Logging interval Off → 1 → 5 → 15 → 30 → 60 min | Ring my phone |
| Sun & moon | | |
| Level | Set zero | Clear zero |
| Games | Next game | Play (BTN2 = action, hold BTN1 = quit) |
| Settings | Next setting | Change it |

Ringing alarm: **BTN1 = snooze 5 min, BTN2 = stop.** Find-my-watch: any button stops it.

## Quick start

```bash
cd ~/git/BEEWATCH/firmware_full
. ~/esp/esp-idf-v6.1.1/export.sh
idf.py set-target esp32s3               # only the first time
idf.py build
idf.py -p /dev/ttyACM0 flash monitor    # Ctrl+] to leave the monitor
```

The first build downloads LVGL and the display drivers (as in `firmware/`).

## The guides

1. [docs/01-SETUP.md](docs/01-SETUP.md): what to install (same as `firmware/`, plus the Android app tools)
2. [docs/02-FOLDER-STRUCTURE.md](docs/02-FOLDER-STRUCTURE.md): every folder and file, and the flash layout
3. [docs/03-CODE-WALKTHROUGH.md](docs/03-CODE-WALKTHROUGH.md): how the code works, component by component
4. [docs/04-BUILD-FLASH-TEST.md](docs/04-BUILD-FLASH-TEST.md): build, flash, the hardware test checklist, troubleshooting
5. [docs/05-BLUETOOTH-PROTOCOL.md](docs/05-BLUETOOTH-PROTOCOL.md): the Bluetooth service the app talks to
6. [docs/06-POWER-AND-DEEP-SLEEP.md](docs/06-POWER-AND-DEEP-SLEEP.md): power states, wake-up sources, battery life
7. [docs/07-FEATURES.md](docs/07-FEATURES.md): the plan's full feature list, what is done and what is next
8. **[docs/08-WHATS-NEW.md](docs/08-WHATS-NEW.md): every update (1.1, 1.2, 1.3) explained in plain language: what changed, why, and how it works. Start here if you are not a programmer.**

## Versions used

| Thing | Version |
|---|---|
| ESP-IDF | v6.1.1 |
| LVGL | 9.6.0 |
| esp_lvgl_port | 2.9.3 |
| esp_lcd_gc9a01 | 2.0.4 |
| Bluetooth stack | NimBLE (inside ESP-IDF) |
| Chip | ESP32-S3FH4R2 (4 MB flash, 2 MB PSRAM) |
