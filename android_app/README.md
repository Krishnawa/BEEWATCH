# BEEWATCH Android app

A native Kotlin app (Jetpack Compose + OpenStreetMap) that connects to the
watch over Bluetooth Low Energy. It talks to the firmware in
[`../firmware_full/`](../firmware_full/) using the protocol in
[`../firmware_full/docs/05-BLUETOOTH-PROTOCOL.md`](../firmware_full/docs/05-BLUETOOTH-PROTOCOL.md).

## What it does

| Tab | |
|---|---|
| **Watch** | Connection state, a **live copy of the watch face** (same layout, same numbers, ticking at full frame rate), battery and steps gauges, a GPS card that **turns green when the watch has a fix** (coordinates, altitude, speed, satellites, HDOP), **Find watch** (the watch rings), Sync track, Live GPS, Send weather, send a message to the watch |
| **Journeys** | Your location log cut into **journeys**: a new one starts after a pause of more than 30 minutes (no points, or standing in one place). Grouped by day with full date and year, a route thumbnail, distance, time, average speed and climb. **Tap a journey for its own page**: map, start and end time, max speed, altitude range, elevation and speed charts, every point with date, time, coordinates and altitude, and **export as GPX or CSV (Excel)**. Today's journeys and the watch's live position on a map at the top. |
| **Sky** | **Live satellites around an animated, spinning Earth**: you are a pulsing beacon, each satellite sits where the watch sees it (azimuth / elevation), coloured by system, with animated signal lines to the ones used for the fix. Speed, altitude, compass heading, satellites, accuracy (HDOP, rated excellent / good / moderate / poor), coordinates. Satellites are named by system and number (**GPS 7, GLONASS 4, Galileo 11, QZSS 2, SBAS 127**; the ID the GPS module sent is shown in grey when it differs, e.g. GLONASS 4 = ID 68). **Signal strength now** (C/N0 in dB-Hz per satellite, strongest first, used vs only tracked) and **signal over time**: every satellite's dB-Hz plus the average of the 4 strongest, over 2 / 5 / 10 / 30 minutes, tap a satellite to pick it out, Clear to start a new antenna comparison. A legend explains the numbers: dB-Hz higher is better (above 40 strong, 30-40 fine, below 25 weak); HDOP lower is better (under 1 excellent, 1-2 good, 2-5 moderate, above 5 poor). Turns the watch's GPS on while open. Shows a preview when no watch is connected. |
| **Battery** | **Charge and discharge curve** (24 h / 3 / 7 / 30 days; green = charging, amber = discharging; % or volts), time left (measured from the curve), how long a full charge lasts, drain %/h, recent charging sessions, **screen-on time** and **what uses the battery** today (screen, GPS, awake, deep sleep, Bluetooth, buzzer, in estimated mAh), the last days as bars, and the **power mode** picker (Performance / Normal / Low power) with the estimated battery life of each. The phone keeps every battery reading, so the curve goes back further than the watch's 24 h. |
| **Settings** | **Every watch setting**, power mode, **raise-to-wake calibration** (step-by-step instructions; the steps run on the watch): watch face (five ticking previews plus a **live copy of the face on your wrist**), smoothness (Smooth / Eco), FPS counter on the watch, display link speed (80 / 40 MHz), theme colour, brightness, screen rotation, timeout, 24 h, raise to wake and its sensitivity, mute, volume, hourly chime, deep sleep, Bluetooth mode, logging interval, daily GPS clock sync, GPS demo, step goal, height, weight |
| **Tools** | Save position now, download, set the clock, **"Check GitHub"**: updates the watch firmware over Bluetooth, and **updates this app** (downloads the new APK and opens Android's installer: you tap Install, your data stays), raw GNSS commands, **Watch power: Restart watch / Turn watch off** (1.4, asks first), clear logs, forget the watch |

In the background a small service keeps the connection, downloads new points
and refreshes the weather every 15 minutes, and rings the phone when you
press "find my phone" on the watch (Phone page, hold BTN2).

The watch logs positions **by itself** every interval, even in deep sleep, so
the phone does not have to be nearby: the next sync brings all new points.
Points are kept on the phone (app storage, `track.bin`) with their full UTC
time stamp, so date, time and year are always known.

## Get the app on your phone

**From the Releases page (easiest):** github.com/Krishnawa/BEEWATCH →
**Releases** → newest → download `beewatch-app.apk` on the phone → open it
(Android asks once to allow installs from your browser).

**From any build:** Repository → **Actions** → **Android app** → newest green
run → **Artifacts** → `beewatch-app` → unzip → install `app-release.apk`.

**With Android Studio:** File → Open → this `android_app` folder → wait for
Gradle → connect the phone (USB debugging on) → ▶ Run.

All builds are signed with the same key (`app/beewatch-sideload.keystore`), so
a new version installs **over** the old one and your journeys stay. That key is
in the public repo: fine for your own phone, but make a private key before
ever publishing on Google Play. (Version 1.0.0 was signed with a random key:
uninstall it once before installing 1.1.0.)

## First connection

1. Open the app, allow Bluetooth (and notifications).
2. Wake the watch and go to its **Phone** page (it then advertises for sure).
3. Tap **Connect**. The app finds "BEEWATCH", remembers it, sets the watch's
   clock and time zone, and the watch plays a short tune.

If the watch is in deep sleep, the app waits and reconnects by itself when
the watch wakes up and advertises again (Settings → Bluetooth "Auto": while
the screen is on and 2 minutes after; "Always on": all the time, more battery).

## Code tour

| File | What it is |
|---|---|
| `Protocol.kt` | UUIDs, the STATUS and CONFIG JSON, the 16-byte log record, the SKY satellite list |
| `Journeys.kt` | cuts the log into journeys (30-min pause rule), distance, speeds, climb |
| `Updater.kt` | newest GitHub release: firmware .bin for the watch, the APK and installing it |
| `BatteryRepository.kt` | every battery reading and the usage per day (`battery.bin`) |
| `PowerModel.kt` | currents per part, mAh, battery life per power mode, measured drain |
| `SignalHistory.kt` | the last 30 min of satellite signal strengths for the Sky tab's graph |
| `WatchLink.kt` | scanning, connecting, one-at-a-time GATT operations, log download, OTA |
| `TrackRepository.kt` | the phone's copy of the track (`track.bin`), GPX and CSV export |
| `WatchService.kt` | foreground service: stays connected, syncs every 15 min |
| `Ringer.kt` | "find my phone" alarm sound + notification |
| `Weather.kt` | current weather from Open-Meteo (no API key) |
| `ui/` | the six tabs (`WatchScreen`, `JourneysScreen`, `SkyScreen`, `BatteryScreen`, `SettingsScreen`, `ToolsScreen`), the map (`MapScreen.kt` = `TrackMap`) and the theme |

## Tests

`./gradlew test` draws every screen on the PC (Robolectric, no phone needed) and
fails if any of them crashes: the Sky page with no watch, no data yet, satellites
but no fix, a fix, recorded signals, Clear and the time windows; the other five
tabs; and the "needs Bluetooth permission" page. The tests are in
`app/src/test/` and are not part of the app.

Versions: Kotlin 2.0.21, Android Gradle Plugin 8.7.3, Gradle 8.11.1,
Compose BOM 2024.12.01, osmdroid 6.1.20, min Android 8.0, target Android 15.
