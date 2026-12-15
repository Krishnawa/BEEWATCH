# 01 – Setting up a Linux PC for ESP-IDF

This is exactly what was done on the BEEWATCH development PC (Zorin OS 17.3,
which is based on Ubuntu 22.04). The same steps work on Ubuntu and Debian.

**Time needed:** about 15–20 minutes, mostly downloading.
**Disk space:** about 3 GB.

---

## What is ESP-IDF, and why not Arduino?

**ESP-IDF** (Espressif IoT Development Framework) is the official toolkit from
Espressif, the company that makes the ESP32-S3. It contains:

- the **compiler** that turns our C code into machine code for the chip,
- **drivers** for every part of the chip (SPI, PWM, ADC, Bluetooth, sleep…),
- **FreeRTOS**, a tiny operating system that runs several tasks at once,
- **idf.py**, one command that builds, uploads and monitors.

Arduino for ESP32 is actually built *on top of* ESP-IDF, but it hides most of
it. For a watch we need the hidden parts: deep sleep, power management, flash
partitions, Bluetooth LE. So we use ESP-IDF directly.

**LVGL** (Light and Versatile Graphics Library) is a free graphics library for
small screens. It gives us text with smooth fonts, circles, arcs, animations
and menus, instead of drawing every pixel by hand.

---

## Step 1 – Install the system packages

ESP-IDF needs a few standard Linux tools. Open a terminal and run:

```bash
sudo apt update
sudo apt install -y git wget flex bison gperf python3 python3-pip python3-venv \
     cmake ninja-build ccache libffi-dev libssl-dev dfu-util libusb-1.0-0
```

What these are, in short:

| Package | Why |
|---|---|
| `git`, `wget` | download ESP-IDF and libraries |
| `python3`, `python3-pip`, `python3-venv` | `idf.py` and its helpers are written in Python; `venv` gives ESP-IDF its own private Python so it can't clash with your system |
| `cmake`, `ninja-build` | the build system: works out what to compile, then compiles it fast |
| `ccache` | remembers compiled files so rebuilds are quicker |
| `flex`, `bison`, `gperf` | small tools some parts of the build use |
| `libffi-dev`, `libssl-dev`, `libusb-1.0-0` | libraries the tools link to |
| `dfu-util` | for USB firmware upload (not needed by us, but part of the official list) |

## Step 2 – Allow your user to talk to the watch over USB

When the watch is plugged in, Linux shows it as `/dev/ttyACM0`. By default only
the `dialout` group may use it. Two ways to fix that, we did both:

```bash
# a) A "udev rule": any Espressif USB device (vendor ID 303a) is usable by everyone.
#    Works immediately after re-plugging, no log-out needed.
echo 'SUBSYSTEMS=="usb", ATTRS{idVendor}=="303a", MODE="0666"' | \
     sudo tee /etc/udev/rules.d/99-espressif.rules
sudo udevadm control --reload-rules && sudo udevadm trigger

# b) Add yourself to the dialout group (takes effect after you log out and in).
sudo usermod -aG dialout $USER
```

Check: with the watch plugged in, `lsusb` should list
`303a:1001 Espressif USB JTAG/serial debug unit`, and `ls -l /dev/ttyACM0`
should show `crw-rw-rw-`.

## Step 3 – Download ESP-IDF

We keep ESP-IDF in `~/esp/`, outside the BEEWATCH repo. The folder name includes
the version, so a future version can sit next to it.

```bash
mkdir -p ~/esp
cd ~/esp
git clone -b v6.1.1 --depth 1 --recursive --shallow-submodules \
    https://github.com/espressif/esp-idf.git esp-idf-v6.1.1
```

- `-b v6.1.1` picks the stable release (check the
  [releases page](https://github.com/espressif/esp-idf/releases) for newer ones).
- `--depth 1` and `--shallow-submodules` skip the full history: much smaller download.
- `--recursive` also fetches the sub-libraries ESP-IDF includes.

## Step 4 – Install the compiler and Python tools

```bash
cd ~/esp/esp-idf-v6.1.1
./install.sh esp32s3
```

`esp32s3` means "only download the compiler for our chip", which saves space.
Everything goes into `~/.espressif/` (compilers, debugger, Python environment).
At the end it prints **"All done!"**.

## Step 5 – Load ESP-IDF in a terminal ("export")

Every new terminal needs this once before using `idf.py`:

```bash
. ~/esp/esp-idf-v6.1.1/export.sh
```

(The dot and the space at the start matter: they load the settings into *this*
terminal instead of a throw-away one.)

Tip: add a shortcut to the end of `~/.bashrc`:

```bash
alias get_idf='. ~/esp/esp-idf-v6.1.1/export.sh'
```

Then in any new terminal just type `get_idf`.

Check it worked:

```bash
idf.py --version        # prints: ESP-IDF v6.1.1
```

## Step 6 – Build the BEEWATCH firmware

```bash
cd ~/git/BEEWATCH/firmware
idf.py set-target esp32s3     # only the first time
idf.py build
```

The first build takes a few minutes. During it the **IDF Component Manager**
downloads LVGL and the display driver (listed in
`components/display/idf_component.yml`) into `managed_components/`.

Continue with [04-BUILD-FLASH-TEST.md](04-BUILD-FLASH-TEST.md) to upload it.

---

## Optional: VS Code

The command line is all you need, but Espressif also makes a VS Code extension
("ESP-IDF") with buttons for build/flash/monitor. If you install it, point it at
the existing installation (`~/esp/esp-idf-v6.1.1` and `~/.espressif`) instead of
letting it download a second copy.

## Before you change anything: a backup of the old firmware

Before the first ESP-IDF upload we saved everything that was in the watch's
4 MB flash (the Arduino demo) into a file:

```bash
python -m esptool --chip esp32s3 -p /dev/ttyACM0 -b 921600 \
       read-flash 0 0x400000 ~/esp/backups/beewatch-before-espidf.bin
```

To put it back later:

```bash
python -m esptool --chip esp32s3 -p /dev/ttyACM0 -b 921600 \
       write-flash 0 ~/esp/backups/beewatch-before-espidf-<date>.bin
```
