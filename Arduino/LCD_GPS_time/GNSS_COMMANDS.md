# RYS8830 GNSS: commands and terms

A plain-language guide to the Reyax RYS8830 (Sony CXD5605 inside) on BEEWATCH MK2.
Everything here comes from `Datasheet/RYS8830/RYS8830_RYS8833_Software_Guide.pdf`
and `RYS8830.pdf` in this repo.

## How talking to the module works

- The ESP32 and the module talk over UART at **115200 baud, 8N1** (ESP32 TX = GPIO17, RX = GPIO18).
- You send **commands** that start with `@`. Every command ends with **CR LF** (`\r\n`).
  Arguments are separated by **spaces**: `@GNS 0x8F`, not `@GNS0x8F`.
- The module answers each command with `[XXX] Done` (for example `[GNS] Done`),
  or with an error code (see the table at the end). Wait for the answer before sending the next command.
- Without any command, the module streams **NMEA sentences**: text lines starting with `$`,
  one set per second, which carry time, position, speed and satellite information.
- Numbers can be decimal (`47`) or hexadecimal with `0x` (`0x2F`). Both mean the same thing.

## Terms you need

| Term | Meaning |
| --- | --- |
| GNSS | Global Navigation Satellite System: the general name. GPS is one of them |
| Constellation | One satellite system: GPS (USA), GLONASS (Russia), Galileo (EU), BeiDou (China), QZSS (Japan, regional) |
| SBAS | Satellite-Based Augmentation System (WAAS, EGNOS, GAGAN in India). Sends corrections that improve accuracy |
| Fix | The module has worked out a position. **2D fix** = latitude and longitude only (3 satellites). **3D fix** = also altitude (4+ satellites) |
| TTFF | Time To First Fix: how long from start until the first position |
| Cold start | Starts knowing nothing. Slowest TTFF (tens of seconds to minutes) |
| Warm start | Knows rough time, position and the almanac, but needs fresh ephemeris |
| Hot start | Knows time, position, ephemeris and TCXO offset. Fastest TTFF (a few seconds) |
| Almanac | Coarse orbit data for all satellites, valid for weeks. Tells the receiver which satellites should be in the sky |
| Ephemeris | Precise orbit data for each satellite, valid for about 4 hours. Needed to compute a position |
| TCXO offset | Measured error of the module's own crystal oscillator. Knowing it speeds up the search for satellites |
| Backup data | Position + ephemeris + almanac + TCXO offset. Saved to the module's flash with `@BUP` so the next start can be hot |
| AEP | Autonomous Ephemeris Prediction: the module predicts future orbits itself, so later starts stay fast even after the ephemeris expires |
| 1PPS | One Pulse Per Second: a pin (our GPIO7) that pulses exactly at the start of each UTC second. Used for very accurate time |
| NMEA | The text format of the `$...` sentences (NMEA 0183 v4.10) |
| Talker ID | The 2 letters after `$`: `GP` = GPS only, `GL` GLONASS, `GA` Galileo, `BD` BeiDou, `GQ` QZSS, **`GN` = combined systems** |
| Sentence type | The 3 letters after the talker ID: `GGA`, `RMC`, `GSA`... Parse by these, not by the talker |
| Checksum | `*hh` at the end of each sentence: XOR of all characters between `$` and `*`, in hex. Rejects corrupted lines |
| HDOP / PDOP / VDOP | Dilution Of Precision: how good the satellite geometry is. Below 1 is excellent, 1 to 2 good, over 5 poor |
| C/N0 (SNR) | Signal strength of a satellite in dB-Hz (GSV sentence). Above about 35 is strong |
| Idle / Exec | Module states. **Idle** = powered, not positioning. **Exec** = positioning. Many settings work only in Idle |
| Sleep 0 / 1 / 2 | Module low-power states. On this board the GPS power switch (GPS_EN) is better: it draws 0 µA |

## All 36 commands

"Idle only" means: send `@GSTP` first and wait for `[GSTP] Done`.

### Start, stop and state

