/*  mpu6050.h - private: low-level register access to the MPU-6050. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#define MPU_SMPLRT_DIV   0x19
#define MPU_CONFIG       0x1A
#define MPU_GYRO_CONFIG  0x1B
#define MPU_ACCEL_CONFIG 0x1C
#define MPU_MOT_THR      0x1F
#define MPU_MOT_DUR      0x20
#define MPU_INT_PIN_CFG  0x37
#define MPU_INT_ENABLE   0x38
#define MPU_INT_STATUS   0x3A
#define MPU_ACCEL_XOUT_H 0x3B
#define MPU_PWR_MGMT_1   0x6B
#define MPU_PWR_MGMT_2   0x6C
#define MPU_WHO_AM_I     0x75

esp_err_t mpu_open(void);                       /* I2C bus + device */
esp_err_t mpu_write(uint8_t reg, uint8_t val);
esp_err_t mpu_read(uint8_t reg, uint8_t *buf, size_t n);
esp_err_t mpu_configure_active(void);           /* 50 Hz, +-4 g, +-500 dps */
esp_err_t mpu_configure_sleep(bool wake_on_motion, uint8_t threshold);
