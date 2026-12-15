# LCD_GPS_time

Shows GNSS time, date, fix, satellites, HDOP, position, altitude, speed and course from the
RYS8830 on the BEEWATCH MK2 round display. Commands and GNSS terms are explained in
[GNSS_COMMANDS.md](GNSS_COMMANDS.md).

## Setup

1. Install **TFT_eSPI** (Library Manager).
2. Copy `BEEWATCH_GC9A01_Setup.h` into `Arduino/libraries/TFT_eSPI/User_Setups/`.
3. In `TFT_eSPI/User_Setup_Select.h`, comment out the active `#include <User_Setup.h>` line and add:
   `#include <User_Setups/BEEWATCH_GC9A01_Setup.h>`
   (If you already have a working GC9A01 setup with these pins, keep yours.)
4. Board: **ESP32S3 Dev Module**, USB CDC On Boot: Enabled, then upload.
5. Open the Serial Monitor at **115200**, line ending **Both NL & CR**.

## What you will see

- Serial: `>> @GNS 0x8F` for each command sent, `<< [GNS] Done` for each reply, and every 10 s
  a count of good NMEA lines, bad checksums and PPS pulses.
- Screen: `--:--:--` and "searching..." until the module has time and a fix. Go outdoors.
- Local time is UTC + `UTC_OFFSET_MIN` (330 = IST). The date rolls over correctly at midnight.

## Try commands by hand

Type a command in the Serial Monitor and press Enter, for example `@VER`, `@GSTP`, `@GCD`
(cold start) or `@GSOP 2 30000 0`. The reply is printed. Remember that `@GNS` and `@BSSL`
need `@GSTP` first.

## Changing what it tracks

At the top of the sketch:

- `GNSS_SYSTEMS` (`@GNS`): default `0x8F` = GPS + GLONASS + SBAS + QZSS + Galileo.
- `NMEA_SENTENCES` (`@BSSL`): default `0x25` = GGA + GSA + RMC.

Compile-checked with arduino-esp32 2.0.9 and TFT_eSPI 2.5.44; not yet run on hardware.
