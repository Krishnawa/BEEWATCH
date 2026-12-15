# 04 – Build, flash and test

## Build and flash

```bash
cd ~/git/BEEWATCH/firmware_full
. ~/esp/esp-idf-v6.1.1/export.sh
idf.py set-target esp32s3          # first time only (creates sdkconfig)
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

- The first build downloads LVGL and the display drivers and writes
  `dependencies.lock`. Commit that file so later builds use the same versions.
- After changing `sdkconfig.defaults`: `idf.py fullclean` (or delete `sdkconfig`).
- Changing `partitions.csv` needs a full flash (`idf.py flash` does it).
- **Can't flash?** In deep sleep the USB port disappears. Press a button to
  wake the watch, or hold **SW1 (BOOT)** while plugging in USB to force
  download mode.

## Hardware test checklist

Tick these off in order; each line says what to look for. The serial log
(`idf.py monitor`) prints a line for nearly everything.

**Start-up**
- [ ] First power-on: splash with an animated ring, the melody plays, then the analog face.
- [ ] Log shows `MPU-6050 found`, `battery xxxx mV`, `GNSS ready`, `Bluetooth ready`, `mounted /data`.

**Display & buttons**
- [ ] BTN1 short slides to the next page, dots appear at the bottom; BTN1 long goes back; BTN1 hold returns to the face.
- [ ] On the face, BTN2 short cycles Analog → Digital → Hybrid; BTN2 long = white flashlight.
- [ ] After the screen timeout (8 s) the screen turns off; any button turns it back on (that press does nothing else).

**Motion**
- [ ] Level page: watch flat on the table → bubble in the middle, green. Tilt → it moves to the high side. If it moves the wrong way or raise-to-wake never triggers, adjust `MOTION_FACE_AXIS/SIGN` in `components/motion/include/motion.h`.
- [ ] Walk 20 steps: the Activity page counts about 20.
- [ ] Screen off, then raise your wrist to look at the watch: screen turns on.

**GNSS** (outdoors, sky view)
- [ ] GPS page: ring amber "SEARCHING", satellite count rising; log shows `>> @GNS 0x8F` / `<< [GNS] Done` etc.
- [ ] Within ~1 min (cold) the page turns **green** with "3D FIX", coordinates and altitude; a tune plays; toast "Clock set by GPS".
- [ ] BTN2: Sky view shows dots in the right directions; Signals view shows bars, green = used.

**Battery**
- [ ] Battery page shows a sensible voltage (3.6–4.2 V) and %. Plug USB: "charging" in green.
- [ ] After an hour the graph shows a line.

**Alarms, timer, stopwatch**
- [ ] Set an alarm 2 minutes ahead (Alarms page, hold BTN2, edit, hold BTN1). Let the watch go to deep sleep. It wakes and rings on time; BTN1 snoozes, BTN2 stops.
- [ ] Timer 1 min: rings at the end, also from deep sleep.
- [ ] Stopwatch running → let the watch sleep → wake it → time continued.

**Deep sleep**
- [ ] Leave the watch for ~70 s (8 s screen + 60 s): log prints `entering deep sleep` and USB disconnects.
- [ ] A button wakes it in under a second.

**Bluetooth + app** (see `android_app/README.md`)
- [ ] App finds "BEEWATCH", connects (watch: blue toast + tune), shows battery, steps, GPS state.
- [ ] "Find watch": the watch rings and shows "Here I am!".
- [ ] Phone page on the watch: set logging to 1 min, go outside 5 min, Sync in the app: points on the map.

## Troubleshooting

| Symptom | Likely cause / fix |
|---|---|
| Boot loop, log shows `PSRAM` errors | Set `CONFIG_SPIRAM=n` in `sdkconfig.defaults`, fullclean. |
| `MPU-6050 not found` | I2C wiring/pull-ups; the watch still works without steps/raise. |
| GNSS: `no answer to @GSTP` | Module not powered (GPIO5) or UART swapped; try the Arduino `LCD_GPS_time` sketch to compare. |
| Time wrong by hours | Time zone: Settings → Time zone, or connect the app (it sends the phone's zone). |
| Watch never deep-sleeps | Bluetooth "Always on", phone connected, logging every 1 min, or Settings → Deep sleep "Never". |
| Wakes up constantly in deep sleep | Raise-to-wake threshold too sensitive (`MPU_MOT_THR` in `mpu6050.c`, try 20–30), or switch raise-to-wake off. |
| `32 kHz XTAL not found` warning | The crystal didn't start; the firmware still runs on the internal oscillator but the clock drifts more in deep sleep. |
| Crash | `idf.py coredump-info` prints where it crashed. |
