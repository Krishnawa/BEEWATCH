# "buttons" component: debounced SW1/SW2 with short/long/hold events.
# esp_timer gives us the 10 ms "tick"; esp_driver_gpio reads the pins.
idf_component_register(
    SRCS          "buttons.c"
    INCLUDE_DIRS  "include"
    PRIV_REQUIRES board esp_driver_gpio esp_timer
)
