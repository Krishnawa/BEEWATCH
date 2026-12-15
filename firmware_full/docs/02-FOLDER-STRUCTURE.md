# 02 – What is in the `firmware_full/` folder

```
firmware_full/
├── CMakeLists.txt            ← "this is an ESP-IDF project called beewatch_full"
├── sdkconfig.defaults        ← chosen chip settings: PSRAM, power saving, Bluetooth, LVGL fonts
├── partitions.csv            ← how the 4 MB flash is divided (see below)
├── README.md                 ← overview, controls, quick start
│
├── main/                     ← THE WATCH APPLICATION
│   ├── main.c                ← start-up, wake-up reason, the central event loop
│   ├── app.h                 ← the list of events every part can post
│   ├── power.c / .h          ← screen timeout, deep sleep, wake-up sources
│   ├── clockapps.c / .h      ← alarms, countdown timer, stopwatch, hourly chime
│   ├── logger.c / .h         ← location logging every N minutes, daily GPS clock sync
│   └── ui/                   ← every screen, one file each
│       ├── ui.h              ← what main.c may call
│       ├── ui_priv.h         ← shared by the pages: colours, fonts, helpers
│       ├── ui_core.c         ← page list, navigation, toasts, alarm/find/message covers, splash
│       ├── page_face.c       ← analog / digital / hybrid watch faces, flashlight
│       ├── page_gps.c        ← position, sky view, signal bars
│       ├── page_activity.c   ← steps ring, 7-day chart
│       ├── page_stopwatch.c, page_timer.c, page_alarms.c
│       ├── page_battery.c    ← battery % and the 24 h graph
│       ├── page_phone.c      ← Bluetooth state, logging interval, find my phone
│       ├── page_sun.c        ← sunrise / sunset / moon
│       ├── page_level.c      ← spirit level
│       ├── page_games.c      ← Bee Dash, Pollen Tilt, Reflex
│       └── page_settings.c
│
├── components/               ← ONE FOLDER PER PART OF THE WATCH
│   ├── board/                ← board_pins.h: every GPIO number (from firmware/, completed)
│   ├── display/              ← GC9A01 + backlight + LVGL start (from firmware/, + panel sleep)
│   ├── buttons/              ← debounced SW1/SW2 (from firmware/, unchanged)
│   ├── buzzer/               ← melodies on GPIO2, played by a background task
│   ├── motion/               ← MPU-6050: 50 Hz sampling, steps, gestures, deep-sleep watcher
│   ├── gnss/                 ← RYS8830: power, commands, NMEA parser, PPS clock sync
│   ├── battery/              ← ADC voltage, %, charger pin, 24 h history
│   ├── timekeeper/           ← clock, time zone, time source; sunrise/sunset/moon maths
│   ├── storage/              ← settings + alarms (NVS) and the location log (FAT file)
│   └── ble/                  ← Bluetooth service for the app, firmware update over BLE
│
├── docs/                     ← these guides
├── managed_components/       ← (generated) LVGL etc., downloaded by the build
├── build/                    ← (generated) compiled output: build/beewatch_full.bin
└── sdkconfig                 ← (generated) all settings, made from sdkconfig.defaults
```

## Who may use whom

Arrows mean "uses". Components never use `main/`; only `main/` knows about
the UI. That keeps every component testable on its own.

```
main  ──► ui pages ──► (reads) gnss, motion, battery, timekeeper, storage, ble
  │
  ├──► power ──► display, motion, battery, gnss, ble, buzzer
  ├──► clockapps, logger ──► storage, gnss, timekeeper
  └──► every component's init()

ble ──► storage, gnss, timekeeper, battery, motion      (to build the status message)
gnss, motion, battery ──► board, storage, timekeeper
```

## The flash layout (`partitions.csv`)

The ESP32-S3FH4R2 has 4 MB of flash inside the chip:

| Name | Size | What for |
|---|---|---|
| (bootloader) | 32 KB | starts the chip, picks which app to run |
| `nvs` | 24 KB | settings, alarms, step history, battery history, game scores |
| `otadata` | 8 KB | which of the two app slots is the current one |
| `phy_init` | 4 KB | radio calibration |
| `ota_0` | 1.5 MB | app slot A |
| `ota_1` | 1.5 MB | app slot B: a Bluetooth update is written here, then we switch |
| `coredump` | 64 KB | crash report (read it with `idf.py coredump-info`) |
| `storage` | 832 KB | FAT file system: the location log `/data/track.bin` |

Why two app slots? An update over Bluetooth writes into the slot we are NOT
running from. If the update is interrupted, or the new firmware crashes before
it says "I am fine", the bootloader simply starts the old one again.

## Memory that survives deep sleep

Variables marked `RTC_DATA_ATTR` live in the chip's 8 KB of RTC memory, which
stays powered in deep sleep. We keep there: today's steps, the battery
history, the stopwatch / timer / alarm state, the logger schedule, the last
GPS position. Everything important is also copied to flash (NVS) regularly, so
removing the battery loses at most the last hour.