| Command | What it does | Example | Notes |
| --- | --- | --- | --- |
| `@GSR` | Hot start, fastest first fix | `@GSR` | Falls back to warm or cold start by itself if hot start is not possible |
| `@GSP` | Hot start, more accurate first fix | `@GSP` | About 1 s slower than `@GSR`; same afterwards |
| `@GCD` | Cold start | `@GCD` | Forgets everything. Use for testing TTFF |
| `@GSTP` | Stop positioning, go to Idle | `@GSTP` | Send before any Idle-only command |
| `@SLP n` | Go to Sleep 0, 1 or 2 | `@SLP 1` | Sleep 0 keeps everything; 1 keeps backup RAM; 2 keeps only the RTC. On BEEWATCH, RTC_CLK_IN is grounded, so prefer cutting power with GPS_EN |
| `@WUP` | Wake up from sleep to Idle | `@WUP` | Repeat until `[WUP] Done` arrives |
| `@VER` | Firmware version | `@VER` | Answers with a plain string, not `[VER] Done` |

### What to track and what to output

| Command | What it does | Example | Notes |
| --- | --- | --- | --- |
| `@GNS mask` | Choose satellite systems | `@GNS 0x8F` | **Idle only.** Bits: 0x01 GPS, 0x02 GLONASS, 0x04 SBAS, 0x08 QZSS L1-CA, 0x20 QZSS L1-S, 0x40 BeiDou, 0x80 Galileo. At most 2 of GLONASS/BeiDou/Galileo, never GLONASS + BeiDou. Default 0x01 (GPS only) |
| `@BSSL mask` | Choose NMEA sentences | `@BSSL 0x25` | Bits: 0x01 GGA, 0x02 GLL, 0x04 GSA, 0x08 GSV, 0x10 GNS, 0x20 RMC, 0x40 VTG, 0x80 ZDA. Default 0xEF. Fewer sentences = less UART traffic = less battery |
| `@GPPS n` | 1PPS output on/off | `@GPPS 1` | Pulses only after the module knows the time from satellites |
| `@GSOP mode cycle sleep` | Operating mode and update rate | `@GSOP 1 1000 0` | mode 1 = Normal, 2 = Low power. cycle in ms (1000 = 1 Hz). sleep in ms (Normal mode only). Low power, cycle under 30 s: 500 ms on / 500 ms off. Cycle 30 s or more: works 15 s, sleeps the rest |
| `@GUSE mask` | Motion model | `@GUSE 0x08000` | 0x00000 Fitness (default), 0x00080 Swimming, 0x08000 Driving, 0x10000 Airborne, 0x20000 High-speed driving, 0x400000 Livestock |
| `@CSBR baud` | Change UART baud rate | `@CSBR 230400` | 4800 to 460800. The Done reply still comes at the old rate; then change the ESP32 baud too |

### Helping it start fast

| Command | What it does | Example | Notes |
| --- | --- | --- | --- |
| `@GTIM y m d h m s` | Set UTC time | `@GTIM 2026 12 14 17 05 00` | Needed for a hot start after power-on. Use UTC, not local time |
| `@GPOE lat_d lat_m lat_s lon_d lon_m lon_s` | Set approximate position (degrees, minutes, seconds) | `@GPOE 12 34 34 77 12 21` | South and west are negative |
| `@GPOS lat*1e6 lon*1e6 alt*10` | Set approximate position (decimal, more precise) | `@GPOS 12576130 77205760 9120` | 12.576130 N, 77.205760 E, 912.0 m |
| `@BUP` | Save backup data to the module's flash | `@BUP` | **Idle only.** Restored automatically at the next power-on. Time must still be sent with `@GTIM` |
| `@BUPC` | Clear saved backup data | `@BUPC` | **Idle only**, auto-backup off |
| `@ABUP n` | Automatic backup on (1) or off (0) | `@ABUP 1` | **Idle only.** Saves at first fix and then every `@ABPT` minutes. Wears the flash |
| `@ABPT min` | Auto-backup interval | `@ABPT 60` | 1 to 1440 minutes. **Idle only**, auto-backup off |
| `@AEPS n` | AEP on (1) or off (0) | `@AEPS 1` | Module predicts orbits itself |
| `@AEPG` | AEP progress | `@AEPG` | Returns two hex masks: satellites waiting, satellites done. Don't power off while some are waiting |

### Orbit data transfer (advanced)

All **Idle only**. "Get" commands send binary data to the ESP32; "set" commands answer `Ready`, then you send the binary data.

