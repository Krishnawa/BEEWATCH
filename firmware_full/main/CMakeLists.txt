# "main" component: the watch application.
#   main.c       - start-up, wake-up reasons, the central event loop
#   power.c      - screen timeout, deep sleep entry and wake-up sources
#   clockapps.c  - alarms, countdown timer, stopwatch, hourly chime
#   logger.c     - location logging every N minutes, daily GPS clock sync
#   ui/          - every screen (LVGL)
file(GLOB UI_SRCS "ui/*.c")
idf_component_register(
    SRCS          "main.c" "power.c" "clockapps.c" "logger.c" ${UI_SRCS}
    INCLUDE_DIRS  "." "ui"
    PRIV_REQUIRES board display buttons buzzer storage timekeeper gnss motion
                  battery ble app_update esp_timer esp_pm esp_driver_gpio
                  espressif__esp_lvgl_port
)
