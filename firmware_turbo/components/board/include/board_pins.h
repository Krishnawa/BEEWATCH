/*
 * =============================================================================
 *  board_pins.h  -  "Which wire goes where" on the BEEWATCH MK-2 PCB
 * =============================================================================
 *
 *  Every number below is a GPIO (General Purpose Input/Output) pin number on
 *  the ESP32-S3. They were read from the KiCad schematic/PCB in this repo
 *  (Kicad/BEEWATCH MK2).
 *
 *  Why keep them in one file?
 *  If the next PCB revision moves a wire, you change ONE line here and every
 *  part of the firmware follows. No pin number should appear anywhere else.
 *
 *  This is a "header file" (.h). It contains no code that runs, only names
 *  for numbers. Other files use it with:   #include "board_pins.h"
 *
 *  In firmware_full every pin below is used.
 * =============================================================================
 */
#pragma once   /* "only read this file once", even if it is included twice */

/* ---------------------------------------------------------------------------
 *  Round display: GC9A01 controller, 240 x 240 pixels, 1.28 inch IPS
 *  It talks "SPI": a clock wire (SCK) ticks, and on every tick one bit of
 *  data is sent on MOSI. CS selects the display, DC tells it whether the
 *  bytes are a Command or Data, RST resets it.
 * ------------------------------------------------------------------------- */
#define BOARD_LCD_SCK        12   /* SPI clock                              */
#define BOARD_LCD_MOSI       11   /* SPI data, ESP32 -> display             */
#define BOARD_LCD_CS         10   /* chip select (low = "listen to me")     */
#define BOARD_LCD_DC          9   /* data/command select                    */
#define BOARD_LCD_RST         8   /* hardware reset                         */
#define BOARD_LCD_BACKLIGHT  21   /* backlight LED switch. HIGH = light on.
                                     (An old test sketch used GPIO7; the real
                                     PCB uses GPIO21.)                       */
#define BOARD_LCD_WIDTH     240   /* pixels                                 */
#define BOARD_LCD_HEIGHT    240

/* ---------------------------------------------------------------------------
 *  Push buttons SW1 and SW2
 *  Each has a 10 kOhm pull-up resistor to 3.3 V, and the button connects the
 *  pin to ground. So: NOT pressed = reads 1 (high), pressed = reads 0 (low).
 *  This is called "active low".
 *
 *  Careful: GPIO0 is also the chip's BOOT pin. If SW1 is held down while the
 *  watch powers up or resets, the chip starts in "download mode" (waiting for
 *  new firmware) instead of running our program. That is normal, not a bug.
 * ------------------------------------------------------------------------- */
#define BOARD_BTN1            0   /* SW1, "Mode"   button                   */
#define BOARD_BTN2            1   /* SW2, "Action" button                   */

/* ---------------------------------------------------------------------------
 *  Buzzer: a magnetic buzzer switched by MOSFET Q1. It is loudest near its
 *  resonant frequency (about 2.7 kHz), so our melodies stay in 1.5-3.2 kHz.
 * ------------------------------------------------------------------------- */
#define BOARD_BUZZER          2

/* ---------------------------------------------------------------------------
 *  MPU-6050 motion sensor (accelerometer + gyroscope) on I2C, address 0x68.
 *  INT goes to GPIO13, which is an "RTC" pin, so it can wake the chip from
 *  deep sleep (raise-to-wake).
 * ------------------------------------------------------------------------- */
#define BOARD_I2C_SDA         3
#define BOARD_I2C_SCL         4
#define BOARD_IMU_INT        13
#define BOARD_IMU_ADDR     0x68

/* ---------------------------------------------------------------------------
 *  RYS8830 GNSS (GPS + GLONASS + Galileo + QZSS + SBAS) module.
 *  The module runs at 1.8 V; BSS138 level shifters sit between it and us.
 *  UART at 115200 baud. See Arduino/LCD_GPS_time/GNSS_COMMANDS.md.
 * ------------------------------------------------------------------------- */
#define BOARD_GPS_EN          5   /* power switch Q8, HIGH = on (R50 pulls it off) */
#define BOARD_GPS_RST         6   /* reset through Q7, HIGH = run             */
#define BOARD_GPS_PPS         7   /* one pulse per second, rising edge = UTC second */
#define BOARD_GPS_TX         17   /* ESP32 -> GNSS RXD                        */
#define BOARD_GPS_RX         18   /* GNSS TXD -> ESP32 (R34 pulls it to 3.3 V)*/
#define BOARD_GPS_BAUD   115200

/* ---------------------------------------------------------------------------
 *  Battery and charger
 *  GPIO36 switches the 1:2 voltage divider on (HIGH), GPIO14 measures it
 *  (ADC2 channel 3). The MCP73832 charger pulls STAT LOW while charging.
 * ------------------------------------------------------------------------- */
#define BOARD_BAT_SENSE      14
#define BOARD_BAT_SENSE_EN   36
#define BOARD_CHG_STAT       34
#define BOARD_BAT_DIVIDER     2   /* battery voltage = ADC voltage x 2       */

/* ---------------------------------------------------------------------------
 *  Not populated on MK-2: WS2812 RGB LED footprint on GPIO33. Not used.
 * ------------------------------------------------------------------------- */
#define BOARD_WS2812         33
