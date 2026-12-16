# BEEWATCH MK3 – design notes (power section)

These notes collect what we learned from the MK2 power section, so the MK3
schematic starts from a better place, plus the new features planned for MK3
(section 6). MK2 is not changed by this file.

What was reviewed:

- `Kicad/BEEWATCH MK2/Battery&BMS.kicad_sch` (charger, power path, 3.3 V and 1.8 V LDOs, battery sense)
- `Kicad/BEEWATCH MK2/RYS8830.kicad_sch` (GNSS power switch, 0.92 V buck, level shifters)
- `Kicad/BEEWATCH MK2/ESP32.kicad_sch` (ESP32-S3 supply pins, USB-C, buzzer)
- The MK2 PCB file and `production/netlist.ipc`, to see what was actually built
- `Datasheet/POWER`, `Datasheet/RYS8830`, `Block diagrams/Power architecture.svg`
- `firmware_full/docs/06-POWER-AND-DEEP-SLEEP.md` and `firmware_full/components/board/include/board_pins.h`

Part numbers such as Q3 or R22 below are MK2 reference designators.

---

## 1. Short version

| # | Priority | What is wrong on MK2 | What to do on MK3 |
|---|---|---|---|
| 1 | **Check now** | The P-MOSFET symbol used for Q3 and Q8 (DMP1045U-7) has the wrong pin numbers for the real part | Fix the symbol (1 = G, 2 = S, 3 = D) or use a power-path charger |
| 2 | **Must** | GNSS chip antenna sits under the LCD and display-board copper | Move the antenna end out of the LCD's shadow, or add a u.FL / FPC antenna option |
| 3 | **Must** | The 3.3 V pull-up on the PPS line (R37 + D3) can push current into the GNSS when the GNSS is off | Use a proper level shifter on PPS like the UART lines |
| 4 | **Must** | Battery divider leaks into GPIO14 when "off", and measures the system rail, not the cell | High-side switch or high-value divider, on the cell side |
| 5 | **Must** | Charger STAT pull-up R22 is 220 Ω, so 15 mA flows while charging | 100 kΩ pull-up (or the GPIO's internal pull-up) |
| 6 | **Must** | No RC delay on CHIP_PU, no decoupling on VDD_SPI | 10 kΩ + 1 µF on CHIP_PU, 0.1 µF + 1 µF on VDD_SPI |
| 7 | Should | ME6217 3.3 V LDO draws about 100 µA all the time, which sets the deep-sleep floor | Low-Iq LDO (RT9080, 2 µA) or a buck-boost (TPS63802) |
| 8 | Should | The 1.8 V GNSS rail is made by an LDO, so about half the GNSS power is lost as heat | Small buck from the battery (TPS62840) |
| 9 | Should | Charger runs at 45 mA (about 10 h for a 400 mAh cell), no protection, no ship mode, no temperature sense | Charger with power path + ship mode + NTC (e.g. BQ25180), about 0.5C charge |
| 10 | Nice | No USB ESD / VBUS surge protection, no "USB plugged in" signal, small VBUS cap | Add ESD array, TVS, VBUS sense, 4.7–10 µF on VBUS |

The sections below explain each one.

---

## 2. Things that are actually broken (check these on your MK2 board too)

### 2.1 Q3 and Q8 pin numbers do not match the DMP1045U-7

The custom symbol `SM_PMOS:DMP1045U-7` numbers its pins **1 = D, 2 = G, 3 = S**.
The footprint is the standard `SOT-23-3`, and Diodes Inc. SOT-23 MOSFETs
(the same family as the DMG6968U used for Q1, Q2, Q4 and Q9, whose KiCad symbol
is 1 = G, 2 = S, 3 = D) are **1 = Gate, 2 = Source, 3 = Drain**.

The MK2 PCB pads therefore are:

| Part | Pad 1 (really the gate) | Pad 2 (really the source) | Pad 3 (really the drain) |
|---|---|---|---|
| Q3 (battery / USB power path) | VBAT (battery +) | VBUS | +VBAT (system) |
| Q8 (GNSS power switch) | GNSS_+1V8 | Q4 drain / R24 | +1V8 |

What that means in plain words:

- **Q3**: the battery only touches the gate of the MOSFET. On battery alone,
  nothing connects the battery to the system rail, so the watch should not
  run without USB. With USB plugged in, the board runs from USB through D2,
  which is why this might not have been noticed on the bench.
- **Q8**: the switch cannot turn the GNSS rail on and off as intended.

If your MK2 boards do run from the battery, check what part was really
fitted (or whether it was rotated or bodged). Either way, MK3 needs the symbol
fixed: take the pin numbers from the datasheet pin drawing, not from the
symbol library you found it in. A quick test before ordering: in the PCB
editor, hover each MOSFET pad and check that the pad number and pin name agree
with the datasheet.

The intended circuit (by the symbol) is right: battery on the drain, system
on the source, VBUS on the gate. It also needs a **100 kΩ pull-down from the
gate (VBUS) to GND**, otherwise the gate floats when USB is unplugged and the
system may run through the body diode with a 0.6 V loss. If MK3 uses a charger
with a built-in power path (section 4.3), Q3, D2 and this pull-down all go away.

### 2.2 GNSS antenna is under the LCD

The RYS8830 has its antenna on the module. On MK2 that end of the module is
under the round LCD and the display board, whose copper (ground pour, backlight,
metal frame) blocks and detunes the antenna. Expect slow or no fixes indoors and
weak ones outdoors.

For MK3, pick one:

1. Place the RYS8830 so its antenna end sticks out past the LCD outline,
   at the edge of the case, with the keep-out area from the REYAX datasheet
   free of copper on **all** layers and on the display board above it.
2. Or use a GNSS module/footprint with an RF pin and add a **u.FL connector
   or an FPC patch/flex antenna** that can be stuck to the inside of the case
   or bezel, away from the LCD.
3. If you can, do both: keep a footprint for an external antenna as a fallback.

Also keep the ESP32 chip antenna (AE1) and the GNSS antenna as far apart as
the round board allows, and keep the buck inductor L3 away from the GNSS
antenna.

### 2.3 PPS line can feed current into the switched-off GNSS

The 1PPS signal goes from the module through Schottky diode D3 to GPIO7, with
R37 (10 kΩ) pulling the ESP32 side up to **3.3 V**. When Q8 turns the GNSS
off, current can flow 3.3 V → R37 → D3 → the PPS pin of the unpowered module.
That can be up to about 0.25 mA in deep sleep, and it puts close to 3 V on a
pin that is rated for 1.8 V I/O.

MK3: give PPS the same BSS138 level shifter as the UART lines (gate on the
1.8 V rail), or use a single-bit translator with "Ioff" (partial power-down)
protection such as a 74AUP1T34 or SN74LVC1T45. The UART shifters (Q5, Q6) and
the reset shifter (Q7) do not have this problem.

### 2.4 Battery measurement leaks, and measures the wrong point

The divider is R44 (10 kΩ, top) and R45 (10 kΩ, bottom), switched by Q9 on the
**low** side, and the top connects to **+VBAT_IN** (after the power path).

- When Q9 is off, R44 still connects the battery to GPIO14. At a full battery
  (4.2 V) current flows through the GPIO's protection diode into the 3.3 V rail:
  about 40 µA, more with USB plugged in. It also puts the pin above its rated
  voltage. The firmware doc already lists this as the first deep-sleep suspect.
- +VBAT_IN is the system rail, so with USB plugged in it reads about 4.6 V
  (USB minus D2), not the cell.
- GPIO14 is on ADC2. On the ESP32-S3, ADC2 is shared with Wi-Fi. The current
  firmware does not use Wi-Fi, but if MK3 ever does, battery reads can fail.

MK3, pick one:

- **Simplest**: always-connected high-value divider on the cell, e.g.
  2 × 1 MΩ with 100 nF from the ADC pin to GND (the cap gives the ADC a
  low-impedance source). It draws about 2 µA, which is less than the leak today.
- **Switched**: put the switch on the **high** side (small P-MOSFET, gate
  driven through an N-MOSFET), so nothing touches the GPIO when off.
- **Best accuracy**: a fuel-gauge IC on I2C, e.g. MAX17048 (a few µA, gives
  state of charge in %, no ADC calibration needed).

Use an **ADC1** pin (GPIO1–GPIO10) for whatever analog reading remains.

### 2.5 Charger status pull-up is far too strong

The MCP73832 STAT pin is open-drain (pulls low while charging). On MK2 it has
R22 = 220 Ω to 3.3 V and R21 = 220 Ω in series to GPIO34. There is no LED on
the board, so while charging 3.3 V / 220 Ω ≈ **15 mA** is simply wasted. The
firmware doc mentions this too.

MK3: R22 = 100 kΩ (or no resistor and the GPIO's internal pull-up), R21 = 1 kΩ
or 0 Ω. If you want a charge LED, use LED + 1 kΩ to the system rail instead.

### 2.6 ESP32-S3 supply pins missing parts from Espressif's checklist

From the [ESP32-S3 schematic checklist](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html):

- **CHIP_PU** needs an RC delay, usually **10 kΩ to 3.3 V and 1 µF to GND**.
  MK2 has only R40 = 1 kΩ and a test point. Without the cap the chip can start
  before the rail is stable and fail to boot, especially with a slow-starting
  regulator or a nearly empty battery.
- **VDD_SPI (pin 29)** should have **0.1 µF and 1 µF** close to the pin. On MK2
  it is not connected to anything. On the ESP32-S3FH4R2 this pin powers the
  in-package flash and PSRAM, so it matters even though nothing external is
  attached.
- The checklist also asks for a 3.3 V supply that can give **at least 500 mA**,
  and, with 3.3 V flash, for VDD3P3_RTC to stay **above 3.0 V**. Both tie into
  the regulator choice below.

---

## 3. Where the battery power goes today

Rough deep-sleep budget on MK2 (estimates from datasheets, measure to confirm):

| Item | MK2 (µA) | MK3 target (µA) |
|---|---|---|
| 3.3 V regulator quiescent current (ME6217: 100 typ., 130 max.) | 100 | 2–11 |
| ESP32-S3 deep sleep with RTC timer | ~8 | ~8 |
| MPU-6050 cycle mode (depends on wake rate) | 10–140 | 10–20, or a few µA with a newer IMU |
| Battery divider leak (section 2.4) | 0–40 | ~2 |
| PPS pull-up leak (section 2.3) | 0–250 | 0 |
| 1.8 V LDO S-1206 (always on) | 1 | 0–1 |
| LCD panel in "sleep in" (always powered) | a few to tens | 0 with a load switch |
| **Total** | **~0.15–0.5 mA** | **~25–50 µA** |

At 0.3 mA a 400 mAh battery lasts about 55 days in deep sleep doing nothing.
At 40 µA it would be over a year (the cell's own self-discharge then matters
more). That gap is mostly the regulator and the two leaks.

---

## 4. Upgrades for MK3

### 4.1 3.3 V rail

**MK2:** ME6217C33M5G LDO from the battery, always on.

Problems:

- **Quiescent current about 100 µA**, which is the largest single item in deep
  sleep.
- **Dropout**: it needs about 3.45 V in to give 3.3 V out. Below that the rail
  follows the battery down, and the ESP32-S3 with 3.3 V flash wants at least
  3.0 V. So the last part of the battery (roughly 3.45 V → 3.2 V) is either
  unusable or run with a sagging rail. That is about 5–10 % of the cell's
  capacity.
- The 800 mA rating only applies with 1 V of headroom (VIN ≥ 4.3 V), which a
  Li-ion cell never gives it.

Options, in order of effort:

| Option | Quiescent | Notes |
|---|---|---|
| **RT9080-33GJ5** LDO | 2 µA typ. | 600 mA, same SOT-23-5 pinout as the ME6217 (1 VIN, 2 GND, 3 EN, 5 VOUT). Nearly a drop-in. Does not fix dropout. |
| **TPS63802** buck-boost | 11 µA | Gives a steady 3.3 V from 4.2 V all the way down to the cell's cut-off, and is a bit more efficient than an LDO at high battery voltage. Needs an inductor and more board area. |

Recommendation: if the round board has room, use the **TPS63802**: it fixes
both the quiescent current and the bottom of the battery. If space is tight,
the **RT9080** gets most of the deep-sleep gain with almost no layout change.
(The TPS7A02 has even lower quiescent current but is only rated 200 mA, which
is too little for the ESP32-S3 radio peaks.)

### 4.2 1.8 V GNSS rail

**MK2:** S-1206B18 LDO fed from the 3.3 V rail, then Q8 switches it to the
module, then the LTC3549 buck makes 0.92 V for the GNSS core.

The S-1206 itself is a good part (about 1 µA quiescent), and using the LTC3549
for the core is the efficient way Sony recommends. The loss is in the 1.8 V
stage: an LDO takes the same current from the battery as it gives the module,
so at a 3.8 V battery only 1.8 / 3.8 ≈ 47 % of that power reaches the GNSS.
With the GNSS tracking at roughly 10 mA, that is about 10 mA from the battery
where a buck would need about 5 mA. Since the GNSS is the biggest load after
the screen, this roughly halves the cost of GPS logging.

MK3: make 1.8 V with a small buck directly from the battery, e.g. **TPS62840**
(60 nA quiescent, 750 mA, output voltage set by one resistor, so 1.8 V is
easy). Keep the 0.92 V buck after it. Because the TPS62840 has an enable pin,
it can replace the Q8/Q4 switch: drive its EN from GPIO5 and add a 1 MΩ
pull-down so the GNSS stays off at boot.

### 4.3 Charger, power path, protection

**MK2:** MCP73832-2 linear charger, D2 Schottky from USB to the system, Q3 as
the battery switch (see 2.1), RPROG = R20 = 22 kΩ.

Problems:

- **Charge current is 1000 / 22 kΩ ≈ 45 mA.** The schematic says the cell is
  400 mAh (WLY902025; the firmware doc says 250 mAh, check which is right).
  At 45 mA a full charge takes about 9–10 hours.
- **No battery protection** on the board (over-discharge, over-current, short).
  Many small LiPo cells have a protection board built in, but check yours. If
  it does not, a deep discharge will ruin the cell.
- **No temperature sense.** For a cell strapped to a wrist and charged on a
  desk this is worth having.
- **No ship mode / hard off.** The watch drains the battery even on a shelf.
- The custom power path (D2 + Q3) needs the pin fix and the gate pull-down
  described in 2.1.

MK3 options:

- **Minimal change**: keep the MCP73832, set R20 ≈ 5.1 kΩ (about 200 mA,
  ≈ 0.5C for a 400 mAh cell, check the cell's maximum charge rate), fix Q3,
  add the 100 kΩ gate pull-down, and fix R22.
- **Better**: use a charger with built-in power path, ship mode and NTC input,
  e.g. **TI BQ25180** (I2C, up to 1 A, a separate SYS output so the watch runs
  from USB while the cell charges, ship mode at a few nA so a watch can sit in
  a box for months, battery FET with over-current protection). It replaces
  U4, D2, Q3, R20, R21, R22 and gives charge status over I2C.
- Whichever charger: make sure the cell has, or the board adds, a
  protection IC (e.g. DW01A + FS8205A) unless the charger covers it.

### 4.4 USB input

- Add an **ESD array** on D+/D− and VBUS, e.g. USBLC6-2SC6. A watch gets
  plugged in a lot, often by hand with static on it.
- Add a **TVS** on VBUS (e.g. a 5 V SMF/SOD-323 part) and raise VBUS bulk
  capacitance from 1 µF (C19) to 4.7–10 µF. Hot-plugging into ceramic caps
  rings above 5 V, and the MCP73832 is only rated to 7 V.
- Add a **VBUS sense** to a GPIO (100 kΩ / 100 kΩ divider), so the firmware
  knows when USB is plugged in even after charging has finished (today STAT
  looks the same for "charged" and "unplugged").
- CC pull-downs (R1, R2 = 5.1 kΩ) are correct, keep them.

### 4.5 Switching off things that stay powered

- **LCD**: the GC9A01 panel is on the 3.3 V rail all the time and only put in
  "sleep in" mode. A small load switch (e.g. TPS22916, about 10 nA off) on the
  display's 3.3 V lets deep sleep cut it completely. Make sure the SPI pins are
  held low (or high-Z) while it is off so they do not back-power it.
- **IMU**: the MPU-6050 is an old part. In cycle mode it costs 10–140 µA. A
  newer accelerometer/IMU with built-in wake-on-motion and step counting
  (e.g. BMA400, LIS2DW12, BMI270) runs at a few µA and can raise the wake
  interrupt itself. This is optional, but it is the next biggest deep-sleep
  item once the regulator is fixed.
- **WS2812 on the display board (D1)**: it is not fitted on MK2. If MK3 fits
  it, note that GPIO33 goes to the LED's **DOUT** (pin 2) instead of **DIN**
  (pin 4), and a WS2812 is rated for 3.5–5.3 V and draws current even when
  dark. Either power it from the battery through a switch, or drop it.

### 4.6 Small capacitor and layout notes

- C22 is 10 µF in **0402**. At 4 V a 6.3 V 0402 10 µF gives maybe 3–4 µF
  real capacitance. Use 0603 (or 0805) for the regulator input/output caps.
- Espressif asks for 10 µF on the main 3.3 V entry plus 1 µF near the VDD3P3
  pins, and an LC filter on VDD3P3 with an inductor rated ≥ 500 mA. MK2 has
  L1 = 2 nH with C9 = 0.1 µF; check L1's current rating for MK3.
- Keep the buck switch nodes (LTC3549 SW / L3, and any new TPS63802 or
  TPS62840) short, with their input caps right at the pins, and away from both
  antennas.

### 4.7 GNSS RTC clock input (RTC_CLK_IN) and GNSS sleep

**Question:** does the RYS8830 need an external 32.768 kHz clock on
RTC_CLK_IN for deep sleep?

**Answer: it is optional and MK2 wires it legally, but for MK3 fit one anyway (see the recommendation below).**

- The RYS8830 datasheet says pin 13 RTC_CLK_IN is a "32.768 kHz clock input"
  and **"must be connected to GND, if not used"**. MK2 ties it to GND through
  R30 (0 Ω), which is what the datasheet asks for.
- The Sony CXD5605 chip inside the module has its own **RC oscillator** for its
  RTC. The external clock is marked "(Optional)" in Sony's datasheet.
- What the external clock adds, from Sony's datasheet (chip-level figures):
  - **Accurate time while the GNSS sleeps.** The RC oscillator is calibrated
    only while the GNSS runs, and it drifts with temperature during sleep.
  - **Lower sleep current**:

    | Sleep state | With external clock | Without |
    |---|---|---|
    | Sleep 0 | 20 µA | 50 µA |
    | Sleep 1 / 2 | 10 µA | 40 µA |

  - The input must be 32.768 kHz within ±300 ppm, with any duty cycle from
    5–95 %. It is a 1.8 V logic input (VIH ≥ 0.7 × VDD), so **do not drive it
    with 3.3 V**.
- **No backup-supply pin**: the RYS8830 has no separate V_BCKP pin. Its only
  supply is VDD. The module "remembers" things in one of two ways:
  1. It stays powered in a **Sleep** state. Backup RAM and the RTC keep
     running, so a real hot start follows.
  2. It saves its backup data to its own flash with **@BUP** before power is
     cut.

**What MK2 firmware does today** (`firmware_full/components/gnss/gnss.c`):

- Before sleep it sends `@GSTP` and `@BUP`, then cuts the GNSS power.
- On the next start it sends `@GTIM` with the time from the ESP32's
  crystal-based clock, `@GPOS` with the last position, then `@GSR` (hot
  start).

The software guide says a hot start needs position, current time and the
saved data, and the ESP32 supplies the time. **So with the power-cut
approach the GNSS needs no RTC clock at all**, and it costs 0 µA between
fixes. This is the right default for a watch that fixes every few minutes or
less often.

**When an external clock would help**: only if MK3 keeps the GNSS powered in
Sleep 1/2 between frequent fixes (e.g. hiking track logging every 10–60 s),
instead of cutting power. Then the external clock cuts the module's sleep
current about four-fold and keeps its time accurate.

**MK3 recommendation (updated): fit the 32.768 kHz oscillator by default.**

Sony's datasheet says the internal RC oscillator is calibrated only while the
GNSS runs, and **drifts with temperature during sleep**. A watch goes from
wrist (~33 °C) to a cold table or a hot car, so any sleep-based GNSS mode
would lose time. The part costs about $1 and under 1 µA, so fit it rather
than leave it as an option.

1. **Fit by default** a tiny 1.8 V, 32.768 kHz CMOS oscillator, powered from
   the GNSS 1.8 V rail, with its output to RTC_CLK_IN.
   - Example: SiTime **SiT1532**, 1.5 × 0.8 mm, 900 nA, runs from 1.5–3.63 V,
     ±75–100 ppm, well inside the ±300 ppm the input needs. Any 1.8 V CMOS
     32.768 kHz oscillator in 2.0 × 1.6 mm also works and is often cheaper at
     LCSC.
   - Keep a **0 Ω to GND as a DNP fallback**. Fit **either** the oscillator
     **or** the 0 Ω, never both.
2. The firmware can then use either strategy:
   - **Power-cut** (`@BUP` + `@GTIM`/`@GPOS`, as today): best for fixes minutes
     or hours apart, 0 µA between fixes. The oscillator is off with the rail.
   - **Sleep 1/2** (`@SLP`/`@WUP`): best for frequent track logging. The
     module keeps an accurate RTC and backup RAM for a true hot start, at
     about 10 µA (chip figure) instead of about 40 µA.
3. **Do not** try to share the ESP32-S3's 32 kHz crystal:
   - A crystal cannot drive two chips.
   - The ESP32's clock-out pins stop in deep sleep.
   - They are 3.3 V signals.
4. If you use the "keep it in Sleep" mode, check every current on the GNSS
   rails during sleep:
   - The 0.92 V LTC3549 buck draws about 50 µA in Burst Mode, which would
     dwarf the module's own sleep current. Either switch its RUN pin off in
     sleep (if the module tolerates LDO_IN dropping in Sleep 1/2), or use a
     lower-quiescent buck such as a TPS62840 set to 0.9 V.
   - Use the PPS level-shifter fix from section 2.3, otherwise the PPS
     pull-up leak is still there.

---

## 5. MK3 power checklist

Copy this into the MK3 schematic review.

- [ ] Every MOSFET symbol: pad number ↔ G/S/D checked against the datasheet drawing
- [ ] GNSS antenna out from under the LCD, keep-out on all layers, or u.FL / FPC antenna
- [ ] PPS has a proper 1.8 V → 3.3 V shifter with no path from 3.3 V into the GNSS
- [ ] Battery sense on the cell, no leak when off, on an ADC1 pin (or fuel gauge)
- [ ] Charger STAT pull-up ≥ 47 kΩ
- [ ] CHIP_PU: 10 kΩ + 1 µF
- [ ] VDD_SPI: 0.1 µF + 1 µF
- [ ] 3.3 V regulator: quiescent ≤ 10 µA, ≥ 500 mA, rail ≥ 3.0 V down to cut-off
- [ ] 1.8 V GNSS rail from a buck, with EN from a GPIO and a pull-down
- [ ] Charge current set for the real cell (≈ 0.5C), with power path, ship mode, NTC
- [ ] Battery protection present (in the cell or on the board)
- [ ] USB: ESD array, VBUS TVS, 4.7–10 µF VBUS, VBUS sense to a GPIO
- [ ] Load switch for the LCD (optional), lower-power IMU (optional)
- [ ] Bulk caps in 0603 or larger
- [ ] GNSS RTC_CLK_IN: 1.8 V 32.768 kHz oscillator fitted (SiT1532 or similar), 0 Ω to GND as DNP fallback
- [ ] After the first MK3 boards: measure deep-sleep current and update `06-POWER-AND-DEEP-SLEEP.md`

## 6. New features for MK3

You asked for: a battery fuel gauge, a crown dial (if it is easy), a light
sensor, a haptic driver, wireless charging, a magnetometer, a brighter,
better **touch** display, and a better IMU, plus a check that the ESP32-S3
can run it all (section 6.9). The rule for every pick: **very small footprint and budget
friendly**, and every part must be one JLCPCB/LCSC can assemble.

The reference design is
[PasseRapport/Dive_Computer V2](https://github.com/PasseRapport/Dive_Computer/tree/main/V2).
It runs on an nRF52833 rather than an ESP32, but the peripherals carry over.
It uses a TMAG3001 Hall sensor for its encoder, a VEML6035 light sensor, a
LIS2MDL magnetometer, a DRV2624 haptic driver with a Vybronics 4 × 10 mm LRA,
a BQ51052B Qi receiver with a Würth Ø15 mm coil, and a JDI LPM013M091A 1.34"
reflective colour LCD. Where that part is expensive, hard to solder or out of
stock, a cheaper or smaller part is picked below.

Prices are LCSC "from" prices seen in December 2026, rounded. They move, and
stock changes week to week, so check them again on the day you order.

### 6.1 Summary of picks

| Feature | Pick | Package | Price (approx.) | Pins on ESP32 | Instead of (in Dive_Computer V2) |
|---|---|---|---|---|---|
| Fuel gauge | **MAX17048G+T10** | DFN-8, 2 × 2 mm | $1.15 | I2C + 1 optional alert | – |
| Crown dial | **TMAG5273A1** Hall sensor + small magnet on the stem | SOT-23-6 | ~$1 + magnet | I2C + 1 interrupt | TMAG3001 (smaller WCSP, harder to place by hand) |
| Light sensor | **LTR-303ALS-01** | DFN-6, 2 × 2 mm | $0.30 | I2C + 1 optional interrupt | VEML6035 |
| Haptics | **DRV2605L** + coin LRA or ERM motor | VSSOP-10, 3 × 3 mm | $0.80 + motor $0.5–2 | I2C + 1 enable | DRV2624 (WCSP) |
| Wireless charging | **BQ51050B** Qi receiver/charger + Würth **760308101219** Ø15 mm coil | VQFN-20 4.5 × 3.5 mm (or DSBGA 3 × 1.9 mm) | ~$4–5 + coil | 1–2 (charge status, optional enable) | BQ51052B (4.35 V version) |
| Magnetometer | **QMC5883P** | LGA-16, 3 × 3 mm | $0.90 | I2C only | LIS2MDL ($3+, out of stock at LCSC) |
| Display | **1.43" round AMOLED, 466 × 466, CO5300 driver, QSPI, touch version** (FT3168 / CHSC6417 touch on the FPC) | FPC, 24 pins | ~$10–20 bare panel (estimate) | 9 display + 2 touch | JDI LPM013M091A |
| IMU | **BMI270** (replaces MPU-6050) | LGA-14, 2.5 × 3 mm | ~$1.25 | I2C + 1 interrupt | LIS2DUX12 (accelerometer only) |
| Controller | **ESP32-S3R8** + 16 MB QSPI flash (replaces ESP32-S3FH4R2) | QFN-56 7 × 7 mm + WSON-8 | ~$2.10 + ~$1 | – | nRF52833 |

All the sensors share the **one I2C bus** MK2 already has (GPIO3/GPIO4).
Their addresses do not clash, but check each one against the final list.

### 6.2 Battery fuel gauge: MAX17048

- **What it does**: tells you the battery percentage directly, using a model
  of a Li-ion cell (ModelGauge). It needs no sense resistor and no
  calibration, and talks over I2C.
- **Why this one**: 2 × 2 mm, about $1, about 23 µA when running and about
  3 µA in its automatic hibernate. There is a ready ESP-IDF component
  (`espp/max1704x`) and Arduino libraries for it.
- **Cheaper option**: Cellwise **CW2015** ($0.42, TDFN 2 × 3 mm). It works,
  but its English documentation is thin and it wants a battery profile
  loaded. Use it only if the $0.70 difference matters.
- **Wiring**: CELL and VDD go to the battery (before any switch), plus I2C.
  ALRT is an open-drain low-battery alert and is optional.
- **What it replaces**: the R44/R45/Q9 divider and the GPIO14/GPIO36 pins
  (section 2.4). That fixes the leak and frees two GPIOs.

### 6.3 Crown dial: TMAG5273 + magnet (yes, it is reasonably easy)

How it works: a small **diametrically magnetised** NdFeB disc magnet
(e.g. Ø3 × 1 mm) is glued to the inner end of the crown stem. A 3-axis Hall
sensor on the PCB edge sees the field turn as the crown turns, and its
built-in angle calculator (CORDIC) gives the angle over I2C. Firmware turns
angle changes into "scroll up / down".

- **Why this way**: there are no wires through the case, so the case stays
  sealed. The crown is just a shaft in an O-ring. There are no contacts to
  wear out, and the electronics are a single chip.
- **TMAG5273**: SOT-23-6 (2.9 × 2.8 mm), about $1. It uses about 1 µA in
  "wake-up and sleep" mode, where it watches for a change in field and pulls
  its INT pin low. That pin can wake the ESP32 from deep sleep, so turning
  the crown wakes the watch.
- **Smaller option**: TMAG3001, used in the reference design, comes in a tiny
  WCSP. It is fine for JLC assembly but impossible to rework by hand.
- **Crown press**: pushing the stem moves the magnet closer, and the sensor
  sees a stronger field. Firmware can treat a jump in field strength as a
  "click", so no extra switch is needed. If that feels unreliable, put a
  small side-actuated tact switch behind the stem.
- **What makes it "medium" and not "easy"** is the mechanics, not the
  electronics. A 3D-printed case needs a brass or steel tube (or a
  printed boss) for the stem, an O-ring groove, and a stop so the stem cannot
  pull out. Prototype the crown on a test print first.
- **Watch out**: the crown magnet disturbs the magnetometer (6.7). Put them on
  opposite sides of the board.

### 6.4 Light sensor: LTR-303ALS-01

- Lets the firmware set the display brightness automatically. With an AMOLED
  this saves real power outdoors versus indoors.
- 2 × 2 mm, about $0.30, I2C, with an optional interrupt pin. It sits in
  standby between readings; read it once every few seconds while the screen
  is on and never in deep sleep.
- **LTR-329ALS-01** is the same sensor without the interrupt pin, if you need
  one fewer GPIO.
- **Enclosure**: it needs a window. Either place it under the cover glass
  just outside the display's active area, with a small black-printed or
  painted gap around it so the screen's own light does not reach it, or put a
  small clear light pipe through the bezel. Under a dark-tinted window the
  reading drops a lot. The VEML6035 (reference design) is made for that,
  so switch to it if the window ends up dark.

### 6.5 Haptic driver: DRV2605L + small motor

- **DRV2605L** (VSSOP-10, about $0.80) drives either an **LRA** (sharp, crisp
  "taps", like a phone) or an **ERM** coin motor (cheaper, softer buzz). It has
  more than 100 built-in effects, so firmware just says "play effect 47" over
  I2C. It also brakes the motor, so taps feel short and clean.
- **Motor**:
  - LRA: an 8–10 mm coin LRA or the Vybronics VLV041035L (4 × 10 mm bar)
    from the reference design, about $1–2.
  - ERM: an 8 × 2.7 mm coin ERM motor, about $0.30–0.50.
- **Power**: the DRV2605L runs straight from the battery (2.0–5.2 V). The
  motor takes roughly 60–90 mA, but only while it buzzes. Hold EN low the
  rest of the time.
- **Even cheaper**: one N-MOSFET + diode + ERM motor, the same circuit as the
  MK2 buzzer driver (Q1, D4). That gives on/off and PWM strength but no crisp
  LRA effects. Since you asked for a haptic driver, the DRV2605L is the pick.
- **Enclosure**: the motor needs a flat pocket (coin) or slot (bar), stuck
  down with its adhesive pad to the case or the battery, not the PCB, so the
  case vibrates. Keep it away from the magnetometer and the GNSS antenna.
- The buzzer could go to save space, since haptics cover alerts. Keep it if
  you want audible alarms.

### 6.6 Wireless charging: Qi with BQ51050B, or pogo pins on a budget

**Qi option (what you asked for):**

- **BQ51050B**: a Qi receiver **and** a 4.2 V Li-ion charger in one chip
  (about $4–5). The reference uses the BQ51052B, which is the 4.35 V
  version. Use the BQ51050B for a standard 4.2 V cell.
- **Coil**: Würth **760308101219**, Ø15 × 0.6 mm, 11.8 µH, the same coil as the
  reference. It comes with ferrite backing, which shields the battery and PCB
  from the field.
- **Parts count**: about 10–12 small passives (two resonant caps, the
  communication caps, and so on), copied from the datasheet's typical circuit.
- **USB still works**: the chip has an **AD** input for a wired adapter. Feed
  USB VBUS into it (with the small P-MOSFET its AD-EN pin drives) and this one
  chip charges from either Qi or USB. In that case **drop the MCP73832**, and
  forget the BQ25180 idea from section 4.3: two chargers on one cell is
  messy.
- **Status**: the CHG pin (open-drain, low while charging) goes to one GPIO.
  The fuel gauge already gives you the percentage.
- **Enclosure**: this has the biggest effect on the case.
  - The coil goes flat on the inside of the **caseback**, centred.
  - The caseback must be **plastic, not metal**, and thin. Keep the coil
    within about 3 mm of the charger surface.
  - The coil, its ferrite and the battery stack up, so expect the watch to
    get about 0.6–1 mm thicker.
  - A cheap 5 W Qi pad works, but alignment matters with a 15 mm coil. A
    printed cradle or a small magnet ring helps.
  - Charging is slower and warmer than USB, so expect around 150–300 mA.

**Budget option (cheapest, smallest):** two **magnetic pogo pins** on the
caseback, plus a matching magnetic USB cable. It costs about $1–2, adds no
chip, and is how most cheap smartwatches do it. You lose "drop it on any Qi
pad", and the contacts need to be gold-plated and sealed with glue or an
O-ring.

My suggestion: do the Qi circuit on MK3 since you want it, but **leave a
footprint for pogo pins too**. If Qi alignment or heat is a problem in the
case, you can still charge.

### 6.7 Magnetometer (compass): QMC5883P

- 3 × 3 mm LGA, about $0.90, I2C only. It is widely used, and Arduino and
  ESP-IDF drivers exist. **It showed out of stock at LCSC when checked**, so
  have a backup ready:
  - **MMC5603NJ** (Memsic, tiny 0.8 mm WLCSP, about $1)
  - **LIS2MDL** (2 × 2 mm, used in the reference design, but $3+ and also out
    of stock at LCSC)
- **Placement matters more than the part**. Keep it as far as possible from:
  - the crown magnet (6.3)
  - the haptic motor and the buzzer (both contain magnets)
  - the Qi coil and its ferrite
  - battery and charger current paths, and the buck inductors
- Fixed offsets from parts that do not move can be calibrated out with the
  usual "draw a figure 8" routine. The crown magnet **moves** when turned, so
  put it on the opposite side of the board.
- Use the accelerometer for tilt compensation. If you replace the MPU-6050
  (section 6.11), the BMI270 + this magnetometer gives a good compass.

### 6.8 Brighter, better display: 1.43" round AMOLED (CO5300, QSPI)

Today: GC9A01 1.28" IPS LCD, 240 × 240, SPI, with an LED backlight that is the
biggest power user (25–45 mA while on, per the firmware docs).

**Pick: 1.43" round AMOLED, 466 × 466, CO5300 driver, QSPI.** The same kind of
panel is on Waveshare's ESP32-S3-Touch-AMOLED-1.43 board, so the ESP32-S3
pairing is proven, and LVGL drivers exist.

- **Brightness**: about 450–500 cd/m² typ. (panel datasheet, without cover
  glass; Waveshare quotes 350 cd/m²). Contrast is far higher than the LCD
  because black pixels are switched off, so it reads much better outdoors.
- **Power**: AMOLED power depends on what is lit. A full white screen is
  roughly 17 mA. A typical watch face (black background, white/coloured hands)
  is a few mA. So it is usually **less** than the MK2 backlight, and also
  brighter. Use dark watch faces.
- **Sleep**: it can go into "deep standby" (about 2 µA), or switch off its
  enable pin in deep sleep.
- **Supplies**: the panels sold as modules have the AMOLED power IC on the
  FPC. They need:
  - VCI 3.3 V
  - IOVCC 1.8–3.3 V (use 3.3 V)
  - a VBAT pin (battery) for the on-FPC power IC
  - an enable pin
  
  Check the exact panel's datasheet: some bare panels need an external
  ELVDD/ELVSS power chip.
- **Touch** comes on many of these FPCs (FT3168 / CHSC6417-class over I2C,
  plus INT and RST). It is optional but almost free, and it pairs well with
  the crown.
- **Memory**: one full frame is 466 × 466 × 2 bytes ≈ 434 KB. That is more
  than the internal RAM, so LVGL must use partial buffers in internal RAM
  plus the 2 MB PSRAM in the ESP32-S3FH4R2. That works, but the quad PSRAM
  limits full-screen animation speed. If smooth animation matters, consider
  an ESP32-S3 with **octal PSRAM** (e.g. ESP32-S3R8 + external flash), at
  the cost of GPIO33–37.
- **Burn-in**: AMOLED can burn in with an always-on face. Shift the face by a
  pixel or two every minute and dim the always-on mode.
- **Size**: the panel outline is about 39 × 39 mm of glass on a ~45 mm
  substrate. The MK2 1.28" LCD is ~32 mm across its active area. **The case
  must grow** (about 46–48 mm diameter), and the bezel and display seat need
  redesigning. If that is too big, 1.32" 466 × 466 round AMOLEDs also exist
  (Waveshare has an ESP32-S3 board with one).
- **Alternatives**:
  - *Keep GC9A01*: cheapest (~$3), but it will not be noticeably brighter.
  - *Reflective MIP LCD* (the reference uses JDI LPM013M091A, 1.34",
    320 × 300): readable in full sun with the backlight off, and µW-level
    power for always-on. It is dim indoors without its backlight, costly and
    hard to buy new. Choose it only if battery life beats looks.

### 6.9 Can the ESP32-S3 do all of this? Yes. Which ESP32-S3, and the pin map

**Short answer: yes, keep the ESP32-S3.** Waveshare's
ESP32-S3-Touch-AMOLED-1.43 board already runs this kind of panel, with FT3168
touch and a QMI8658 IMU on an ESP32-S3, with Wi-Fi and BLE. So the
display, touch and sensors are a proven combination. The other parts
(GNSS on a UART, and the I2C sensors) add very little CPU load. The
firmware you already have (ESP-IDF, LVGL, BLE) carries over.

**What to change: use the ESP32-S3R8 + external 16 MB flash instead of the
ESP32-S3FH4R2.**

| | ESP32-S3FH4R2 (MK2) | ESP32-S3R8 (MK3 suggestion) |
|---|---|---|
| PSRAM | 2 MB quad | 8 MB **octal** (about twice as fast) |
| Flash | 4 MB inside | none inside: add 16 MB QSPI flash (e.g. W25Q128JV in WSON-8, about $1) |
| Price (LCSC) | ~$2–3 | ~$2.10 + flash |
| GPIO33–37 | free | used by the octal PSRAM |
| Why | – | A 466 × 466 frame is 434 KB. Octal PSRAM lets LVGL redraw it smoothly, and 16 MB holds watch faces, fonts and maps. This is the chip Waveshare uses with this display. |

The FH4R2 would still *work* with partial redraws, just with slower full-screen
animation. If MK3 runs out of pins it is the fallback, because it frees
GPIO33–37.

**Where the ESP32-S3 is weaker**: Bluetooth power. While connected, its radio
costs several times more than a Nordic nRF chip's. Firmware can keep that
reasonable with long BLE connection intervals and light sleep. This is the
only real reason to consider another controller:

- **nRF52840 / nRF5340** (Nordic): much better BLE battery life, but only
  256–512 KB RAM, no PSRAM, and slower. Driving a 466 × 466 colour AMOLED smoothly
  is hard. That is why the Dive_Computer V2 uses a low-colour reflective LCD
  with its nRF52833.
- **Ambiq Apollo4 + a BLE chip**: what some commercial watches use. It is very
  low power with a graphics engine, but costs more, has fewer hobby tools,
  and would mean rewriting all the firmware.

Neither is worth it for MK3. Stay on ESP32-S3 and spend the effort on the
power fixes in section 4.

**Pin map for ESP32-S3R8** (GPIO26–37 are taken by flash and PSRAM, 19/20 by
USB, 43/44 kept for the console, and 45/46 left alone because they are
strapping pins. **GPIO45 high at boot switches the flash supply to 1.8 V.**
**Only GPIO0–21 can wake the chip from deep sleep**, so those go to
interrupts.)

| GPIO | MK3 use | Wake pin? |
|---|---|---|
| 0, 1 | Buttons (keep one or two, even with crown and touch) | yes |
| 2 | Buzzer, or **spare** if haptics replace it | |
| 3, 4 | I2C: IMU, compass, light, fuel gauge, haptics, crown, touch, (charger) | |
| 5, 6, 7 | GNSS EN, RST, PPS | |
| 8 | Crown interrupt (TMAG5273) | yes |
| 9 | Touch interrupt | yes |
| 10 | Charger CHG (can wake the watch when you put it on charge) | yes |
| 11 | Display TE (tearing sync, optional) | |
| 12 | Touch reset | |
| 13 | IMU interrupt (raise-to-wake, steps) | yes |
| 14 | Haptic EN | |
| 15, 16 | 32.768 kHz crystal (keep: accurate time in deep sleep) | |
| 17, 18 | GNSS UART TX, RX | |
| 21 | Display enable (power IC on the FPC) | |
| 38, 39 | Display QSPI CS, CLK | |
| 40, 41, 42, 47 | Display QSPI D0–D3 | |
| 48 | Display reset | |

It fits, with GPIO2 spare if the buzzer goes. The fuel gauge's alert pin is
not wired; firmware reads the gauge on a timer, which it already does for
the battery. If you need more pins later: drop TE (GPIO11), or share one reset
line between display and touch. This is a draft: confirm it against the
ESP32-S3 datasheet's pin tables when drawing the MK3 schematic.

### 6.10 Touch

Use the **touch version** of the 1.43" AMOLED. The touch controller sits on
the display's FPC, so it adds no chip to the main board:

- **Controller**: FT3168 (Waveshare's panel) or CHSC6417 (Panox TR143R2404A).
  Both are I2C, with INT and RST lines. They share the main I2C bus, or a
  separate one if their address clashes. LVGL and ESP-IDF drivers exist for
  both FocalTech and Chipsemi controllers.
- **Supply**: TP_VCC 3.3 V.
- **Sleep**: either put the touch controller fully to sleep in deep sleep
  (the watch wakes by button, crown or wrist raise), or leave it in its
  low-power "monitor" mode so a tap wakes the watch. The second costs extra
  current all the time. Measure it before choosing. Start with
  "raise or crown to wake".
- **Enclosure**: touch works through the cover glass that is already on the
  panel. Do not add a second glass or a gap above it, and keep the case lip
  from pressing on the touch area.
- **Price**: the touch version costs a few dollars more than the plain
  panel. Exact prices vary by seller.

### 6.11 IMU (replacing the MPU-6050): BMI270

| | MPU-6050 (MK2) | **BMI270** (pick) | QMI8658A (cheaper backup) |
|---|---|---|---|
| Size | 4 × 4 mm QFN-24 | **2.5 × 3 mm** LGA-14 | 2.5 × 3 mm LGA-14 |
| Price (LCSC) | – | ~$1.25 (in stock) | ~$1.01 |
| Made for | general use (discontinued design) | **wearables** | phones and gadgets |
| Step counter on the chip | no | **yes, tuned for the wrist** | yes (pedometer) |
| Gestures / wrist raise | no (firmware does it) | **yes** (wrist gestures, any/no-motion) | wake-on-motion, tap |
| Power | 10–140 µA in cycle mode | 685 µA with the gyro at full rate; accelerometer-only low-power mode much lower | similar class |

**Why BMI270**:

- Bosch designed it for smartwatches and fitness bands. Step counting and
  wrist gestures run **inside the sensor**, so the ESP32 can stay in deep
  sleep while steps are counted. On MK2 the watch has to wake up to count
  steps.
- It is small, cheap and in stock.
- It also has a gyroscope, for games and for tilt-compensating the compass
  (6.7).

**One firmware note**: the BMI270 needs an 8 KB configuration file written to
it at every power-up. Bosch's open-source driver (BMI270_SensorAPI, also on
Arduino and ESP-IDF) does this for you. **QMI8658A** is the backup: a little
cheaper, used on the Waveshare board, but its step counter is less proven for
wrist use.

Keep the IMU away from the haptic motor (vibration shows up as fake steps)
and near the centre of the board.

### 6.12 What the new parts cost in battery


| Part | While the watch is awake | In deep sleep |
|---|---|---|
| AMOLED | ~3–17 mA depending on content and brightness | ~2 µA (deep standby) or 0 (enable off) |
| Fuel gauge MAX17048 | ~23 µA | ~3 µA (always on, it must keep tracking) |
| Crown TMAG5273 | ~2.3 mA only while sampling fast; use ~1 µA wake mode | ~1 µA (watching for a turn) |
| Touch controller | small, while the screen is on | 0 if put to sleep; more if left in monitor mode to wake on tap |
| IMU BMI270 | accelerometer + step counter running; gyro only when needed | accelerometer-only low-power mode, counting steps on its own |
| Light sensor LTR-303 | short readings every few seconds | standby |
| Magnetometer | only while the compass page is open | suspend |
| Haptics DRV2605L | 60–90 mA, only while buzzing | EN low, ~0 |
| Qi receiver BQ51050B | powered by the charger's field | 0 |

So the new features add **about 5–10 µA** to deep sleep. That is small next
to the regulator fix in section 4.1, and the AMOLED should **reduce**
screen-on current compared with the MK2 backlight.

### 6.13 How the case changes (summary)

- **Diameter grows** to fit the 1.43" AMOLED (about 46–48 mm), unless you
  choose the 1.32" panel. A new bezel and display seat are needed.
- **Crown**: side hole with a tube/bushing and an O-ring, aligned with the
  Hall sensor on the PCB edge. The stem must be retained.
- **Caseback**: plastic and thin over a centred Ø15 mm Qi coil, about
  0.6–1 mm more height. Add pogo-pin holes if you keep that fallback.
- **Light sensor window**: a small clear area in the cover glass print, or a
  light pipe.
- **Motor pocket**: glue the motor to the case or battery so the vibration
  reaches the wrist.
- **GNSS antenna** (section 2.2) still needs its clear area. A bigger display
  makes this harder, so plan the antenna position first.
- **Placement**: compass on the opposite side from the crown magnet, motor,
  Qi coil and buck inductors.

---

## 7. Sources

- ME6217 datasheet: `Datasheet/POWER/1912111437_MICRONE-...ME6217C33M5G_C427602.pdf` (100 µA typ. quiescent, 100 mV typ. / 180 mV max. dropout at 300 mA, 800 mA only with VIN ≥ VOUT + 1 V)
- S-1206 datasheet: `Datasheet/POWER/S1206_E.pdf` (1 µA quiescent)
- LTC3549 datasheet: `Datasheet/POWER/3549f-2954640.pdf` (MODE low = Burst Mode, 50 µA)
- CXD5605 / RYS8830 datasheets: `Datasheet/RYS8830/` (current consumption by state)
- [ESP32-S3 schematic checklist (Espressif)](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html)
- [RT9080 datasheet (Richtek)](https://www.richtek.com/assets/product_file/RT9080/DS9080-09.pdf) (2 µA quiescent, 600 mA, TSOT-23-5 pinout)
- [DMP1045U product page (Digi-Key)](https://www.digikey.ca/en/products/detail/diodes-incorporated/DMP1045U-7/8545984) and the Diodes Inc. datasheet linked from it
- [Dive_Computer V2 reference design](https://github.com/PasseRapport/Dive_Computer/tree/main/V2) (part choices and datasheets in `V2/Hardware/Datasheets`)
- [1.43" AMOLED panel datasheet, CO5300 (Panox TR143R2404A)](https://www.panoxdisplay.com/uploadfile/datasheet/TR143R2404A.pdf) and [Waveshare ESP32-S3-Touch-AMOLED-1.43](https://www.waveshare.com/esp32-s3-touch-amoled-1.43.htm)
- [TMAG5273 (TI)](https://www.ti.com/product/tmag5273): SOT-23-6, 1 µA wake-and-sleep, built-in angle calculation
- [BQ51050B (Digi-Key)](https://www.digikey.com/en/products/detail/texas-instruments/BQ51050BYFPR/4341423): about $4–5
- RYS8830 datasheet and software guide, CXD5605 datasheet: `Datasheet/RYS8830/` (RTC_CLK_IN optional, tie to GND if unused; ±300 ppm; sleep current with/without external clock; @SLP, @BUP, @GTIM)
- [SiT1532 (SiTime)](https://www.sitime.com/products/32-khz-mpower-oscillators/32-khz-oscillators/sit1532)
- [Bosch BMI270](https://www.bosch-sensortec.com/products/motion-sensors/imus/bmi270/), [BMI270 at LCSC](https://www.lcsc.com/product-detail/C2836813.html), [QMI8658A at LCSC](https://www.lcsc.com/product-detail/C3021082.html), [ESP32-S3R8 at LCSC](https://www.lcsc.com/product-detail/C2913194.html)
- LCSC listings: [MAX17048](https://www.lcsc.com/product-detail/C2682616.html), [CW2015](https://www.lcsc.com/product-detail/C881838.html), [LTR-303ALS-01](https://www.lcsc.com/product-detail/C364577.html), [DRV2605L](https://www.lcsc.com/product-detail/C527464.html), [QMC5883P](https://www.lcsc.com/product-detail/C2847467.html), [LIS2MDL](https://lcsc.com/product-detail/3D-Magnetic-Sensors_STMicroelectronics-LIS2MDLTR_C919695.html)
- TPS63802, TPS62840, BQ25180, MAX17048, TPS22916, USBLC6-2: check the current datasheets on ti.com / analog.com / st.com before choosing; the figures above are typical values from memory of those datasheets and should be confirmed.
