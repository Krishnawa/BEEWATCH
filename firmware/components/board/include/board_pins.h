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
 *  Note: only the parts used by milestone 1 (display, backlight, buttons)
 *  are used by the code today. The rest are listed so the map is complete.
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
 *  Not used yet (later milestones). Listed for completeness.
 * ------------------------------------------------------------------------- */
#define BOARD_BUZZER          2   /* magnetic buzzer via MOSFET Q1          */
#define BOARD_I2C_SDA         3   /* MPU-6050 motion sensor, I2C data       */
#define BOARD_I2C_SCL         4   /* MPU-6050 I2C clock                     */
#define BOARD_IMU_INT        13   /* MPU-6050 interrupt (motion detected)   */
#define BOARD_GPS_EN          5   /* RYS8830 GNSS power, HIGH = on          */
#define BOARD_GPS_RST         6   /* RYS8830 reset, HIGH = run              */
#define BOARD_GPS_PPS         7   /* one pulse per second from the GNSS     */
#define BOARD_GPS_TX         17   /* ESP32 -> GNSS                          */
#define BOARD_GPS_RX         18   /* GNSS  -> ESP32 (enable internal pull-up)*/
#define BOARD_BAT_SENSE      14   /* battery voltage / 2, analog input      */
#define BOARD_BAT_SENSE_EN   36   /* switches the battery divider on        */
#define BOARD_CHG_STAT       34   /* charger status, LOW while charging     */
