// TFT_eSPI setup for the BEEWATCH MK2 round display (GC9A01, 240x240).
// Copy this file to <Arduino libraries>/TFT_eSPI/User_Setups/ and select it in
// TFT_eSPI/User_Setup_Select.h (see README.md in this folder).

#define USER_SETUP_ID 254

#define GC9A01_DRIVER
#define TFT_WIDTH  240
#define TFT_HEIGHT 240

// Pins from the BEEWATCH MK2 PCB
#define TFT_MOSI 11
#define TFT_SCLK 12
#define TFT_CS   10
#define TFT_DC    9
#define TFT_RST   8
// Backlight (GPIO21) is switched by the sketch, not by TFT_eSPI.

#define LOAD_GLCD    // Font 1, the built-in 6x8 font used by the demo
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT6   // large digits (BEEWATCH_Demo)
#define LOAD_FONT7   // 7-segment digits (BEEWATCH_Demo)
#define SMOOTH_FONT

#define SPI_FREQUENCY  40000000   // try 80000000 once the display works
