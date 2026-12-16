# BEEWATCH MK3 – design notes (power section)

These notes collect what we learned from the MK2 power section, so the MK3
schematic starts from a better place. MK2 is not changed by this file.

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
- [ ] After the first MK3 boards: measure deep-sleep current and update `06-POWER-AND-DEEP-SLEEP.md`

---

## 6. Sources

- ME6217 datasheet: `Datasheet/POWER/1912111437_MICRONE-...ME6217C33M5G_C427602.pdf` (100 µA typ. quiescent, 100 mV typ. / 180 mV max. dropout at 300 mA, 800 mA only with VIN ≥ VOUT + 1 V)
- S-1206 datasheet: `Datasheet/POWER/S1206_E.pdf` (1 µA quiescent)
- LTC3549 datasheet: `Datasheet/POWER/3549f-2954640.pdf` (MODE low = Burst Mode, 50 µA)
- CXD5605 / RYS8830 datasheets: `Datasheet/RYS8830/` (current consumption by state)
- [ESP32-S3 schematic checklist (Espressif)](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html)
- [RT9080 datasheet (Richtek)](https://www.richtek.com/assets/product_file/RT9080/DS9080-09.pdf) (2 µA quiescent, 600 mA, TSOT-23-5 pinout)
- [DMP1045U product page (Digi-Key)](https://www.digikey.ca/en/products/detail/diodes-incorporated/DMP1045U-7/8545984) and the Diodes Inc. datasheet linked from it
- TPS63802, TPS62840, BQ25180, MAX17048, TPS22916, USBLC6-2: check the current datasheets on ti.com / analog.com / st.com before choosing; the figures above are typical values from memory of those datasheets and should be confirmed.
