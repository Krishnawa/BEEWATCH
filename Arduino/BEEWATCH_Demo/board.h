// BEEWATCH MK2 board definitions (pins taken from the KiCad PCB netlist)
#pragma once

// Buttons (active low, 10k pull-ups on the board). GPIO0 is also the BOOT strap:
// don't hold it while powering on or resetting.
#define PIN_BTN1        0     // SW1: "Mode"   - short: next page, long: screen off
#define PIN_BTN2        1     // SW2: "Action" - short/long: page action

// Buzzer (magnetic, loudest near 2.7 kHz) through MOSFET Q1
#define PIN_BUZZER      2

// MPU-6050 IMU on I2C (address 0x68), INT is push-pull active high
#define PIN_I2C_SDA     3
#define PIN_I2C_SCL     4
#define PIN_IMU_INT     13
#define IMU_ADDR        0x68

// RYS8830 GNSS
#define PIN_GPS_EN      5     // high = powered
#define PIN_GPS_RST     6     // high = run
#define PIN_GPS_PPS     7     // 1 pulse per second
#define PIN_GPS_TX      17    // ESP32 -> GNSS RXD
#define PIN_GPS_RX      18    // ESP32 <- GNSS TXD
#define GPS_BAUD        115200

// Display: SPI pins live in the TFT_eSPI setup file (SCK 12, MOSI 11, CS 10, DC 9, RST 8)
#define PIN_BACKLIGHT   21

// Battery: divider 10k/10k switched by Q9 (GPIO36), read on GPIO14 (ADC2)
#define PIN_BAT_SENSE   14
#define PIN_BAT_EN      36
#define PIN_CHG_STAT    34    // MCP73832 STAT: low while charging

// Local time zone (minutes from UTC). India = +330.
#define UTC_OFFSET_MIN  330
