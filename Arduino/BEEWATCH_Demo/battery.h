// Battery voltage (switched divider on GPIO36 -> ADC GPIO14) and charger status.
#pragma once
#include <Arduino.h>
#include "board.h"

class Battery {
public:
  float volts = 0;
  int percent = -1;
  bool charging = false;

  void begin() {
    pinMode(PIN_BAT_EN, OUTPUT); digitalWrite(PIN_BAT_EN, LOW);
    pinMode(PIN_CHG_STAT, INPUT_PULLUP);
    analogSetPinAttenuation(PIN_BAT_SENSE, ADC_11db);
    measure();
  }

  // Call often; measures every 10 s. GPIO14 is on ADC2, which is fine without Wi-Fi.
  void update() {
    charging = digitalRead(PIN_CHG_STAT) == LOW;
    if (millis() - _last >= 10000) measure();
  }

  void measure() {
    _last = millis();
    digitalWrite(PIN_BAT_EN, HIGH);          // connect the divider
    delay(2);
    uint32_t mv = 0;
    for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_BAT_SENSE);
    digitalWrite(PIN_BAT_EN, LOW);           // disconnect to save power
    float v = (mv / 16.0f) * 2.0f / 1000.0f; // divider is 1/2
    volts = (volts == 0) ? v : volts * 0.7f + v * 0.3f;
    percent = toPercent(volts);
  }

private:
  uint32_t _last = 0;

  // Typical Li-ion resting voltage curve
  static int toPercent(float v) {
    static const float V[] = {3.30, 3.50, 3.60, 3.70, 3.75, 3.80, 3.85, 3.92, 4.00, 4.08, 4.20};
    static const int   P[] = {0,    5,    10,   20,   30,   40,   50,   60,   70,   85,   100};
    if (v <= V[0]) return 0;
    for (int i = 1; i < 11; i++)
      if (v <= V[i]) return P[i-1] + (int)((v - V[i-1]) / (V[i] - V[i-1]) * (P[i] - P[i-1]));
    return 100;
  }
};
