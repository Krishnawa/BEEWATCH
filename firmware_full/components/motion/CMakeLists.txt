# "motion" component: the MPU-6050 sensor and what we compute from it.
#   mpu6050.c  - talking to the chip over I2C (registers, sleep modes)
#   motion.c   - 50 Hz sampling task, gestures, step counter, daily history
idf_component_register(
    SRCS          "mpu6050.c" "motion.c"
    INCLUDE_DIRS  "include"
    PRIV_REQUIRES board storage esp_driver_i2c esp_driver_gpio esp_timer
)
