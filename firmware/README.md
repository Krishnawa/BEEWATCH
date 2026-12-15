# BEEWATCH MK-2 firmware (ESP-IDF + LVGL)

This folder is the "real" firmware for the BEEWATCH MK-2 watch. It is written
in plain C on **ESP-IDF**, Espressif's own framework for the ESP32 chips, with
**LVGL 9** drawing the user interface on the round display.

The Arduino sketches in `../Arduino/` were quick tests. This firmware replaces
them step by step, following the milestones in the firmware plan.

## Where we are: milestone 1, "bring-up"

The first step is to prove the most basic parts of the board work from ESP-IDF:

| Part | What the firmware does | How you check it |
|---|---|---|
| Round display (GC9A01) | Draws a splash screen, a status page and 6 test pages | You can read the text, colours are right |
| Backlight (GPIO21) | Fades in at power-up; 4 brightness levels; off/on | Screen gets brighter/dimmer with BTN2 |
| Buttons (GPIO0, GPIO1) | Short, long, 2 s hold, both 5 s = reboot | On-screen circles light up; serial log |

## Button controls

| Button | Short press | Long press (0.6 s) | Hold (2 s) |
|---|---|---|---|
| **BTN1** (SW1, GPIO0) | Next test page | Previous page | Back to status page |
| **BTN2** (SW2, GPIO1) | Brightness 10 → 40 → 70 → 100 % | Screen off (any press: on) | — |
| **Both** for 5 s | Reboot | | |

## Quick start (once ESP-IDF is installed)

```bash
cd ~/git/BEEWATCH/firmware
. ~/esp/esp-idf-v6.1.1/export.sh        # 1. load ESP-IDF into this terminal
idf.py build                            # 2. compile
idf.py -p /dev/ttyACM0 flash monitor    # 3. upload and watch the log
# press Ctrl+] to leave the monitor
```

## The guides

Read them in order; each one is written for someone who is new to this:

1. [docs/01-SETUP.md](docs/01-SETUP.md): installing ESP-IDF on Linux, step by step
2. [docs/02-FOLDER-STRUCTURE.md](docs/02-FOLDER-STRUCTURE.md): what every folder and file is for
3. [docs/03-CODE-WALKTHROUGH.md](docs/03-CODE-WALKTHROUGH.md): how the code works, file by file
4. [docs/04-BUILD-FLASH-TEST.md](docs/04-BUILD-FLASH-TEST.md): building, uploading, the hardware test checklist and troubleshooting

## Versions used

| Thing | Version |
|---|---|
| ESP-IDF | v6.1.1 (stable, November 2026) |
| LVGL | 9.6.0 |
| esp_lvgl_port | 2.9.3 |
| esp_lcd_gc9a01 | 2.0.4 |
| Chip | ESP32-S3FH4R2 (4 MB flash, 2 MB PSRAM), revision v0.2 |

Exact library versions are locked in `dependencies.lock`, so a build next year
uses the same code as today.
