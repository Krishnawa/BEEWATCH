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
| `07` | SKY | notify | binary satellite list, every 2 s while subscribed (1.1+) |
| `08` | CONFIG | read, notify | JSON with every setting; sent again after any change (1.1+) |
| `09` | POWER | notify | battery history and power usage, after the `POWER` command (1.2+) |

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
| `crs`, `sim` | course over ground (°, 0 = north), 1 = data comes from the GPS demo |
| `tmp` | (1.3+) temperature of the motion-sensor chip inside the watch, °C, -99 = unknown. **Not the air**: it is warmed by the wrist and the electronics |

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
| `SET <key> <value>` | change one setting, keys in the CONFIG table below, e.g. `SET face 3`. Saved at once; CONFIG is notified again |
| `GET CFG` | send CONFIG again |
| `POWER` | send the battery history and per-day usage on POWER (1.2+) |
| `CAL RAISE` | open the raise-to-wake calibration on the watch; progress comes as events (1.2+) |
| `CAL CLEAR` | forget the calibration, back to the standard detector |
| `SIM ON` / `SIM OFF` | GPS demo: the watch invents a ride (real receiver off) to try screens indoors; not kept after a restart |
| `REBOOT` | restart the watch. 1.4+: answers `REBOOTING` on EVENT, saves the step count, shows "Restarting", then restarts |
| `SHUTDOWN` | (1.4+) turn the watch off; answers `SHUTTING DOWN` on EVENT. Only holding both buttons turns it on again ([06](06-POWER-AND-DEEP-SLEEP.md)) |

## CONFIG (JSON, 1.1+)

`{"bri":60,"face":0,"acc":0,"tmo":8,"dslp":60,"tz":330,"ble":1,"raise":1,"rsens":1,"chime":0,"mute":0,"h24":1,"gsync":1,"goal":8000,"trk":0,"hgt":170,"wgt":65,"vol":80,"rot":0,"sim":0,"pwr":0,"fps":0,"eco":0,"spi":0}`

| Key | Meaning | Range |
|---|---|---|
| `bri` | brightness % | 5–100 |
| `face` | 0 analog, 1 digital, 2 hybrid, 3 chrono, 4 info (3 was "adventure" before 1.3) | 0–4 |
| `acc` | theme colour: 0 honey, 1 sky, 2 mint, 3 pink, 4 violet, 5 teal | 0–5 |
| `tmo` | screen timeout, s | 3–120 |
| `dslp` | deep sleep after screen-off, s (0 = never) | 0–3600 |
| `tz` | time zone, minutes from UTC | -720–840 |
| `ble` | Bluetooth: 0 off, 1 auto, 2 always | 0–2 |
| `raise`, `rsens` | raise to wake on/off; sensitivity 0 low, 1 normal, 2 high | |
| `chime`, `mute`, `h24`, `gsync` | hourly chime, mute, 24-hour clock, daily GPS clock sync (0/1) | |
| `goal`, `hgt`, `wgt` | step goal, height cm, weight kg | |
| `trk` | location logging interval, s (0 = off, min 10) | |
| `vol` | buzzer volume % | 10–100 |
| `rot` | screen rotation in quarter turns (2 = 180°, for the other wrist) | 0–3 |
| `sim` | GPS demo running (read-only here; use `SIM ON/OFF`) | |
| `pwr` | power mode: 0 normal, 1 performance, 2 low power | 0–2 |
| `fps` | (1.3+) FPS counter on the watch screen, 0/1 | |
| `eco` | (1.3+) animation: 0 smooth (CPU at full speed while the screen is on), 1 eco. Low power mode always behaves as eco | |
| `spi` | (1.3+) screen link: 0 = 80 MHz (fast), 1 = 40 MHz (safe). **The watch restarts** after this one changes (answers `RESTARTING` on EVENT first) | |

## SKY (binary, 1.1+)

`[count]` then `count` × 7 bytes: `system, prn, elevation (int8, °), azimuth (uint16 LE, °), snr (dB-Hz), used (0/1)`.
Systems: 0 GPS, 1 GLONASS, 2 Galileo, 3 BeiDou, 4 QZSS, 5 SBAS. At most 34
satellites per packet (MTU 247).

## LOG (binary, little-endian)

Each notification: `uint32 first_index` followed by up to 14 records of 16 bytes:

| Offset | Type | Field |
|---|---|---|
| 0 | uint32 | UTC seconds |
| 4 | int32 | latitude × 10⁷ |
| 8 | int32 | longitude × 10⁷ |
| 12 | int16 | altitude (m) |
| 14 | uint8 | satellites used (bit 7 set = recorded during the GPS demo) |
| 15 | uint8 | HDOP × 10 |

The end is marked by one notification of 8 bytes: `0xFFFFFFFF` then `uint32 total`.
The app remembers how many points it already has and asks `LOG <that number>`
next time, so only new points travel.

## EVENT (text)

`FINDPHONE` (ring the phone), `FOUND` (watch user stopped find-me),
`LOG CLEARED`, `OTA READY`, `OTA OK`, `OTA FAIL`, `ERR ...`,
`CAL START`, `CAL 1/3` … `CAL 3/3`, `CAL DONE`, `CAL FAILED`, `CAL CLEARED`.

## POWER (binary, 1.2+)

After `POWER` the watch sends, little-endian:

| First byte | Packet |
|---|---|
| `1` | usage of one day: `[1][index]` + 40 bytes: `day` (local days since 1970), `screen_s`, `bri_sum` (brightness % × s), `awake_s`, `deep_s`, `gps_s`, `ble_s`, `adv_s`, `buzz_s` (all uint32), `wakes` (uint16), `mode`, pad. Index 0 = today, up to 7 days |
| `2` | battery history: `[2][n]` + n × 8 bytes: `utc` uint32, `mv` uint16, `percent`, `charging` (oldest first, 1 point per 10 min, last 24 h) |
| `3` | end + now: `[3][mode][percent][charging]`, `mv` uint16, `hours_left` int16, `drain` %/h × 100 uint16 |

## Firmware update over Bluetooth

1. App writes `OTA BEGIN <size of beewatch_full.bin>` → watch answers `OTA READY`.
2. App writes the file in chunks (≤ MTU − 3 bytes) to OTA, **with response**
   (so it never sends faster than the watch writes flash).
3. App writes `OTA END` → watch checks the image, answers `OTA OK` and restarts
   into the new firmware. If the new firmware fails to start, the watch rolls
   back to the old one automatically.

The file to send is `firmware_full/build/beewatch_full.bin`.
