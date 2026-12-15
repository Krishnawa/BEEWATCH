# "battery" component: voltage, percentage, charging state and a 24-hour
# history for the battery graph.
idf_component_register(
    SRCS          "battery.c" "usage.c"
    INCLUDE_DIRS  "include"
    PRIV_REQUIRES board storage esp_adc esp_driver_gpio esp_timer
)
