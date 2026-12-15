## BEEWATCH 1.3.0: watch firmware + Android app

### Files
| File | What to do with it |
|---|---|
| `beewatch-app.apk` | Install on your Android phone, or in the app: Tools → Check GitHub → **Update app**. (If you have app 1.0.0, uninstall it once first: it was signed with a different key.) |
| `beewatch_full.bin` | Watch firmware for an **update over Bluetooth**: app → Tools → Check GitHub → Update watch. Or flash at `0x20000` with esptool. |
| `beewatch_full_merged_0x0.bin` | Complete image (bootloader + partitions + app) for a **blank or erased** watch: `esptool.py --chip esp32s3 write_flash 0x0 beewatch_full_merged_0x0.bin` |

Plain-language explanation of everything in this and earlier versions: `firmware_full/docs/08-WHATS-NEW.md`.

### New in 1.3.0
- **Smooth screen, up to 60 fps**: 80 MHz screen link, bigger double buffers, full CPU speed while the screen is on (Smooth mode; Eco available), second hands and seconds ring redrawn every frame, eased page slides.
- **FPS counter** on the watch (Settings → FPS counter, or from the app): redraws per second and time per redraw.
- **Two premium faces**: **Chrono** (analog with steps / battery / satellite sub-dials, date window, temperature, altitude, coordinates) and **Info** (digital with a sweeping seconds ring, coordinates with fix age, altitude / temperature / satellites / steps tiles). The Adventure face was removed.
- **Temperature is labelled honestly**: "air" = phone weather (under 3 h old), "watch" = the motion-sensor chip inside the watch (wrist-warmed, higher than the air).
- **App**: live copy of the watch face (Watch tab and Settings), ticking previews of all five faces, Smooth / Eco, FPS counter and display speed controls.
- **Screen noise at 80 MHz?** Settings → Display speed → 40 MHz, or hold the lower button while the watch starts.

### Earlier
- 1.2.0: raise-to-wake calibration, Performance / Normal / Low power modes, battery and power charts, in-app update.
- 1.1.0: Bluetooth firmware update, volume, rotation, GPS demo, satellite globe, journeys, every setting from the app.
