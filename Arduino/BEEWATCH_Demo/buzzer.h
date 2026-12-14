// Non-blocking melody player for the buzzer on GPIO2.
// Uses Arduino tone()/noTone(), which work on arduino-esp32 2.x and 3.x.
#pragma once
#include <Arduino.h>
#include "board.h"

struct Note { uint16_t freq; uint16_t ms; };   // freq 0 = rest

// Notes chosen in the 1.5 to 3.2 kHz range, where this buzzer is loudest.
#define N_C6 1047
#define N_D6 1175
#define N_E6 1319
#define N_G6 1568
#define N_A6 1760
#define N_C7 2093
#define N_D7 2349
#define N_E7 2637
#define N_G7 3136

// Power-on melody: a rising "bee" arpeggio, a little buzz, and a final chord tone
const Note MELODY_POWER_ON[] = {
  {N_C6, 110}, {N_E6, 110}, {N_G6, 110}, {N_C7, 180}, {0, 60},
  {N_G6, 90},  {N_C7, 90},  {N_E7, 260}, {0, 80},
  {N_D7, 40}, {N_E7, 40}, {N_D7, 40}, {N_E7, 40}, {N_D7, 40}, {N_E7, 40}, // buzz
  {0, 60}, {N_G7, 350}, {0, 0}
};
const Note MELODY_GOAL[]   = { {N_E7, 120}, {N_G7, 120}, {N_E7, 120}, {N_G7, 300}, {0, 0} };
const Note MELODY_CLICK[]  = { {N_E7, 25}, {0, 0} };
const Note MELODY_OK[]     = { {N_C7, 70}, {N_G7, 110}, {0, 0} };
const Note MELODY_LEVEL[]  = { {N_G7, 40}, {0, 0} };
const Note MELODY_FIX[]    = { {N_C7, 90}, {N_E7, 90}, {N_G7, 160}, {0, 0} };

class Buzzer {
public:
  bool muted = false;

  void begin() { pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, LOW); }

  // Start a melody (ends at the entry with ms == 0). Replaces any melody playing.
  void play(const Note *m) {
    if (muted && m != MELODY_POWER_ON) return;
    _m = m; _i = 0; _next = 0; _playing = true;
  }
  bool playing() const { return _playing; }

  // Call often from loop()
  void update() {
    if (!_playing || millis() < _next) return;
    const Note &n = _m[_i];
    if (n.ms == 0) { noTone(PIN_BUZZER); _playing = false; return; }
    if (n.freq) tone(PIN_BUZZER, n.freq); else noTone(PIN_BUZZER);
    _next = millis() + n.ms;
    _i++;
  }

private:
  const Note *_m = nullptr;
  uint16_t _i = 0;
  uint32_t _next = 0;
  bool _playing = false;
};
