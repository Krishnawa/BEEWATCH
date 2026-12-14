# BEEWATCH_Demo: all-peripherals demo watch

A small but complete watch that uses every part of the BEEWATCH MK2 board:

| Part | What the demo does with it |
| --- | --- |
| Buzzer (GPIO2) | Melody at power-on, clicks, hourly chime (08:00 to 22:00), step-goal and first-fix tunes, level beep |
| BTN1 (GPIO0) | Short: next page. Hold: screen off/on |
| BTN2 (GPIO1) | Page action (see below) |
| MPU-6050 (I2C 3/4, INT 13) | Step counter, raise-to-wake (motion interrupt), wrist flick for next page, spirit level, die temperature |
| RYS8830 GNSS (UART 17/18, EN 5, RST 6, PPS 7) | Position, speed, altitude, satellites, sets the clock from GNSS time, counts 1PPS pulses, can be switched off |
| Display (GC9A01) + backlight (GPIO21) | Six pages drawn into a 240x240 sprite (no flicker), 3 brightness levels, screen sleep |
| Battery (GPIO14 via GPIO36) + charger STAT (GPIO34) | Voltage, percent, charging indicator |

## Pages

| Page | Shows | BTN2 short | BTN2 hold |
| --- | --- | --- | --- |
| WATCH | Analog or digital time, date, battery, steps, time source | Analog/digital | Mute/unmute |
| ACTIVITY | Steps with a goal ring (6000), distance, cadence | | Reset steps |
| GPS | Fix type, satellites, HDOP, lat/lon, speed, altitude | GPS power on/off | |
| LEVEL | Bubble level, beeps when level | Set zero | |
| STOPWATCH | mm:ss.cc | Start/stop | Reset |
| SYSTEM | Battery volts, charging, IMU ID and raw data, temperature, NMEA and PPS counts | Brightness | |

The screen turns off after 15 s (60 s on GPS, LEVEL and STOPWATCH). Any button or raising
your wrist wakes it. The first button press only wakes the screen.

## Setup

1. TFT_eSPI with `../LCD_GPS_time/BEEWATCH_GC9A01_Setup.h` selected (see `../LCD_GPS_time/README.md`).
   This demo also needs `LOAD_FONT4`, `LOAD_FONT6` and `LOAD_FONT7`, which that setup file now enables.
2. Board: ESP32S3 Dev Module, USB CDC On Boot: Enabled. No other libraries needed.
3. Serial Monitor at 115200 shows the GNSS commands and replies.

## Things to tune on your board

- `IMU_FACE_AXIS` / `IMU_FACE_SIGN` in `imu.h`: which accelerometer axis points out of the screen.
  Lay the watch flat, screen up, open the SYSTEM page: the axis reading about +1.00 is the one.
  Raise-to-wake uses it.
- `IMU_FLICK_DPS` in `imu.h`: raise it if pages change by themselves while you walk.
- `UTC_OFFSET_MIN` in `board.h`: your time zone (330 = IST).
- Until GNSS has a fix, the clock starts from the time the sketch was compiled ("build time" on the face).
- With USB connected the battery reading shows the USB-powered rail, not the cell.

## Files

- `BEEWATCH_Demo.ino`: pages, input, screen power, setup and loop
- `board.h`: all pins
- `buzzer.h`: non-blocking melody player and the tunes
- `buttons.h`: debounced short/long press
- `imu.h`: MPU-6050 registers, steps, raise-to-wake, flick, tilt
- `gnss.h`: RYS8830 command queue, NMEA parser, clock sync, PPS
- `battery.h`: battery voltage and charge status

Compile-checked with arduino-esp32 2.0.9 and TFT_eSPI 2.5.44; not yet run on hardware.
