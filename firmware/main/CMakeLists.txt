# "main" component: the application itself.
#   main.c - app_main(), the start of our program, and the button handling
#   ui.c   - the LVGL screens
#
# PRIV_REQUIRES lists the components main uses. "display" brings LVGL with it.
idf_component_register(
    SRCS          "main.c" "ui.c"
    INCLUDE_DIRS  "."
    PRIV_REQUIRES display buttons board esp_timer espressif__esp_lvgl_port
)
