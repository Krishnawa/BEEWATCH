## BEEWATCH 1.2.0: watch firmware + Android app

### Files
| File | What to do with it |
|---|---|
| `beewatch-app.apk` | Install on your Android phone. Later versions: app → Tools → Check GitHub → **Update app**. (If you have app 1.0.0, uninstall it once first: it was signed with a different key.) |
| `beewatch_full.bin` | Watch firmware for an **update over Bluetooth**: app → Tools → Check GitHub → Update watch. Or flash at `0x20000` with esptool. |
| `beewatch_full_merged_0x0.bin` | Complete image (bootloader + partitions + app) for a **blank or erased** watch: `esptool.py --chip esp32s3 write_flash 0x0 beewatch_full_merged_0x0.bin` |

### New in 1.2.0
- **Raise-to-wake calibration** (watch: Settings → Calibrate raise, or app → Settings): wear the watch on top of the wrist, record your resting arm, record your "looking" pose, then do 3 practice raises. The watch learns your own gesture; use the same gesture to wake it.
- **Power modes**: Performance (everything on, no deep sleep), Normal, Low power (just the time; motion sensor off, logging paused, dimmer, quick deep sleep, GPS only when the clock could not be set another way for 3 days).
- **Battery tab in the app**: charge / discharge curve going back weeks, time left, full-charge life per mode, drain rate, charging sessions, screen-on time and what uses the battery (screen, GPS, Bluetooth, sleep ...).
- **In-app update**: Tools → Check GitHub → Update app downloads the new APK and opens Android's installer.

### Also included (1.1.0)
- Adventure watch face (speed gauge, compass tape, altitude, satellites, lean, coordinates; green with a fix).
- Volume, screen rotation, raise sensitivity, GPS demo mode.
- App: journeys split after a 30-minute pause with a page each (charts, GPX / CSV), live satellite globe, every watch setting from the phone, firmware update from GitHub.
