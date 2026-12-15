# 08 – What's new, in plain language

This page explains every update since the first full firmware (1.0), written
for someone who builds hardware but does not write software every day. For
each version: **what** changed, **why**, and **how it works** inside, with the
file to open if you want to look at the code.

A few words used below:

| Word | Meaning |
|---|---|
| **Firmware** | The program that runs on the watch's ESP32-S3 chip. |
| **App** | The Android program on your phone (folder `android_app/`). |
| **BLE** | Bluetooth Low Energy, the radio link between watch and phone. |
| **Setting** | A choice saved in the watch's flash memory, so it survives a restart. Every setting can be changed on the watch *and* from the app. |
| **Frame** | One complete redraw of the screen. "60 fps" = 60 frames per second. |
| **SPI** | The 2-wire high-speed link from the chip to the round GC9A01 screen. Its speed is counted in MHz (millions of bits per second). |
| **OTA** | "Over the air": updating the watch firmware through Bluetooth instead of a USB cable. |
| **GitHub Release** | A download page on GitHub with the finished files (app `.apk`, watch `.bin`). The app's **Check GitHub** button reads it. |

---

## How to get an update onto the watch and phone

1. A **release** is published on GitHub (the tag `v1.3.0` starts it; GitHub
   builds the files by itself, see `.github/workflows/release.yml`).
2. Phone: app → **Tools → Check GitHub → Update app**. Android asks once to
   allow installing from this app; then the new app installs over the old one.
3. Watch: app → **Tools → Check GitHub → Update watch**. The firmware goes
   over Bluetooth (takes a few minutes), the watch restarts into it. If the new
   firmware fails to start, the watch automatically goes back to the old one
   ("rollback").
4. Or by cable, as before: `idf.py flash` (see [04](04-BUILD-FLASH-TEST.md)).

---

## Version 1.4.0: turn the watch off and on, restart from the app

**What you asked for:** a way to switch the watch off (for storage, travel,
or when the battery should last), and Restart / Shut down in the app.

**How to use it:**

| | On the watch | In the app (Tools → Watch power) |
|---|---|---|
| Turn off | hold **both** buttons **3 s**, then let go | **Turn watch off** (asks first) |
| Turn on | hold **both** buttons **about 3 s** | (the phone cannot wake a watch that is off) |
| Restart | (a reset from the PC over USB) | **Restart watch** (asks first) |

