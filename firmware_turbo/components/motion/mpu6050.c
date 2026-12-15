/*
 * =============================================================================
 *  mpu6050.c  -  registers of the MPU-6050 (datasheet "Register Map" rev 4.2)
 * =============================================================================
 *  I2C in one paragraph: two wires, SDA (data) and SCL (clock). We are the
 *  "master", the sensor is a "device" at address 0x68. To read a register we
 *  send its number, then read bytes back; to write we send number + value.
 *  ESP-IDF's i2c_master driver does the bit-wiggling.
 * =============================================================================
 */
#include <stddef.h>
#include "mpu6050.h"
#include "board_pins.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define I2C_TIMEOUT_MS 50

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;

esp_err_t mpu_open(void)
{
    const i2c_master_bus_config_t bus = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BOARD_I2C_SDA,
        .scl_io_num = BOARD_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&bus, &s_bus);
    if (err != ESP_OK) {
        return err;
    }
    const i2c_device_config_t dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BOARD_IMU_ADDR,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(s_bus, &dev, &s_dev);
}

esp_err_t mpu_write(uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    return i2c_master_transmit(s_dev, b, 2, I2C_TIMEOUT_MS);
}

esp_err_t mpu_read(uint8_t reg, uint8_t *buf, size_t n)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, n, I2C_TIMEOUT_MS);
}

/* INT pin: active LOW, push-pull, latched until any register read.
 * Active-low because deep-sleep wake-up ("ext1") on the ESP32-S3 is set to
 * "wake when ANY of these pins is low", shared with the two buttons. */
#define INT_PIN_CFG_VALUE 0xB0

esp_err_t mpu_configure_active(void)
{
    esp_err_t err = mpu_write(MPU_PWR_MGMT_1, 0x01);   /* awake, gyro PLL clock   */
    if (err != ESP_OK) {
        return err;
    }
    mpu_write(MPU_PWR_MGMT_2, 0x00);                   /* all axes on             */
    mpu_write(MPU_SMPLRT_DIV, 19);                     /* 1 kHz / 20 = 50 Hz      */
    mpu_write(MPU_CONFIG, 0x03);                       /* low-pass filter 44 Hz   */
    mpu_write(MPU_GYRO_CONFIG, 0x08);                  /* +-500 dps, 65.5 LSB/dps */
    mpu_write(MPU_ACCEL_CONFIG, 0x08);                 /* +-4 g, 8192 LSB/g       */
    mpu_write(MPU_INT_PIN_CFG, INT_PIN_CFG_VALUE);
    mpu_write(MPU_INT_ENABLE, 0x00);                   /* no interrupt while awake */
    uint8_t junk;
    return mpu_read(MPU_INT_STATUS, &junk, 1);         /* release the INT pin     */
}

esp_err_t mpu_configure_sleep(bool wake_on_motion, uint8_t threshold)
{
    if (!wake_on_motion) {
        mpu_write(MPU_INT_ENABLE, 0x00);
        return mpu_write(MPU_PWR_MGMT_1, 0x40);        /* SLEEP bit: ~5 uA        */
    }
    /* Low-power "cycle" mode: the chip wakes 5 times a second, measures
     * acceleration only, and raises INT if it changed by more than the
     * threshold. About 10 uA. */
    mpu_write(MPU_ACCEL_CONFIG, 0x09);                 /* +-4 g, high-pass 5 Hz   */
    mpu_write(MPU_MOT_THR, threshold);                 /* x 2 mg (12 = 24 mg)     */
    mpu_write(MPU_MOT_DUR, 1);
    mpu_write(MPU_INT_PIN_CFG, INT_PIN_CFG_VALUE);
    mpu_write(MPU_INT_ENABLE, 0x40);                   /* motion interrupt        */
    vTaskDelay(pdMS_TO_TICKS(5));
    mpu_write(MPU_PWR_MGMT_2, 0x47);                   /* 5 Hz wake, gyros off    */
    mpu_write(MPU_PWR_MGMT_1, 0x28);                   /* CYCLE, temperature off  */
    vTaskDelay(pdMS_TO_TICKS(30));
    uint8_t junk;
    return mpu_read(MPU_INT_STATUS, &junk, 1);         /* INT back to high        */
}
