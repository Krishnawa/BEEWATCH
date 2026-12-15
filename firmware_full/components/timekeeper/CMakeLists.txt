# "timekeeper" component: the clock, time zones, where the time came from,
# and astronomy (sunrise, sunset, moon phase).
idf_component_register(
    SRCS          "timekeeper.c" "astro.c"
    INCLUDE_DIRS  "include"
    PRIV_REQUIRES esp_timer
)
