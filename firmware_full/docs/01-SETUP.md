# 01 – Setting up

## The firmware

Exactly the same tools as the bring-up firmware. If `firmware/` already builds
on your PC, you are done: follow [../../firmware/docs/01-SETUP.md](../../firmware/docs/01-SETUP.md)
otherwise.

Short version (Ubuntu / Debian / Zorin):

```bash
sudo apt install -y git wget flex bison gperf python3 python3-pip python3-venv \
     cmake ninja-build ccache libffi-dev libssl-dev dfu-util libusb-1.0-0
mkdir -p ~/esp && cd ~/esp
git clone -b v6.1.1 --recursive https://github.com/espressif/esp-idf.git esp-idf-v6.1.1
cd esp-idf-v6.1.1 && ./install.sh esp32s3
sudo usermod -aG dialout $USER     # then log out and in again
```

Every new terminal: `. ~/esp/esp-idf-v6.1.1/export.sh`

## The Android app

You need one of these:

- **Easiest: no tools at all.** Every push to GitHub builds the app
  automatically (GitHub Actions). Open the repository on GitHub →
  **Actions** → **Android app** → the newest run → download
  `beewatch-app-debug` → unzip → copy `app-debug.apk` to the phone and open it
  (allow "install unknown apps" for your file manager once).
- **Android Studio** (Ladybug or newer): *File → Open* the `android_app/`
  folder, wait for Gradle, press ▶ with the phone connected by USB
  (developer options + USB debugging on).

The phone needs Android 8.0 or newer with Bluetooth LE (practically every phone).
