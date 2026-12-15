# "gnss" component: the Sony RYS8830 satellite receiver.
#   gnss.c  - power, command queue, PPS, clock sync, state
#   nmea.c  - parsing the NMEA sentences ($GNRMC, $GPGSV ...)
idf_component_register(
    SRCS          "gnss.c" "nmea.c"
    INCLUDE_DIRS  "include"
    PRIV_REQUIRES board timekeeper esp_driver_uart esp_driver_gpio esp_timer esp_pm
)
