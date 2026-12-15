# 03 – How the code works, file by file

Every source file is heavily commented, so read this page side by side with the
code. This page gives the big picture and the "why".

---

## The journey from power-on to the status page

```
power on
  │
  ▼
ROM bootloader (inside the chip, cannot change)
  │  loads...
  ▼
ESP-IDF 2nd-stage bootloader  (prints "boot: ESP-IDF v6.1.1 2nd stage bootloader")
  │  reads the partition table, loads...
  ▼
our app: ESP-IDF starts FreeRTOS, memory, clocks
  │  then calls...
  ▼
app_main()                                   main/main.c
  ├─ display_init()                          components/display/display.c
  │     ├─ backlight PWM on GPIO21, at 0 %
  │     ├─ SPI bus on GPIO11/12
  │     ├─ GC9A01 reset + start-up commands
  │     └─ LVGL started in its own task (core 1)
  ├─ ui_init()                               main/ui.c   → builds all pages, shows splash
  ├─ fade backlight 0 → 70 %
  ├─ buttons_init()                          components/buttons/buttons.c
  │     └─ esp_timer checks GPIO0/GPIO1 every 10 ms
  ├─ wait 1.5 s, show STATUS page
  └─ loop forever: wait for a button event → handle_button()
```

---

## `components/board/include/board_pins.h`

Only names for numbers, e.g. `#define BOARD_LCD_BACKLIGHT 21`. Every other
file uses the *name*, never the number. If a future PCB moves a wire, this is
the only file to change.

## `components/display/display.c`

Three jobs:

**1. Backlight (PWM with the LEDC peripheral).**
The backlight is an LED switched by a transistor. We switch it on and off
20,000 times a second. If it's on 70 % of each cycle, it looks 70 % bright.
This is *Pulse Width Modulation*. The ESP32 has hardware for it called LEDC,
so the CPU doesn't have to do the switching. Brightness has 1024 steps
(10-bit).

**2. Talking to the GC9A01 (SPI + esp_lcd).**
- `spi_bus_initialize()` sets up the SPI wires (clock on 12, data on 11).
- `esp_lcd_new_panel_io_spi()` adds the display's chip-select (10) and
  data/command (9) pins and the speed (40 MHz).
- `esp_lcd_new_panel_gc9a01()` comes from Espressif's GC9A01 driver library. It
  knows the long list of secret start-up commands this display needs.
- `esp_lcd_panel_invert_color(true)`: IPS panels show inverted colours
  unless told otherwise.
- `esp_lcd_panel_mirror(true, false)`: flips the picture left-right to match
  how the panel is mounted.
- `LCD_RGB_ELEMENT_ORDER_BGR`: this panel stores colours as blue-green-red.

**3. Starting LVGL (esp_lvgl_port).**
`lvgl_port_init()` starts a FreeRTOS task that keeps LVGL running (redraws,
animations). `lvgl_port_add_disp()` connects LVGL to the panel.

LVGL does **not** keep a full copy of the screen in memory (that would be
240 × 240 × 2 = 115 KB). It draws 40 lines at a time into a 19 KB buffer,
sends that piece, and draws the next one. Two such buffers let it draw one
while the other is being sent ("double buffering").

`swap_bytes = true`: the ESP32 stores numbers low-byte-first, the display wants
high-byte-first. Without this, colours look scrambled.

## `components/buttons/buttons.c`

**The problem:** mechanical buttons "bounce". One press makes the pin flicker
between 0 and 1 for a few milliseconds.

**The fix (debouncing):** we read both buttons every 10 ms and only believe a
change once it has stayed the same for 30 ms.

**Press types:** once a press is confirmed, we count how long it is held:

```
press ──┬── released before 600 ms ───────────────► SHORT
        ├── still held at 600 ms ─► LONG (once)
        └── still held at 2000 ms ─► HOLD (once)
both held 5000 ms ────────────────────────────────► BOTH_5S
```

**Events and the queue:** instead of calling the app directly, the buttons code
puts a small "letter" (`button_event_t`) into a FreeRTOS **queue**. `app_main`
sleeps until a letter arrives. This keeps the two pieces of code independent,
and nothing is lost if the app is busy for a moment.

**GPIO0 is also the BOOT pin.** Holding BTN1 while plugging in or resetting puts
the chip in download mode. That's normal. (It's also a handy rescue: if a bad
firmware ever crashes in a loop, hold BTN1, plug in, and flash again.)

## `main/ui.c`

Builds the screens with LVGL. Each page is an LVGL *screen*; switching pages
is `lv_screen_load()`. Main building blocks used:

| LVGL thing | Used for |
|---|---|
| `lv_label` | all text |
| `lv_obj` with `LV_RADIUS_CIRCLE` | the button circles and test rings |
| `lv_arc` | the brightness ring around the edge |
| `lv_line` | the cross on the geometry page |
| `lv_timer` | updating the uptime text once per second |

Fonts are LVGL's built-in Montserrat in sizes 14, 20, 28 and 48 (switched on in
`sdkconfig.defaults`).

**The one big LVGL rule:** LVGL runs in its own task. Two tasks changing LVGL
objects at the same moment would corrupt the screen. So `main.c` always wraps
UI calls in `lvgl_port_lock()` / `lvgl_port_unlock()`, which makes the others
wait their turn. (`lv_timer` callbacks already run inside the LVGL task, so they
don't need the lock.)

## `main/main.c`

`app_main()` starts everything in order (see the diagram at the top), then
loops forever on `xQueueReceive()`, which sleeps until a button event
arrives. `handle_button()` decides what each event does (the table in the
README) and also prints it to the serial log with `ESP_LOGI`.

---

## Words you will keep meeting

| Word | Meaning |
|---|---|
| **GPIO** | a general-purpose pin; can be input or output |
| **SPI** | a fast 4-wire way to send bytes to a chip (clock, data, select, d/c) |
| **PWM** | fast on/off switching to make "in between" levels, e.g. brightness |
| **DMA** | hardware that copies memory to SPI by itself while the CPU does other work |
| **FreeRTOS task** | a function that runs "at the same time" as others, with its own stack |
| **Queue** | a FreeRTOS letterbox for passing messages between tasks safely |
| **esp_timer** | calls a function after a delay or repeatedly, with microsecond precision |
| **Component** | a folder of code with its own `CMakeLists.txt`; ESP-IDF's unit of building |
| **Header (`.h`)** | the "menu" of functions a `.c` file offers |
| **`ESP_ERROR_CHECK(x)`** | "if x failed, print why and restart". Good for bring-up. |
| **`ESP_LOGI(TAG, ...)`** | print an *Info* line to the serial monitor (also `LOGW` warning, `LOGE` error) |
| **`static`** (on a variable at file level) | private to this file |
