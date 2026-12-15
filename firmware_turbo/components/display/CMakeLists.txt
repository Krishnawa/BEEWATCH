# "display" component: GC9A01 screen + backlight + LVGL start-up.
#
#   SRCS          - the C files to compile
#   INCLUDE_DIRS  - folder with display.h, so other components can use it
#   REQUIRES      - other components whose headers appear in OUR header
#                   (display.h includes lvgl.h, so users of display need LVGL too)
#   PRIV_REQUIRES - components only display.c itself uses
#
# lvgl, esp_lvgl_port and esp_lcd_gc9a01 are downloaded automatically by the
# IDF Component Manager; they are listed in idf_component.yml next to this file.
idf_component_register(
    SRCS          "display.c"
    INCLUDE_DIRS  "include"
    REQUIRES      lvgl__lvgl
    PRIV_REQUIRES board esp_pm esp_lcd esp_driver_spi esp_driver_ledc esp_driver_gpio
                  espressif__esp_lvgl_port espressif__esp_lcd_gc9a01
)
