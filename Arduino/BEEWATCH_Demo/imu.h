// MPU-6050 driver (raw registers, no library), step counter, raise-to-wake and wrist flick.
#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "board.h"

// Which accelerometer axis points out of the display, and its sign when the
// screen faces the sky. Check on the SYSTEM page (lay the watch flat, screen up)
// and change these if your board is mounted differently.
#define IMU_FACE_AXIS   2      // 0 = X, 1 = Y, 2 = Z
#define IMU_FACE_SIGN   (+1)

// Wrist flick: a fast twist switches to the next page (set to 0 to disable)
#define IMU_FLICK_ENABLE  1
#define IMU_FLICK_DPS     320.0f

volatile bool imuMotionIrq = false;
void IRAM_ATTR onImuInt() { imuMotionIrq = true; }

class Imu {
public:
  bool ok = false;
  uint8_t whoAmI = 0;
  float ax = 0, ay = 0, az = 1, gx = 0, gy = 0, gz = 0, tempC = 0; // g, deg/s, C
  uint32_t steps = 0;
  float cadenceSpm = 0;          // steps per minute

  bool begin() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
    whoAmI = read8(0x75);
    // Genuine parts answer 0x68; some clones answer 0x70/0x72/0x98. Accept any non-zero.
    ok = (whoAmI != 0x00 && whoAmI != 0xFF);
    if (!ok) return false;
    write8(0x6B, 0x80); delay(100);          // PWR_MGMT_1: reset
    write8(0x6B, 0x01);                      // wake, clock = gyro X PLL
    write8(0x19, 19);                        // SMPLRT_DIV: 1 kHz / 20 = 50 Hz
    write8(0x1A, 0x03);                      // CONFIG: DLPF 44 Hz
    write8(0x1B, 0x08);                      // GYRO_CONFIG: +-500 deg/s (65.5 LSB/dps)
    write8(0x1C, 0x09);                      // ACCEL_CONFIG: +-4 g (8192 LSB/g), HPF 5 Hz for motion detect
    write8(0x1F, 20);                        // MOT_THR: motion threshold
    write8(0x20, 1);                         // MOT_DUR: 1 ms
    write8(0x37, 0x30);                      // INT_PIN_CFG: latch, clear on any read, active high
    write8(0x38, 0x40);                      // INT_ENABLE: motion interrupt -> GPIO13
    pinMode(PIN_IMU_INT, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_IMU_INT), onImuInt, RISING);
    return true;
  }

  // Call often. Samples at 50 Hz and runs the step detector.
  void update() {
    if (!ok || millis() - _lastSample < 20) return;
    _lastSample = millis();
    uint8_t b[14];
    if (!readN(0x3B, b, 14)) return;
    auto s16 = [&](int i) { return (int16_t)((b[i] << 8) | b[i + 1]); };
    ax = s16(0) / 8192.0f;  ay = s16(2) / 8192.0f;  az = s16(4) / 8192.0f;
    tempC = s16(6) / 340.0f + 36.53f;
    gx = s16(8) / 65.5f;    gy = s16(10) / 65.5f;   gz = s16(12) / 65.5f;
    stepDetector();
  }

  // Acceleration along the axis that points out of the screen (+1 g = facing up)
  float faceUpG() const {
    float v = IMU_FACE_AXIS == 0 ? ax : IMU_FACE_AXIS == 1 ? ay : az;
    return v * IMU_FACE_SIGN;
  }

  // Raise-to-wake: motion interrupt fired and the screen now faces up-ish
  bool raisedToLook() {
    if (!imuMotionIrq) return false;
    imuMotionIrq = false;
    read8(0x3A);                              // INT_STATUS: clears the latched interrupt
    return faceUpG() > 0.6f;
  }

  bool flicked() {
    if (!IMU_FLICK_ENABLE || millis() - _lastFlick < 1200) return false;
    float g = max(fabsf(gx), fabsf(gy));
    if (g > IMU_FLICK_DPS) { _lastFlick = millis(); return true; }
    return false;
  }

  // Tilt angles for the spirit level, in degrees
  float pitchDeg() const { return atan2f(ax, sqrtf(ay * ay + az * az)) * 57.2958f; }
  float rollDeg()  const { return atan2f(ay, sqrtf(ax * ax + az * az)) * 57.2958f; }

private:
  uint32_t _lastSample = 0, _lastFlick = 0;
  // step detector state
  float _lp = 1.0f, _base = 1.0f;
  bool _above = false;
  uint32_t _lastStepAt = 0;
  uint8_t _pending = 0;

  // Peak detection on the low-passed acceleration magnitude.
  // Steps are only counted after 4 in a row with a walking rhythm (0.28 to 2 s apart),
  // which rejects single arm movements.
  void stepDetector() {
    float mag = sqrtf(ax * ax + ay * ay + az * az);
    _lp += 0.25f * (mag - _lp);
    _base += 0.02f * (_lp - _base);
    float d = _lp - _base;
    uint32_t now = millis();
    if (!_above && d > 0.12f) {
      _above = true;
      uint32_t dt = now - _lastStepAt;
      if (dt > 280) {
        if (dt < 2000) {
          if (_pending < 4) { if (++_pending == 4) steps += 4; }
          else steps++;
          cadenceSpm = cadenceSpm * 0.7f + (60000.0f / dt) * 0.3f;
        } else {
          _pending = 1;                       // rhythm broken: start again
        }
        _lastStepAt = now;
      }
    } else if (_above && d < 0.04f) {
      _above = false;
    }
    if (now - _lastStepAt > 3000) cadenceSpm = 0;
  }

  void write8(uint8_t reg, uint8_t v) {
    Wire.beginTransmission(IMU_ADDR); Wire.write(reg); Wire.write(v); Wire.endTransmission();
  }
  uint8_t read8(uint8_t reg) {
    uint8_t v = 0; readN(reg, &v, 1); return v;
  }
  bool readN(uint8_t reg, uint8_t *buf, uint8_t n) {
    Wire.beginTransmission(IMU_ADDR); Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)IMU_ADDR, n) != n) return false;
    for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
    return true;
  }
};
