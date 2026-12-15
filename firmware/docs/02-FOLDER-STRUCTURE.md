# 02 – What is in the `firmware/` folder

```
firmware/
├── CMakeLists.txt            ← "this is an ESP-IDF project called beewatch"
├── sdkconfig.defaults        ← our chosen chip / LVGL settings
├── dependencies.lock         ← exact versions of downloaded libraries (generated, commit it)
├── README.md                 ← overview, controls, quick start
├── .gitignore                ← tells git to ignore generated folders
│
├── main/                     ← THE APPLICATION
│   ├── CMakeLists.txt        ← which .c files belong to main
│   ├── main.c                ← app_main(): start-up + button handling
│   ├── ui.h                  ← list of UI functions
│   └── ui.c                  ← the LVGL screens (splash, status, test pages)
│
├── components/               ← OUR REUSABLE BUILDING BLOCKS
│   ├── board/
│   │   ├── CMakeLists.txt
│   │   └── include/board_pins.h   ← every GPIO number on the PCB, in one place
│   ├── display/
│   │   ├── CMakeLists.txt
│   │   ├── idf_component.yml      ← "please download LVGL + GC9A01 driver"
│   │   ├── include/display.h      ← what others may call
│   │   └── display.c              ← SPI + GC9A01 + backlight PWM + LVGL start
│   └── buttons/
│       ├── CMakeLists.txt
│       ├── include/buttons.h
│       └── buttons.c              ← debouncing, short/long/hold detection
│
├── docs/                     ← these guides
│
├── managed_components/       ← (generated) LVGL etc., downloaded automatically
├── build/                    ← (generated) compiled output, beewatch.bin
└── sdkconfig                 ← (generated) ALL settings, made from sdkconfig.defaults
```

## The idea behind the layout

ESP-IDF projects are built from **components**. A component is just a folder
with some `.c` files, a `CMakeLists.txt`, and usually an `include/` folder for
its header files. ESP-IDF itself is about 150 components (wifi, spi, freertos…).

We follow the same pattern for our own code: **one component per part of the
watch**. Why bother?

- **Each piece is small and easy to understand.** `buttons.c` knows nothing
  about the display, `display.c` knows nothing about buttons.
- **Easy to test and replace.** If MK-3 gets a different screen, only the
  `display` component changes.
- **Clear rules about who may use what.** Each `CMakeLists.txt` lists its
  dependencies (`REQUIRES`), so nothing is tangled by accident.

As the milestones progress, new components will appear next to these:
`imu`, `gnss`, `battery`, `buzzer`, `power`, `storage`, `ble`…

## `main/` versus `components/`

- `main/` is special: ESP-IDF always builds it, and it contains `app_main()`,
  the function where our program starts (like `setup()` in Arduino).
- `main` is the "boss": it starts the components and decides what happens when
  a button is pressed. Components never call `main`.

## The three kinds of file you will meet

| File | What it is |
|---|---|
| `*.c` | C source code: the actual instructions |
| `*.h` | Header: a list of functions/names a `.c` file offers to others. Like a menu. |
| `CMakeLists.txt` | Build instructions for that folder: which `.c` files, which other components it needs |

## Generated folders: never edit, never commit

| Folder/file | Made by | Delete it to… |
|---|---|---|
| `build/` | `idf.py build` | force a full rebuild (`idf.py fullclean` does the same) |
| `managed_components/` | the Component Manager | re-download libraries |
| `sdkconfig` | first build / `idf.py menuconfig` | go back to `sdkconfig.defaults` |

These are listed in `.gitignore`, so git ignores them. `dependencies.lock` **is**
committed on purpose: it pins exact library versions so every build is identical.

## Settings: `sdkconfig.defaults` vs `sdkconfig`

ESP-IDF has thousands of settings. The full list ends up in `sdkconfig` (over
2,000 lines, machine-written). We only keep the ~15 we care about in
`sdkconfig.defaults`, each with a comment explaining why. To explore every
setting with a menu:

```bash
idf.py menuconfig
```

If you find a setting you want to keep, copy its line into `sdkconfig.defaults`.