**How it works:** there is no power switch on the board, so "off" is the
chip's deep sleep with *only* the buttons as a wake-up: no timer, no motion
sensor. The ESP32-S3 can wake on "either button", not on "both buttons", so
every press wakes it for about a second with the screen dark; the firmware
checks whether both buttons are held for 1.5 s, and if not, goes back to
sleep. Full explanation: [06 – Turning the watch off and on](06-POWER-AND-DEEP-SLEEP.md#turning-the-watch-off-and-on-14).

**Changed:** holding both buttons used to *restart* the watch after 5 s. It
now *turns it off* after 3 s. While both are held, neither button's own long
press fires any more, so the page you are on does not react to the gesture.

| Change | Where |
|---|---|
| Both buttons 3 s → `BTN_EVT_BOTH` (was 5 s restart); single long presses suppressed while both are down; a hold that is still going at start-up is ignored, so turning on does not turn off again | `components/buttons/buttons.c` |
| `power_shutdown()`, `power_off_check()` (first thing in `app_main`), the "off" note in RTC memory | `main/power.c` |
| "Turning off" / "Restarting" messages, start-up tune after turning on | `main/main.c` |
| Bluetooth `SHUTDOWN` (new) and `REBOOT` (now answers first and saves steps) | `components/ble/ble.c`, [05](05-BLUETOOTH-PROTOCOL.md) |
| App: Tools → **Watch power** with Restart / Turn off and a confirmation | `android_app/.../ui/ToolsScreen.kt`, `WatchLink.kt` |

The Turbo edition has the same changes (1.4.0-turbo).

---

## Version 1.3.1: why the counter stopped at 18 fps, and the fix

**What you saw:** the FPS counter never went above about 18.

**The real reason:** the counter only counts frames in which something
*changed*. In 1.3.0 the hands were drawn as straight lines between whole
pixels. The tip of the second hand travels only about **10 pixels per
second** (a 100 px hand going once round in 60 s), so the line changed to
new pixels only ~10 times a second. All other frames were identical, so the
watch did not redraw them. Add the numbers updating 5 times a second and you
get the ~18 you saw. The watch was not too slow; it simply had nothing new to
draw.

**The fix (in this folder, firmware_full):**

| Change | Effect | Where |
|---|---|---|
| Hands are now small rounded bars that the graphics library **rotates** in 0.1° steps, with smooth (sub-pixel, anti-aliased) edges | the second hand changes **60 times a second** instead of ~10, and looks smoother | `main/ui/page_face.c`, `make_hand()` / `set_hand()` |
| Info face: a bright dot at the tip of the seconds ring rotates the same way | the ring sweeps at 60 fps too (the ring itself still grows in whole degrees) | `s_i_tip` |
| The graphics library (LVGL) is compiled for **speed** (-O2) while the rest stays compiled for size | each frame is drawn faster, the app still fits the Bluetooth-update slot with 15 % to spare | `firmware_full/CMakeLists.txt` |
| Chrono face: the full-screen gradient disc behind the dial was removed (the screen's own gradient gives the same look) | a big circle no longer has to be redrawn under the moving hand every frame | `build_chrono()` |

### The new TURBO edition (separate folder `firmware_turbo`)

You asked for the major changes in a different folder, so the aggressive
speed settings live in [`firmware_turbo`](../../firmware_turbo/README.md): both
processor cores draw at the same time, the whole program is compiled for
speed, flash is read over 4 lines instead of 2, PSRAM runs at 80 MHz, the CPU
caches are doubled and the drawing buffers are bigger. Same features, same
app. The app's Tools page can switch the watch between **Standard** and
**Turbo** over Bluetooth. A cable flash is needed once for the 4-line flash
mode. If Turbo misbehaves, switch back to Standard.

---

## Version 1.3.0: butter-smooth screen, premium faces, FPS counter

### 1. Smooth, high frame-rate screen

**What you see:** the second hand glides instead of ticking, the seconds ring
on the Info face sweeps continuously, and sliding between pages starts fast
and glides to a stop like a phone.

**Why it was not smooth before:** drawing a frame has two halves. The chip
*paints* the picture in memory, then *sends* it down the SPI wire to the
screen. In 1.2 both halves were slower than they needed to be:

- the wire ran at 40 MHz, so a full screen (240 × 240 pixels × 2 bytes =
  115 KB) took about 23 ms to send: at most ~40 frames per second;
- the screen was painted in small strips (40 lines), so the chip waited on
  the wire often;
- the power manager slowed the processor down to 80 MHz between frames to
  save battery, and it took time to speed up again;
- the faces only updated their hands 5 times a second.

**What was changed, and how it works:**

| Change | Effect | Where |
|---|---|---|
| SPI wire 40 → **80 MHz** | a full screen now travels in ~12 ms instead of ~23 ms | `components/display/display.c`, `LCD_SPI_HZ_TURBO` |
| Strips 40 → **60 lines**, two of them ("double buffer") | the chip paints the next strip while the previous one is being sent, so neither waits | `LCD_DRAW_LINES` |
| LVGL (the graphics library) checks its work every **2 ms** (was 5) and runs at a higher priority | animations are never late because something else was busy | `display_init()` |
| Target frame time 20 → **16 ms** | 60 fps instead of 50 | `sdkconfig.defaults`, `CONFIG_LV_DEF_REFR_PERIOD` |
| **Smooth mode**: the processor stays at full speed (240 MHz) while the screen is on | no slow-down between frames. Released the moment the screen turns off, so sleep battery use is unchanged | `display_set_smooth()` |
| Face hands and seconds ring get their own **16 ms timer** | they move up to 60 times a second; the numbers (steps, battery...) still update 5 times a second because they change slowly | `main/ui/page_face.c`, `frame()` |
| A hand is only redrawn when it moved at least **one pixel** | the hour hand, which barely moves, costs nothing | `set_hand()` |
| Page slide 180 → **260 ms with "ease-out"** | starts quickly and slows down at the end instead of moving at a constant, mechanical speed | `main/ui/ui_core.c`, `show_index()` |

Only the parts of the screen that change are redrawn. When the second hand
moves, LVGL repaints just the small rectangle around the old and new hand,
not the whole face. That is why 60 fps is possible on this chip at all.

**If the screen shows noise or wrong colours:** some GC9A01 modules or long
wires do not like 80 MHz. Then:

- watch: Settings → **Display speed** → 40 MHz (safe), or
- app: Settings → Smoothness → **40 MHz (safe)**, or
- **hold the lower button (BTN2) while the watch starts**: that start uses
  40 MHz even if the setting says 80. This is the way back if the screen is
  unreadable.

Changing the display speed restarts the watch, because the wire speed is set
once, when the screen starts.

**Smooth or Eco:** Settings → **Animation**. Smooth costs roughly 10-20 mA
more, but only while the screen is lit (a few percent of a day's battery at
normal use). Eco lets the processor slow down: a bit less fluid, a bit less
power. Low power mode always uses Eco.

### 2. The FPS counter

**What you see:** a small dark pill at the bottom of the screen, for example
`58 FPS  6 ms`, green above 45 fps, amber above 25, grey below.

**How to switch it:** watch Settings → **FPS counter**, or app → Settings →
Smoothness → **FPS counter on the watch**. Off by default.

**What the numbers mean, honestly:**

- **FPS** = how many times the screen was actually redrawn in the last
  second. The graphics library only redraws when something changed. On a
  still page (Settings, for example) the number is low because *nothing
  needed* drawing; that is good, not slow. On a face with a moving second
  hand, or during a page slide, it shows the real animation rate.
- **ms** = how long one redraw took on average (painting + sending). 16 ms
  or less means 60 fps would be possible.

It is drawn on a special top layer, above every page, and counts frames by
listening to the graphics library's "frame started" and "frame finished"
signals (`display_show_fps()` in `display.c`).

### 3. New premium watch faces (Adventure removed)

The Adventure dashboard face is gone (as you asked). There are now five
faces; BTN2 on the face cycles through them, or pick one in the app.

| # | Face | What it shows |
|---|---|---|
| 0 | Analog | classic hands, date, battery, weather |
| 1 | Digital | big digits, seconds, steps, battery, weather |
| 2 | Hybrid | hands plus a small digital time |
| 3 | **Chrono** (new) | premium analog: brushed dark dial, 60-minute track with bold hour marks, double marker at 12, **date window**, **temperature + altitude**, three **sub-dials**: steps (ring = % of goal), battery (green while charging, red below 15 %), **GPS satellites** (green with a fix, amber while searching, "off"), and your **coordinates** at the bottom; sweeping second hand |
| 4 | **Info** (new) | premium digital: big time inside a **seconds ring that sweeps round the edge**, date and battery, **coordinates** (green = live GPS), the **age of the position** ("live GPS 3D" or "last fix 2 h ago"), and four tiles: **altitude, temperature, satellites (used / in view), steps** |

If you had the Adventure face selected, the watch now shows Chrono in its
place (same number, 3).

**Where the GPS numbers come from:** the faces do **not** switch the GPS on
by themselves, because the GPS uses about 25 mA, more than the rest of the
watch. They show:

- the **live position** (green) if the GPS happens to be on: GPS page open,
  location logging, daily clock sync, Live GPS from the app, GPS demo;
- otherwise the **last logged position** and how old it is (grey);
- "no position yet" if nothing was ever logged.

**Temperature, please read:** the watch has **no air-temperature sensor**.
The faces show one of two things and always say which:

- **"air"**: the outdoor temperature your phone downloaded and sent (Watch tab
  → Send weather). Used if it is less than 3 hours old.
- **"watch"**: the temperature of the motion-sensor chip (MPU-6050) inside
  the watch. It is warmed by your wrist and the electronics, so it reads
  **several degrees higher than the air**. Useful as "how warm is the watch",
  not as weather.

If you want real air temperature from the watch itself, a small sensor such as
a BME280 / SHT40 on the I2C bus (SDA 3, SCL 4, already used by the MPU-6050)
would do it; that would be a hardware change.

### 4. The same on the app, and control of everything

- **Settings → Watch face**: five small ticking pictures of the faces (tap one
  to put it on the watch) and a **big live copy of the face on your wrist**,
  drawn with the watch's own numbers: time in the watch's time zone, battery,
  steps, satellites, coordinates, altitude, temperature.
- **Watch tab**: the same live copy at the top while connected.
- **Settings → Smoothness**: Smooth / Eco, FPS counter on/off, display speed
  80 / 40 MHz (the watch restarts on that one).
- The watch now also reports its sensor temperature to the app (`tmp` in the
  status message), so the app's copy shows the same "watch" temperature.
- Changing the face with BTN2 on the watch updates the app straight away.

New settings keys for the curious: `fps`, `eco`, `spi` (see
[05](05-BLUETOOTH-PROTOCOL.md)). They were added in spare room inside the
saved settings, so **your existing settings are kept** after the update.

### Not tested on real hardware yet

1.3 was compiled and checked on GitHub, but not yet on a physical watch.
Things to check after flashing: the screen at 80 MHz (no noise), the FPS
counter on the Chrono face (should show 50-60 while the second hand moves),
page slides, and that the battery life with the screen off is unchanged.

---

## Version 1.2.0: raise-to-wake calibration, power modes, battery charts

### 1. Raise-to-wake calibration

**Why:** the standard "raise to wake" guessed what a raise looks like and it
did not match your arm.

**What:** Settings → **Calibrate raise** (or app → Settings → Raise to wake →
Calibrate). The watch walks you through it:

1. wear it on top of the wrist, screen up, strap snug;
2. **Rest**: arm as it usually rests, press BTN2;
3. **Look**: raise and turn your wrist as you normally do to read the time,
   hold, press BTN2;
4. **Practice**: lower and raise 3 times at your normal speed; each good raise
   beeps.

**How it works:** the motion sensor measures which way "down" is. The watch
stores the direction of your *look* pose, how far the arm travels from rest,
and how fast you usually raise. Afterwards it wakes when the screen reaches
your look pose, holds it for about a tenth of a second, and came from clearly
somewhere else, within your usual raise time. Low / Normal / High sensitivity
still loosen or tighten this. Stored in flash (`raisecal`), code in
`components/motion/motion.c`. Redo it after changing wrist or rotation.

### 2. Three power modes

| Mode | What it does |
|---|---|
| **Performance** | everything ready all the time: Bluetooth always visible, no deep sleep, battery checked every 10 min, GPS clock sync every 6 h |
| **Normal** | parts are switched on only when needed (the default) |
| **Low power** | only what you need to read the time: processor limited to 80 MHz, motion sensor off, location logging paused, dimmer screen, quick deep sleep; the GPS is used **only** if the clock could not be set any other way (phone) for 3 days |

Code: `main/power.c` (the table `PROFILES[]`).

### 3. Battery and power charts in the app (Battery tab)

The watch now keeps a **battery history** (voltage and % every few minutes,
weeks back) and a **per-day record** of how long the screen, GPS, Bluetooth
and sleep were on. The app downloads it and draws:

- the **charge / discharge curve**,
- **time left** and **full-charge life** in each power mode,
- **screen-on time** per day,
- **what uses the battery** (screen, GPS, Bluetooth, sleep...), as an
  estimate from how long each part was on multiplied by what it typically
  draws.

Code: `components/battery/usage.c` on the watch, `BatteryScreen.kt` +
`PowerModel.kt` in the app.

### 4. Update the app from GitHub

App → Tools → Check GitHub → **Update app** downloads the newest app from the
GitHub release and opens Android's installer. The app is always signed with
the same key (`beewatch-sideload.keystore`), which is what lets a new version
install over the old one. That key is public in the repository, which is fine
for a personal project but not for a shop app.

---

## Version 1.1.0: OTA, volume, rotation, journeys, sky globe

| What | How it works |
|---|---|
| **Watch update over Bluetooth (OTA)** | The app downloads `beewatch_full.bin` from GitHub and sends it in small pieces on the OTA channel. The watch writes it into its *second* program slot in flash, checks it, and starts from it. If the new firmware does not confirm "I started fine", the watch goes back to the old slot. (`components/ble/ble_ota.c`) |
| **Volume** | The buzzer is driven with a square wave; a shorter "on" part of each wave (PWM duty) is quieter. 10-100 %, on a square curve so the steps sound even. |
| **Screen rotation** | 0 / 90 / 180 / 270°. The screen chip itself is told to draw rotated, so it costs nothing per frame. 180° is for wearing it on the other wrist; the motion sensor's directions are rotated too, so raise-to-wake still works. |
| **Raise sensitivity** | Low / Normal / High thresholds for the raise gesture. |
| **GPS demo** | The watch invents a ride and a sky of satellites, so the GPS screens and the app's map can be tried indoors. Points logged in demo mode are marked so they can be told apart. (`components/gnss/gnss_sim.c`) |
| **Sky globe (app)** | A turning Earth with the satellites the watch sees, drawn at their real direction and height, connected to your position. The watch sends the satellite list on its SKY channel. |
| **Journeys (app)** | Logged points are split into separate journeys whenever there is a pause of more than 30 minutes; each has its own page with map, charts and GPX / CSV export, with date, time and year. |
| **Full settings from the app** | Every watch setting can be read and changed from the phone (`SET key value`, CONFIG channel). |
| **Automatic builds** | GitHub builds the watch firmware and the app on every change, and publishes them when a version tag is pushed (`.github/workflows/`). |

---

## Where to look next

- What every button does: [README](../README.md#button-controls)
- The Bluetooth messages: [05](05-BLUETOOTH-PROTOCOL.md)
- Power, sleep and the calibration in more depth: [06](06-POWER-AND-DEEP-SLEEP.md)
- The full feature list: [07](07-FEATURES.md)
