// Debounced button with short-press and long-press events.
#pragma once
#include <Arduino.h>

enum BtnEvent { BTN_NONE, BTN_SHORT, BTN_LONG };

class Button {
public:
  explicit Button(uint8_t pin) : _pin(pin) {}
  void begin() { pinMode(_pin, INPUT_PULLUP); }   // board also has 10k pull-ups

  bool isDown() const { return _stable; }

  // Call every loop. Returns BTN_SHORT on release (< longMs),
  // BTN_LONG once when held for longMs.
  BtnEvent update(uint32_t longMs = 700) {
    bool raw = digitalRead(_pin) == LOW;
    uint32_t now = millis();
    if (raw != _raw) { _raw = raw; _changed = now; }
    if (now - _changed < 25 || raw == _stable) {   // 25 ms debounce
      if (_stable && !_longSent && now - _downAt >= longMs) { _longSent = true; return BTN_LONG; }
      return BTN_NONE;
    }
    _stable = raw;
    if (_stable) { _downAt = now; _longSent = false; return BTN_NONE; }
    return _longSent ? BTN_NONE : BTN_SHORT;          // released
  }

private:
  uint8_t _pin;
  bool _raw = false, _stable = false, _longSent = false;
  uint32_t _changed = 0, _downAt = 0;
};
