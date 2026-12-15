# 03 – How the code works

Read [../../firmware/docs/03-CODE-WALKTHROUGH.md](../../firmware/docs/03-CODE-WALKTHROUGH.md)
first: it explains `app_main`, LVGL, the display and the buttons. This guide
covers everything that `firmware_full` adds.

## The big picture: tasks and one letterbox

FreeRTOS runs several **tasks** side by side. Each hardware part has its own:

| Task | File | Core | What it does |
|---|---|---|---|
| `main` | main/main.c | any | the event loop: reacts to every event, once a second runs alarms, logger, power |
| LVGL | (esp_lvgl_port) | 1 | draws the screen, runs page `update()` 5×/s and game loops |
| `motion` | components/motion/motion.c | 0 | reads the MPU-6050 50×/s, counts steps, detects gestures |
| `gnss` | components/gnss/gnss.c | 0 | UART to the RYS8830: commands, NMEA, PPS clock sync |
| `battery` | components/battery/battery.c | any | measures every 30 s, watches the charger pin |
| `buzzer` | components/buzzer/buzzer.c | any | plays melodies note by note |
| NimBLE host + `ble_work` | components/ble/ble.c | 0 | Bluetooth protocol; status messages, log download, commands |
| `btn_fwd` + esp_timer | main.c, buttons.c | any | button debouncing every 10 ms |

The tasks never change the screen themselves. They **post an event** into one
queue (`app_post()` in `app.h`), and the main loop handles events one at a
time. Example, "the phone wants the watch to beep":

```
phone writes "FIND"  →  ble.c run_command()  →  on_ble(BLE_EVT_FIND_START)  (main.c)
  →  app_post(APP_EVT_FIND_START)  →  main loop handle_event()
  →  open_overlay(OVL_FIND) + buzzer_play(TUNE_FIND)
```

Data goes the other way through **getters** that copy a snapshot under a
lock: `gnss_get()`, `motion_get()`, `activity_get()`, `battery_get()`. The UI
pages call them from their `update()` function.

## Start-up (`main.c`, `app_main`)

1. `power_wake_reason()`: power-on, button, motion, or timer?
2. Power management: the CPU may drop to 80 MHz and nap between tasks.
3. Settings (NVS), clock + time zone, buzzer, the location-log file system,
   alarms/timer/stopwatch state.
4. Display (backlight off), then motion sensor, battery, GNSS, Bluetooth, logger.
5. Screen or not?
   - power-on: splash + the first-power-on melody, then the watch face
   - button: screen on
   - motion: screen on only if the watch is facing you (raise-to-wake)
   - timer: stay dark ("headless"), do the job (alarm rings → screen on;
     location point → GNSS on, save, off), then sleep again
6. `esp_ota_mark_app_valid_cancel_rollback()`: "this firmware works".
7. The event loop.

## The components

### `buzzer`
LEDC timer 1 makes a square wave on GPIO2; frequency = pitch. A melody is an
array of `{Hz, ms}`. The task waits on its queue *with the note length as the
timeout*, so a new tune interrupts the old one immediately. Alarm, timer and
find-me tunes repeat (up to 2 minutes) and play even when muted.

### `motion` (MPU-6050)
- `mpu6050.c`: register access with ESP-IDF's new `i2c_master` driver.
  Awake: 50 Hz, ±4 g, ±500 °/s. Deep sleep: "cycle mode" (accelerometer
  only, 5 Hz, ~10 µA) with the motion interrupt on GPIO13 **active low**
  (so it can share the "any pin low" wake-up with the buttons).
- `motion.c`: pitch / roll, **steps** (smoothed acceleration rising 0.12 g
  above a slow baseline; steps only count after 4 in a walking rhythm),
  **raise** (screen turned up within half a second), **flick** (fast twist),
  daily history (7 days), goal and inactivity events. Today's numbers live in
  RTC memory and are saved to NVS before deep sleep.
- If the sensor is mounted differently on your board, change
  `MOTION_FACE_AXIS` / `MOTION_FACE_SIGN` in `motion.h`.

