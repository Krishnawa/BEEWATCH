# "ble" component: Bluetooth Low Energy link to the BEEWATCH Android app.
#   ble.c      - NimBLE start-up, advertising, the GATT service, commands
#   ble_ota.c  - firmware update over Bluetooth (writes the other OTA slot)
idf_component_register(
    SRCS          "ble.c" "ble_ota.c"
    INCLUDE_DIRS  "include"
    PRIV_REQUIRES bt storage gnss timekeeper battery motion app_update esp_timer esp_app_format
)
