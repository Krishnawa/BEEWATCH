# "storage" component: everything that must survive a power cut.
#   settings.c  - user settings + alarms in NVS (key/value flash store)
#   tracklog.c  - the location log, a file on the FAT partition "storage"
idf_component_register(
    SRCS          "settings.c" "tracklog.c"
    INCLUDE_DIRS  "include"
    REQUIRES      esp_common
    PRIV_REQUIRES nvs_flash fatfs vfs wear_levelling
)
