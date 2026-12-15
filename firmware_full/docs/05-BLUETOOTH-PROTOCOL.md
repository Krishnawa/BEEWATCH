# 05 – The Bluetooth protocol (watch ↔ app)

The watch is a Bluetooth Low Energy **peripheral** named `BEEWATCH`. It offers
one custom GATT service. The Android app (and anything else, e.g. the
"nRF Connect" app for testing by hand) talks to it like this.

## UUIDs

All share the base `be0e000X-8a3c-4f1e-9b6a-6d2f3c5a7e10`:

| X | Name | Properties | Content |
|---|---|---|---|
| `01` | **service** | | |
| `02` | STATUS | read, notify | JSON, sent every 2 s while subscribed |
| `03` | COMMAND | write, write without response | UTF-8 text command |
| `04` | LOG | notify | binary location-log records |
| `05` | EVENT | notify | UTF-8 text events from the watch |
| `06` | OTA | write | firmware image chunks |

Ask for a 247-byte MTU after connecting (the STATUS JSON is ~220 bytes).

## STATUS (JSON)

```json
{"t":1765770000,"tz":330,"bat":87,"mv":4012,"chg":0,
 "gps":4,"lat":12.971599,"lon":77.594563,"alt":920,"spd":0.0,
 "sats":9,"view":23,"hdop":0.9,"steps":4523,
 "log":1234,"trk":300,"fw":"1.0.0","ota":-1}
```

| Key | Meaning |
|---|---|
| `t`, `tz` | watch UTC time (s) and time-zone offset (min) |
| `bat`, `mv`, `chg` | battery %, millivolts, 1 = charging |
| `gps` | 0 off, 1 starting, 2 searching, 3 = 2D fix, 4 = 3D fix |
| `lat`, `lon`, `alt`, `spd` | last position (°, °, m, km/h) |
| `sats`, `view`, `hdop` | satellites used / in view, HDOP |
| `steps` | steps today |
| `log`, `trk` | points in the location log, logging interval (s, 0 = off) |
| `fw`, `ota` | firmware version, update progress % (-1 = none) |

## COMMANDS (text)

| Command | What happens |
|---|---|
| `TIME <utc> <tz_min>` | set the clock (seconds since 1970) and time zone, e.g. `TIME 1765770000 330` |
| `FIND` / `FIND STOP` | find my watch: ring + "Here I am!" / stop |
| `TRACK <seconds>` | location logging interval, `0` = off (min 10 s) |
| `GPS ON` / `GPS OFF` | keep the GNSS on for live tracking in the app |
| `LOG <index>` | send log records from `index` (0 = oldest) on LOG |
| `LOG CLEAR` | delete the log (answers `LOG CLEARED` on EVENT) |
| `MARK` | save the current position now |
| `NOTIFY <text>` | show a message on the watch with a chime |
| `WEATHER <temp_c> <wmo_code> <text>` | e.g. `WEATHER 27 3 Partly cloudy`; shown on the face |
| `HINT <lat> <lon>` | rough position from the phone for a faster first GPS fix |
| `GNSS <raw>` | send a raw RYS8830 command, e.g. `GNSS @GCD` (cold start) |
| `OTA BEGIN <size>` / `OTA END` / `OTA ABORT` | firmware update, see below |
| `REBOOT` | restart the watch |

## LOG (binary, little-endian)

Each notification: `uint32 first_index` followed by up to 14 records of 16 bytes:

| Offset | Type | Field |
|---|---|---|
| 0 | uint32 | UTC seconds |
| 4 | int32 | latitude × 10⁷ |
| 8 | int32 | longitude × 10⁷ |
| 12 | int16 | altitude (m) |
| 14 | uint8 | satellites used |
| 15 | uint8 | HDOP × 10 |

The end is marked by one notification of 8 bytes: `0xFFFFFFFF` then `uint32 total`.
The app remembers how many points it already has and asks `LOG <that number>`
next time, so only new points travel.

## EVENT (text)

`FINDPHONE` (ring the phone), `FOUND` (watch user stopped find-me),
`LOG CLEARED`, `OTA READY`, `OTA OK`, `OTA FAIL`, `ERR ...`.

## Firmware update over Bluetooth

1. App writes `OTA BEGIN <size of beewatch_full.bin>` → watch answers `OTA READY`.
2. App writes the file in chunks (≤ MTU − 3 bytes) to OTA, **with response**
   (so it never sends faster than the watch writes flash).
3. App writes `OTA END` → watch checks the image, answers `OTA OK` and restarts
   into the new firmware. If the new firmware fails to start, the watch rolls
   back to the old one automatically.

The file to send is `firmware_full/build/beewatch_full.bin`.
