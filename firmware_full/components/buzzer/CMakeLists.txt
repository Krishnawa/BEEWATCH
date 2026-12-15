# "buzzer" component: melodies on the magnetic buzzer (GPIO2), played by a
# small background task so the rest of the firmware never waits for a tune.
idf_component_register(
    SRCS          "buzzer.c"
    INCLUDE_DIRS  "include"
    PRIV_REQUIRES board esp_driver_ledc esp_pm
)