### `gnss` (RYS8830)
- Several "users" can need the receiver (GPS page, logger, daily clock sync,
  the phone); it is powered while any of them asks (`gnss_request()`).
- Start-up commands: `@GSTP`, `@GTIM` (our UTC time), `@GPOS` (last position),
  `@GNS 0x8F` (GPS+GLONASS+SBAS+QZSS+Galileo), `@BSSL 0x2D` (GGA+GSA+GSV+RMC),
  `@GPPS 1`, `@GSR` (hot start). Power-off: `@GSTP`, `@BUP` (save for next
  time), then GPIO5 low. Every command waits for its `[XXX] Done`.
- `nmea.c` checks the checksum, splits fields (keeping empty ones), and fills
  position, altitude, HDOP/PDOP, the satellite table (system, number,
  elevation, azimuth, signal) and which satellites are used.
- **Clock sync**: the PPS interrupt stores the exact microsecond each UTC
  second starts; when the RMC sentence for that second arrives, the clock is
  set to that second plus the time elapsed since the pulse.
- All command details: `Arduino/LCD_GPS_time/GNSS_COMMANDS.md`.

### `battery`
Switch the divider on (GPIO36), take 16 ADC samples with the chip's factory
calibration, switch it off, ×2. Percent from a Li-ion voltage table. Every
10 minutes one point goes into a 144-point (24 h) ring buffer for the graph.
The "hours left" estimate uses the drop since the last unplugging.

### `timekeeper`
Wraps the C clock: time zone as minutes from UTC → POSIX `TZ` string, remembers
where the time came from (GNSS / phone / build time) and when. `astro.c`
computes sunrise / sunset (NOAA equation) and the moon phase.

### `storage`
- `settings.c`: the `settings_t` struct and 4 alarms as NVS blobs, plus
  `storage_save_blob()` / `storage_load_blob()` for other components.
- `tracklog.c`: mounts the FAT partition at `/data` and appends 16-byte
  `track_point_t` records to `/data/track.bin` (time, lat×10⁷, lon×10⁷,
  altitude, satellites, HDOP). When full, the oldest half is dropped.

### `ble`
NimBLE GATT server with one custom service (see
[05-BLUETOOTH-PROTOCOL.md](05-BLUETOOTH-PROTOCOL.md)). Access callbacks only
copy data; the `ble_work` task runs commands, sends the status JSON every 2 s
to a subscribed phone, and streams the log. `ble_ota.c` writes firmware
updates into the other OTA slot.

## `main/` helpers

- **`power.c`**: screen timeout (Settings), keeps the screen on for games,
  alarms, find-me and the flashlight; decides when deep sleep is allowed and
  sets the wake-up sources. Details: [06-POWER-AND-DEEP-SLEEP.md](06-POWER-AND-DEEP-SLEEP.md).
- **`clockapps.c`**: stopwatch and timer are stored as *real-time-clock
  timestamps*, not counters, so they keep going through deep sleep. Alarms
  are compared once per minute; `clockapps_next_wake()` tells the power
  manager when to wake up.
- **`logger.c`**: interval reached → GNSS on → wait for a 3D fix with HDOP < 4
  held for 5 s (max 2 min) → save → GNSS off. Short intervals (< 3 min) keep
  the receiver on. Also the daily "set the clock from GPS" job.

## The UI (`main/ui/`)

Each page is a `ui_page_t` with `build / enter / leave / update / button /
awake` functions (see `ui_priv.h`). `ui_core.c` builds a page the first time
it is shown, slides between pages, shows the page dots, toasts and the
full-screen covers (alarm, timer, find-me, phone message).

To **add a page**: copy `page_level.c`, rename the `ui_page_t`, declare it in
`ui_priv.h`, and add it to the `PAGES[]` list in `ui_core.c`.

LVGL rule (same as in `firmware/`): from `main.c`, wrap every UI call in the
LVGL lock (`UI(...)` macro). Page callbacks are already called with the lock held.
