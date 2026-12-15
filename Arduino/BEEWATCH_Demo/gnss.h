// RYS8830 GNSS: non-blocking command queue, NMEA parser, PPS counter, clock sync.
// Command and term reference: ../LCD_GPS_time/GNSS_COMMANDS.md
#pragma once
#include <Arduino.h>
#include <sys/time.h>
#include "board.h"

volatile uint32_t ppsCount = 0;
void IRAM_ATTR onPps() { ppsCount++; }

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm)
long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long)doe - 719468;
}

class Gnss {
public:
  HardwareSerial &ser;
  explicit Gnss(HardwareSerial &s) : ser(s) {}

  bool powered = false;
  bool fixValid = false;          // RMC status A
  int  fixMode = 1;               // 1 none, 2 = 2D, 3 = 3D (GSA)
  int  satsUsed = 0;
  float hdop = 0, altM = 0, speedKmh = 0, courseDeg = 0;
  double lat = 0, lon = 0;
  bool clockSynced = false;       // system clock set from GNSS at least once
  uint32_t nmeaOk = 0, nmeaBad = 0;
  char lastReply[40] = "";

  void begin() {
    ser.begin(GPS_BAUD, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    pinMode(PIN_GPS_RST, OUTPUT); digitalWrite(PIN_GPS_RST, HIGH);
    pinMode(PIN_GPS_EN, OUTPUT);  digitalWrite(PIN_GPS_EN, LOW);
    pinMode(PIN_GPS_PPS, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_GPS_PPS), onPps, RISING);
  }

  // Power on and queue the start-up commands
  void powerOn() {
    digitalWrite(PIN_GPS_EN, HIGH);
    powered = true;
    _qLen = _qPos = 0;
    queue("@GSTP");             // Idle: needed before @GNS / @BSSL
    queue("@GNS 0x8F");         // GPS + GLONASS + SBAS + QZSS + Galileo
    queue("@BSSL 0x25");        // GGA + GSA + RMC
    queue("@GPPS 1");           // 1PPS on GPIO7
    queue("@GSR");              // hot start (falls back to warm/cold)
    _sendAt = millis() + 1000;  // give the module time to boot
  }

  // Stop, save backup data for a fast next start, then cut power
  void powerOff() {
    if (!powered) return;
    _qLen = _qPos = 0;
    queue("@GSTP");
    queue("@BUP");              // save position/ephemeris to module flash
    _offWhenDone = true;
    _sendAt = millis();
  }

  void update() {
    // receive
    while (ser.available()) {
      char c = (char)ser.read();
      if (c == '\r') continue;
      if (c == '\n') { _line[_len] = 0; if (_len) handleLine(_line); _len = 0; }
      else if (_len < sizeof(_line) - 1) _line[_len++] = c;
      else _len = 0;
    }
    // send the next queued command once the previous one answered (or timed out)
    if (_qPos < _qLen && !_waiting && millis() >= _sendAt) {
      ser.print(_q[_qPos]); ser.print("\r\n");
      Serial.printf("GNSS >> %s\n", _q[_qPos]);
      _waiting = true; _sentAt = millis();
    }
    if (_waiting && millis() - _sentAt > 1500) {
      Serial.printf("GNSS !! no reply to %s\n", _q[_qPos]);
      _waiting = false; _qPos++;
    }
    if (_offWhenDone && _qPos >= _qLen && !_waiting) {
      digitalWrite(PIN_GPS_EN, LOW);
      powered = false; _offWhenDone = false;
      fixValid = false; fixMode = 1; satsUsed = 0;
    }
  }

private:
  char _line[128]; size_t _len = 0;
  char _q[8][24]; uint8_t _qLen = 0, _qPos = 0;
  bool _waiting = false, _offWhenDone = false;
  uint32_t _sentAt = 0, _sendAt = 0, _lastSync = 0;

  void queue(const char *c) {
    if (_qLen < 8) { strncpy(_q[_qLen], c, 23); _q[_qLen][23] = 0; _qLen++; }
  }

  bool checksumOk(const char *s) {
    const char *star = strchr(s, '*');
    if (!star || strlen(star) < 3) return false;
    uint8_t sum = 0;
    for (const char *q = s + 1; q < star; q++) sum ^= (uint8_t)*q;
    return sum == (uint8_t)strtol(star + 1, nullptr, 16);
  }

  double toDeg(const char *v, const char *h) {
    if (!*v) return 0;
    double raw = atof(v); int d = (int)(raw / 100);
    double r = d + (raw - d * 100) / 60.0;
    return (*h == 'S' || *h == 'W') ? -r : r;
  }

  void handleLine(char *line) {
    if (line[0] == '[') {                                // "[GNS] Done" etc.
      strncpy(lastReply, line, sizeof(lastReply) - 1);
      Serial.printf("GNSS << %s\n", line);
      if (_waiting && strncmp(line + 1, _q[_qPos] + 1, 3) == 0) { _waiting = false; _qPos++; _sendAt = millis() + 50; }
      return;
    }
    if (line[0] != '$') return;
    if (!checksumOk(line)) { nmeaBad++; return; }
    nmeaOk++;
    *strchr(line, '*') = 0;
    char *f[24]; int n = 0; f[n++] = line;
    for (char *p = line; *p && n < 24; p++) if (*p == ',') { *p = 0; f[n++] = p + 1; }
    const char *type = f[0] + 3;                          // skip "$" + talker (GP, GN, ...)

    if (!strcmp(type, "GGA") && n >= 10) {
      satsUsed = atoi(f[7]);
      hdop = *f[8] ? atof(f[8]) : 0;
      if (*f[9]) altM = atof(f[9]);
    } else if (!strcmp(type, "GSA") && n >= 3) {
      if (*f[2]) fixMode = atoi(f[2]);
    } else if (!strcmp(type, "RMC") && n >= 10) {
      bool wasValid = fixValid;
      fixValid = f[2][0] == 'A';
      if (fixValid) { lat = toDeg(f[3], f[4]); lon = toDeg(f[5], f[6]); }
      speedKmh  = *f[7] ? atof(f[7]) * 1.852f : 0;
      courseDeg = *f[8] ? atof(f[8]) : 0;
      if (fixValid && !wasValid) gotFirstFix = true;
      // Set the ESP32 clock from GNSS UTC (first time, then every 10 minutes)
      if (fixValid && strlen(f[1]) >= 6 && strlen(f[9]) == 6 &&
          (!clockSynced || millis() - _lastSync > 600000)) {
        int hh = (f[1][0]-'0')*10 + (f[1][1]-'0'), mm = (f[1][2]-'0')*10 + (f[1][3]-'0');
        int ss = (f[1][4]-'0')*10 + (f[1][5]-'0');
        int d  = (f[9][0]-'0')*10 + (f[9][1]-'0'), mo = (f[9][2]-'0')*10 + (f[9][3]-'0');
        int y  = 2000 + (f[9][4]-'0')*10 + (f[9][5]-'0');
        struct timeval tv = { (time_t)daysFromCivil(y, mo, d) * 86400 + hh * 3600 + mm * 60 + ss, 0 };
        settimeofday(&tv, nullptr);
        clockSynced = true; _lastSync = millis();
      }
    }
  }
public:
  bool gotFirstFix = false;     // set once per fix acquisition; the app clears it
};
