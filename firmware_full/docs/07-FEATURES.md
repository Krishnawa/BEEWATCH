# 07 – The full feature list: done and next

This follows the milestones of the firmware plan ("BEEWATCH MK-2 firmware
plan (ESP-IDF + LVGL)"). ✅ = in this firmware, 🔜 = not yet, with the reason.

## M1 – Watch basics
- ✅ Watch faces: analog, digital, hybrid, and (1.3) the premium **Chrono** (analog with sub-dials for steps, battery and satellites, date window, temperature, altitude, coordinates) and **Info** (digital with a sweeping seconds ring, coordinates and fix age, tiles for altitude / temperature / satellites / steps); 6 theme colours. The 1.1 Adventure face was removed in 1.3
- ✅ Smooth display (1.3): 80 MHz screen link, bigger DMA buffers, 60 fps target, hands and seconds ring redrawn every frame, eased page slides; FPS counter (Settings or app)
- ✅ Screen rotation 0 / 90 / 180 / 270° (wear it on the other wrist); buzzer volume
- ✅ Two-button UI with page navigation, toasts, page dots
- ✅ Deep sleep with button / motion / timer wake-up; light sleep while dark
- ✅ Backlight levels, screen timeout, flashlight
- ✅ Battery %, voltage, charging, 24 h graph, hours-left estimate
- ✅ Power modes Performance / Normal / Low power; usage per day (screen-on time, GPS, Bluetooth, sleep) for the app's battery page
- ✅ Time zones, 12/24 h

## M2 – Motion
- ✅ Raise-to-wake (awake and from deep sleep) with Low / Normal / High sensitivity and a **guided calibration** to your own gesture
- ✅ Step counter, distance, calories, active minutes, 7-day history, goal
- ✅ Inactivity nudge ("time to move", 9:00–21:00)
- ✅ Wrist flick gesture (closes a phone message)
- 🔜 Sleep tracking: needs a night-time low-rate motion log; next milestone

## M3 – Time tools
- ✅ 4 alarms with weekdays and snooze, wake from deep sleep
- ✅ Countdown timer with presets, stopwatch with laps (both survive deep sleep)
- ✅ Hourly chime (8:00–21:00)
- ✅ Flashlight

## M4 – GNSS
- ✅ Clock sync from GNSS with PPS alignment; daily automatic sync
- ✅ GPS page: coordinates, altitude, speed, satellites, HDOP, TTFF; green when fixed
- ✅ Sky view and signal bars per constellation
- ✅ Location log every N minutes (works across deep sleep)
- ✅ Assisted start: time + last position sent to the module (@GTIM, @GPOS), @BUP before power-off
- ✅ GPS demo mode: a simulated ride and sky for testing every GPS screen and the app indoors
- 🔜 Workout recording with live distance/pace and GPX export: the log format is ready; needs a "workout" page

## M5 – Phone
- ✅ Own Android app (Kotlin) over BLE: status, find watch, find phone, map of the log, time + zone sync, tracking interval, messages, weather (Open-Meteo, no key)
- ✅ Firmware update over Bluetooth with automatic rollback; the app fetches new firmware from GitHub releases
- ✅ Every watch setting (face, theme, rotation, volume, raise sensitivity, sleep ...) controlled from the app
- ✅ App: journeys (split after a 30-min pause), a page per journey with charts, CSV / GPX export; live satellite globe
- 🔜 Android notification mirroring: the app can forward notifications with Android's NotificationListenerService; needs a permission screen in the app
- 🔜 Gadgetbridge compatibility: our own protocol is simpler for now

## M6 – Connectivity
- 🔜 Wi-Fi setup portal, NTP, Wi-Fi OTA: Bluetooth already covers time and updates
- 🔜 USB mass storage (download the log as a file over USB): needs TinyUSB, which replaces the USB serial console

## M7 – Outdoor and fun
- ✅ Sunrise / sunset / daylight / moon phase
- ✅ Spirit level
- ✅ Mini games: Bee Dash, Pollen Tilt, Reflex
- 🔜 Breadcrumb map and "back to start" arrow: needs a magnetometer for a true compass; a GPS-course version can come next

## M8 – Experiments
- 🔜 ESP-NOW friend finder, BLE HID remote, iPhone ANCS, ULP step counting
