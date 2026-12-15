# BEEWATCH Android app

A native Kotlin app (Jetpack Compose + OpenStreetMap) that connects to the
watch over Bluetooth Low Energy. It talks to the firmware in
[`../firmware_full/`](../firmware_full/) using the protocol in
[`../firmware_full/docs/05-BLUETOOTH-PROTOCOL.md`](../firmware_full/docs/05-BLUETOOTH-PROTOCOL.md).

## What it does

| Tab | |
|---|---|
| **Watch** | Connection state, battery and steps gauges, a GPS card that **turns green when the watch has a fix** (coordinates, altitude, speed, satellites, HDOP), **Find watch** (the watch rings), Sync track, Live GPS, Send weather, send a message to the watch |
| **Map** | The downloaded location log on an OpenStreetMap map: glowing track line, a dot per point (tap for time, altitude, satellites), start (blue) and latest (green) points, the watch's live position. Filters Today / 24 h / 7 days / All, total distance, **export GPX** |
| **Tools** | Logging interval (Off, 1, 5, 15, 30, 60 min), save position now, set the clock, **firmware update over Bluetooth**, raw GNSS commands, clear logs, forget the watch |

In the background a small service keeps the connection, downloads new points
and refreshes the weather every 15 minutes, and rings the phone when you
press "find my phone" on the watch (Phone page, hold BTN2).

The watch logs positions **by itself** every interval, even in deep sleep, so
the phone does not have to be nearby: the next sync brings all new points.

## Get the app on your phone

**Without installing anything:** every push builds an APK on GitHub.
Repository → **Actions** → **Android app** → newest green run → **Artifacts**
→ `beewatch-app-debug` → unzip → copy `app-debug.apk` to the phone → open it
(Android asks once to allow installs from your file manager / browser).

**With Android Studio:** File → Open → this `android_app` folder → wait for
Gradle → connect the phone (USB debugging on) → ▶ Run.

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
| `Protocol.kt` | UUIDs, the STATUS JSON, the 16-byte log record |
| `WatchLink.kt` | scanning, connecting, one-at-a-time GATT operations, log download, OTA |
| `TrackRepository.kt` | the phone's copy of the track (`track.bin`), GPX export |
| `WatchService.kt` | foreground service: stays connected, syncs every 15 min |
| `Ringer.kt` | "find my phone" alarm sound + notification |
| `Weather.kt` | current weather from Open-Meteo (no API key) |
| `ui/` | the three screens and the theme |

Versions: Kotlin 2.0.21, Android Gradle Plugin 8.7.3, Gradle 8.11.1,
Compose BOM 2024.12.01, osmdroid 6.1.20, min Android 8.0, target Android 15.