| Get | Set | Data | Size (bytes) |
| --- | --- | --- | --- |
| `@GALG` | `@GALS` | GPS almanac | 2048 |
| `@GEMG` | `@GEMS` | GPS ephemeris | 3072 |
| `@LALG` | `@LALS` | GLONASS almanac | 576 |
| `@LEMG` | `@LEMS` | GLONASS ephemeris | 1152 |
| `@QALG` | `@QALS` | QZSS almanac | 672 |
| `@QEMG` | `@QEMS` | QZSS ephemeris | 960 |

`@BUP` already saves this data inside the module, so you rarely need these.

### Factory test

| Command | What it does |
| --- | --- |
| `@GTS sv 0 0 0` | Start a signal test on satellite number `sv` (Idle only) |
| `@GTR` | One second later: read C/N and Doppler of that test |

## NMEA sentences the demo uses

Fields are separated by commas. Before a fix, many fields are **empty** (`,,`), so a parser must
handle empty fields.

**GGA (fix data)** `$GNGGA,061530.00,1234.5678,N,07712.3456,E,1,08,1.2,912.8,M,-85.3,M,,*hh`

| # | Field | Example | Meaning |
| --- | --- | --- | --- |
| 1 | UTC time | 061530.00 | 06:15:30 UTC |
| 2, 3 | Latitude | 1234.5678,N | 12 degrees 34.5678 minutes North = 12.57613 |
| 4, 5 | Longitude | 07712.3456,E | 77 degrees 12.3456 minutes East = 77.20576 |
| 6 | Quality | 1 | 0 no fix, 1 fix, 2 differential (SBAS) |
| 7 | Satellites used | 08 | |
| 8 | HDOP | 1.2 | Lower is better |
| 9 | Altitude | 912.8 | Metres above mean sea level |

**RMC (recommended minimum)** `$GNRMC,061530.00,A,1234.5678,N,07712.3456,E,0.5,233.3,141226,,,A,V*hh`

| # | Field | Example | Meaning |
| --- | --- | --- | --- |
| 1 | UTC time | 061530.00 | |
| 2 | Status | A | A = valid, V = not valid |
| 3 to 6 | Position | as GGA | |
| 7 | Speed | 0.5 | Knots. × 1.852 = km/h |
| 8 | Course | 233.3 | Degrees from true north (only meaningful while moving) |
| 9 | Date | 141226 | 14 Dec 2026, **UTC date** |

**GSA (fix type)** `$GNGSA,A,3,...,2.1,1.2,1.7*hh`: field 2 is 1 = no fix, 2 = 2D, 3 = 3D; the last
three numbers are PDOP, HDOP, VDOP. With several systems, one GSA arrives per system.

**Other sentences:** GSV lists satellites in view with elevation, azimuth and signal strength
(per-system talker, never `GN`). VTG gives course and speed (also in km/h). ZDA gives UTC time and date.
GLL gives position only.

## Recommended sequences

**First test (this demo):** power on (GPS_EN high), wait about 1 s, `@VER`, `@GSTP`, `@GNS 0x8F`,
`@BSSL 0x25`, `@GPPS 1`, `@GSR`. Go outdoors with a clear sky.

**Watch firmware, start of a workout:** power on, `@GSTP`, `@GTIM <UTC from the ESP32 clock>`,
`@GNS 0x8F`, `@BSSL ...`, `@GUSE ...` for the sport, `@GPPS 1`, `@AEPS 1`, `@GSR`.

**End of a workout:** `@GSTP`, check `@AEPG` until nothing is waiting (with a time limit), `@BUP`,
then GPS_EN low.

**Long hike, lower power:** `@GSOP 2 30000 0` (one fix every 30 s in low-power mode).

## Error codes

Replies with a negative number instead of Done. The useful ones:

| Code | Name | Meaning |
| --- | --- | --- |
| -2 | ENOENT | Unknown command (check spelling and the space before arguments) |
| -5 | EIO | Flash or DMA access failed |
| -7 | E2BIG | Injected data smaller than expected |
| -11 | EAGAIN | Power-on failed |
| -16 | EBUSY | Wrong state: usually an Idle-only command sent while positioning. Send `@GSTP` first |
| -22 | EINVAL | Argument out of range (for example too many systems in `@GNS`) |
| -54 | EBADRQC | Argument not correct |
| -62 / -145 | ETIME / ETIMEDOUT | Timed out |
| -71 | EPROTO | Injected data content not correct |

Other negative codes are internal errors: stop with `@GSTP` and try again, or reset the module (GPS_RST low, then high).
