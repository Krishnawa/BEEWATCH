## BEEWATCH 1.1.0: watch firmware + Android app

### Files
| File | What to do with it |
|---|---|
| `beewatch-app.apk` | Install on your Android phone (allow installs from the browser once). Uninstall app 1.0.0 first: it was signed with a different key. |
| `beewatch_full.bin` | Watch firmware for an **update over Bluetooth**: app → Tools → Check GitHub → Update watch. Or flash at `0x20000` with esptool. |
| `beewatch_full_merged_0x0.bin` | Complete image (bootloader + partitions + app) for a **blank or erased** watch: `esptool.py --chip esp32s3 write_flash 0x0 beewatch_full_merged_0x0.bin` |

The very first install of the full firmware has to be over USB (`idf.py flash` or the merged image). After that, updates can go over Bluetooth.

### New on the watch
- **Adventure watch face**: a rally-dash style screen with a 0–160 km/h speed gauge (red zone), sliding compass tape, altitude, satellites used/seen, a lean bar from the motion sensor, coordinates, and a status pill that turns green with a fix. Keeps the GPS on while showing.
- **Volume** control (10–100 %), **screen rotation** 0/90/180/270° (180° for the other wrist; level and tilt game follow it).
- **Raise to wake** with Low / Normal / High sensitivity (also sets how easily motion wakes it from deep sleep).
- **GPS demo** mode (Settings → GPS demo, or from the app): a simulated ride and satellite sky for testing indoors. Demo points are marked in the log.
- Bluetooth: live satellite list (SKY), all settings readable and changeable from the phone (CONFIG, `SET key value`).
- Main task stack raised to 8 KB (fixes the boot loop seen on the first flash).

### New in the app
- **Journeys**: the log split into separate journeys after a pause of more than 30 minutes, each with its own page (map, charts, every point with date and time, GPX / CSV export).
- **Sky**: live satellites around an animated Earth, with signal lines, speed, altitude, compass and coordinates.
- **Settings**: full control of the watch, including the watch face and theme colour.
- **Firmware update from GitHub** in Tools.
