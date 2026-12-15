## BEEWATCH 1.3.1: watch firmware (Standard + Turbo) + Android app

### Files
| File | What to do with it |
|---|---|
| `beewatch-app.apk` | Install on your Android phone, or in the app: Tools → Check GitHub → **Update app**. |
| `beewatch_full.bin` | **Standard** watch firmware, for an update over Bluetooth (app → Tools → Check GitHub). Or flash at `0x20000`. |
| `beewatch_turbo.bin` | **Turbo** watch firmware (highest frame rate), same way: app → Tools → Check GitHub → **Switch watch to Turbo**. |
| `beewatch_full_merged_0x0.bin` / `beewatch_turbo_merged_0x0.bin` | Complete images for a cable flash at `0x0` (`esptool.py --chip esp32s3 write_flash 0x0 <file>`). Turbo needs one cable flash to get its 4-line (QIO) flash mode. |

Plain-language explanation of every version: `firmware_full/docs/08-WHATS-NEW.md`. Turbo details: `firmware_turbo/README.md`.

### New in 1.3.1
- **Frame rate fix:** 1.3.0 topped out near 18 fps because the hands moved in whole pixels, so the second hand only changed about 10 times a second. Hands now rotate smoothly in 0.1° steps, which is up to 60 changes a second. The Info face's seconds ring has a smoothly rotating tip.
- The graphics library is compiled for speed. The Chrono face's heavy background disc was removed.
- **New Turbo edition** (`firmware_turbo`): both CPU cores draw, everything compiled for speed, 4-line flash, 80 MHz PSRAM, bigger caches and buffers. The app can switch between Standard and Turbo.

### 1.3.0
- Smooth screen up to 60 fps, FPS counter, premium Chrono and Info faces (Adventure removed), honest air/watch temperature, live face copy in the app.

### Earlier
- 1.2.0: raise-to-wake calibration, power modes, battery and power charts, in-app update.
- 1.1.0: Bluetooth firmware update, volume, rotation, GPS demo, satellite globe, journeys, every setting from the app.
