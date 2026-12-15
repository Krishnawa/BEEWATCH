# 04 – Build, upload ("flash") and test on the watch

## Everyday commands

Open a terminal, then:

```bash
cd ~/git/BEEWATCH/firmware
. ~/esp/esp-idf-v6.1.1/export.sh      # (or your get_idf alias) once per terminal

idf.py build                          # compile only
idf.py -p /dev/ttyACM0 flash          # compile if needed, then upload
idf.py -p /dev/ttyACM0 monitor        # show the watch's log messages
idf.py -p /dev/ttyACM0 flash monitor  # both in one go (most used)
```

Leave the monitor with **Ctrl + ]**.

Other useful ones:

| Command | What it does |
|---|---|
| `idf.py menuconfig` | menu of every setting (arrow keys, Enter, S to save, Q to quit) |
| `idf.py size` | how much flash and RAM the firmware uses |
| `idf.py fullclean` | delete `build/` for a completely fresh build |
| `idf.py update-dependencies` | fetch newer library versions allowed by `idf_component.yml` |

## How uploading works on this board

The ESP32-S3 has USB built into the chip ("USB-Serial/JTAG"), so there is no
separate USB-to-serial chip on the PCB. `idf.py flash` tells the chip over USB
to restart into its download mode, writes three pieces, and restarts it:

| Address | File | What |
|---|---|---|
| `0x0` | `bootloader.bin` | ESP-IDF's small start-up program |
| `0x8000` | `partition-table.bin` | the map of the 4 MB flash |
| `0x10000` | `beewatch.bin` | our firmware |

### If uploading fails ("No serial data received" / port not found)

1. Hold **BTN1** (it is the chip's BOOT pin, GPIO0).
2. While holding it, unplug and re-plug USB (or briefly short the reset).
3. Release BTN1. The chip now waits in download mode.
4. Run `idf.py -p /dev/ttyACM0 flash` again.
5. After flashing, unplug/replug (or reset) to start the firmware.

## What a good start-up log looks like

```
I (24) boot: ESP-IDF v6.1.1 2nd stage bootloader
...
I (192) main: BEEWATCH MK-2 bring-up firmware starting
I (192) display: starting backlight (off for now)
I (192) display: starting SPI bus at 40 MHz
I (194) display: starting GC9A01 panel
I (194) gc9a01: LCD panel create success, version: 2.0.4
I (316) LVGL: Starting LVGL task
I (319) display: display ready: 240x240, backlight still off
I (1086) buttons: buttons ready: BTN1=GPIO0, BTN2=GPIO1
I (2586) main: ready - press the buttons!
I (16236) main: BTN1 DOWN
I (16436) main: BTN1 UP
I (16437) main: BTN1 SHORT
```

The number in brackets is milliseconds since start-up. `I` = info,
`W` = warning, `E` = error.

## Milestone 1 hardware checklist

Tick each one on the real watch:

- [ ] Splash "BEEWATCH MK-2" fades in smoothly, no flash of random pixels first
- [ ] Status page: orange ring round the edge, circles **1** and **2**, uptime counting up
- [ ] Holding BTN1 fills circle 1; holding BTN2 fills circle 2
- [ ] Serial log shows `BTN1 SHORT`, `BTN2 SHORT` etc. once per press (no double presses)
- [ ] BTN2 short: brightness 10 → 40 → 70 → 100 %, ring follows, no flicker or buzzing sound
- [ ] BTN2 long (0.6 s): screen goes dark; any press brings it back
- [ ] BTN1 short through the pages: RED is red, GREEN is green, BLUE is blue
- [ ] WHITE page: no dead (dark) pixels; BLACK page: little backlight glow at the edges
- [ ] GEOMETRY page: "TOP" at the top, "L" left, "R" right, text not mirrored, outer ring touches the edge evenly
- [ ] BTN1 hold (2 s): back to status page from anywhere
- [ ] Both buttons 5 s: "Rebooting...", watch restarts

## Troubleshooting

| What you see | Likely cause | Fix |
|---|---|---|
| Red page looks **blue** (and blue looks red) | colour order | `display.c`: change `LCD_RGB_ELEMENT_ORDER_BGR` to `..._RGB` |
| Colours look like a photo negative | colour inversion | `display.c`: `esp_lcd_panel_invert_color(s_panel, false)` |
| Text is mirrored | mirror setting | `display.c`: flip `mirror_x` **both** in `esp_lcd_panel_mirror()` and in `disp_cfg.rotation` |
| Upside down | rotation | set both `mirror_x` and `mirror_y` to `true` (in both places) |
| Colours are noisy / speckled | byte order | check `swap_bytes = true` |
| Screen stays black, log looks fine | backlight | check GPIO21 in `board_pins.h`; measure the BL pin |
| Picture shifted a few pixels | panel offset | `esp_lcd_panel_set_gap(s_panel, x, y)` after init |
| One press counts twice | bouncing | raise `DEBOUNCE_MS` in `buttons.c` |
| Watch boots into "waiting for download" | BTN1 held at reset | release BTN1 and reset |

After any change: `idf.py -p /dev/ttyACM0 flash monitor`.

## Going back to the Arduino demo

A full copy of the watch's flash from before the first ESP-IDF upload is in
`~/esp/backups/`. See the end of [01-SETUP.md](01-SETUP.md).
