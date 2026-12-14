/*
 * BEEWATCH MK2 - all-peripherals demo watch
 *
 * Uses every part on the board:
 *   Display (GC9A01) + backlight PWM, both buttons, MPU-6050 (steps, raise-to-wake,
 *   wrist flick, spirit level, temperature), RYS8830 GNSS (position, speed, clock sync,
 *   1PPS), battery voltage + charger status, and the buzzer (power-on melody, clicks,
 *   hourly chime, goal and fix tunes).
 *
 * Pages (BTN1 short press = next page, or flick your wrist):
 *   WATCH     - analog or digital time, date, battery, steps     BTN2: analog/digital, hold: mute
 *   ACTIVITY  - steps, goal ring, distance, cadence              hold BTN2: reset steps
 *   GPS       - fix, satellites, position, speed, altitude       BTN2: GPS on/off
 *   LEVEL     - bubble spirit level from the accelerometer       BTN2: set zero
 *   STOPWATCH - start/stop and reset                             BTN2: start/stop, hold: reset
 *   SYSTEM    - battery volts, charging, IMU raw, temp, GNSS stats  BTN2: brightness
 *   Hold BTN1: screen off/on. Screen also turns off after 15 s and wakes on a
 *   button or when you raise your wrist.
 *
 * Needs TFT_eSPI set up for the BEEWATCH pins (see README.md). No other libraries.
 */

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <sys/time.h>
#include <esp_system.h>
#include "board.h"
#include "buzzer.h"
#include "buttons.h"
#include "imu.h"
#include "gnss.h"
#include "battery.h"

// ---------------- Objects ----------------
TFT_eSPI     tft;
TFT_eSprite  spr(&tft);       // full-screen frame buffer: flicker-free drawing
TFT_eSPI    *g = &tft;        // where we draw (sprite if it fits in RAM)
bool         useSprite = false;

Buzzer   buzzer;
Button   btn1(PIN_BTN1), btn2(PIN_BTN2);
Imu      imu;
HardwareSerial gnssSerial(1);
Gnss     gnss(gnssSerial);
Battery  battery;

// ---------------- App state ----------------
enum Page { P_WATCH, P_ACTIVITY, P_GPS, P_LEVEL, P_STOPWATCH, P_SYSTEM, P_COUNT };
const char *PAGE_NAMES[P_COUNT] = {"WATCH", "ACTIVITY", "GPS", "LEVEL", "STOPWATCH", "SYSTEM"};
int  page = P_WATCH;
bool screenOn = true;
uint32_t lastActivity = 0;
bool analogFace = true;
const uint8_t BRIGHT[] = {40, 120, 255};
uint8_t brightIdx = 2;
const uint32_t STEP_GOAL = 6000;
bool goalCelebrated = false;
float levelZeroP = 0, levelZeroR = 0;
bool  wasLevel = false;
bool  swRunning = false;
uint32_t swStart = 0, swAccum = 0;
int   lastChimeHour = -1;

// Colours
#define C_BG      TFT_BLACK
#define C_HONEY   0xFD20     // orange/amber
#define C_DIM     0x52AA
#define C_TEXT    TFT_WHITE

// ---------------- Forward declarations ----------------
void drawFrame();
void handleButtons();
void wakeScreen();
void sleepScreen();
struct tm localNow();
void dotRing(int filled, uint16_t on, uint16_t off, int radius = 112);

// ---------------- Helpers ----------------
void setBacklight(uint8_t v) { analogWrite(PIN_BACKLIGHT, v); }

struct tm localNow() {
  time_t now = time(nullptr) + UTC_OFFSET_MIN * 60;
  struct tm t; gmtime_r(&now, &t);
  return t;
}

// Until GNSS gives the real time, start the clock from the build time (local time)
void setClockFromBuildTime() {
  const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = {0}; int d, y, hh, mm, ss;
  sscanf(__DATE__, "%3s %d %d", mon, &d, &y);
  sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
  int m = (strstr(months, mon) - months) / 3 + 1;
  time_t utc = (time_t)daysFromCivil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss - UTC_OFFSET_MIN * 60;
  struct timeval tv = { utc, 0 };
  settimeofday(&tv, nullptr);
}

void centerText(const char *s, int y, uint8_t font, uint16_t col) {
  g->setTextDatum(MC_DATUM);
  g->setTextColor(col, C_BG);
  g->drawString(s, 120, y, font);
}

// Ring of 60 dots around the edge; the first `filled` are lit
void dotRing(int filled, uint16_t on, uint16_t off, int radius) {
  for (int i = 0; i < 60; i++) {
    float a = (i * 6 - 90) * DEG_TO_RAD;
    int x = 120 + cosf(a) * radius, y = 120 + sinf(a) * radius;
    g->fillCircle(x, y, (i % 5 == 0) ? 3 : 2, i < filled ? on : off);
  }
}

void batteryIcon(int x, int y) {
  uint16_t c = battery.charging ? TFT_CYAN : battery.percent < 15 ? TFT_RED : TFT_GREEN;
  g->drawRect(x, y, 22, 11, C_TEXT);
  g->fillRect(x + 22, y + 3, 2, 5, C_TEXT);
  int w = constrain(battery.percent, 0, 100) * 18 / 100;
  g->fillRect(x + 2, y + 2, w, 7, c);
  char b[8]; snprintf(b, sizeof(b), "%d%%", battery.percent);
  g->setTextDatum(ML_DATUM); g->setTextColor(C_TEXT, C_BG);
  g->drawString(b, x + 28, y + 6, 1);
}

// ---------------- Pages ----------------
void pageWatch() {
  struct tm t = localNow();
  char b[24];
  if (analogFace) {
    dotRing(60, C_DIM, C_DIM);
    for (int h = 0; h < 12; h++) {                     // hour marks
      float a = (h * 30 - 90) * DEG_TO_RAD;
      g->drawWideLine(120 + cosf(a) * 92, 120 + sinf(a) * 92, 120 + cosf(a) * 104, 120 + sinf(a) * 104,
                      h % 3 ? 2 : 4, C_HONEY, C_BG);
    }
    strftime(b, sizeof(b), "%a %d", &t);
    centerText(b, 160, 2, C_TEXT);
    batteryIcon(92, 62);
    float ha = ((t.tm_hour % 12) * 30 + t.tm_min * 0.5f - 90) * DEG_TO_RAD;
    float ma = (t.tm_min * 6 + t.tm_sec * 0.1f - 90) * DEG_TO_RAD;
    float sa = (t.tm_sec * 6 - 90) * DEG_TO_RAD;
    g->drawWideLine(120, 120, 120 + cosf(ha) * 55, 120 + sinf(ha) * 55, 7, C_TEXT, C_BG);
    g->drawWideLine(120, 120, 120 + cosf(ma) * 82, 120 + sinf(ma) * 82, 5, C_TEXT, C_BG);
    g->drawWideLine(120, 120, 120 + cosf(sa) * 92, 120 + sinf(sa) * 92, 2, C_HONEY, C_BG);
    g->fillCircle(120, 120, 6, C_HONEY);
  } else {
    dotRing(t.tm_sec, C_HONEY, C_DIM);                 // seconds ring
    strftime(b, sizeof(b), "%H:%M", &t);
    centerText(b, 105, 7, C_TEXT);                     // 7-segment font
    strftime(b, sizeof(b), "%a %d %b", &t);
    centerText(b, 150, 2, C_TEXT);
    batteryIcon(92, 50);
  }
  snprintf(b, sizeof(b), "%lu steps", (unsigned long)imu.steps);
  centerText(b, 185, 2, TFT_GREEN);
  centerText(gnss.clockSynced ? "GNSS time" : "build time", 205, 1, gnss.clockSynced ? TFT_CYAN : C_DIM);
  if (buzzer.muted) centerText("muted", 35, 1, TFT_RED);
}

void pageActivity() {
  int filled = min<uint32_t>(60, imu.steps * 60 / STEP_GOAL);
  dotRing(filled, TFT_GREEN, C_DIM);
  char b[32];
  centerText("STEPS", 55, 2, C_DIM);
  snprintf(b, sizeof(b), "%lu", (unsigned long)imu.steps);
  centerText(b, 100, 6, C_TEXT);
  snprintf(b, sizeof(b), "goal %lu  (%lu%%)", (unsigned long)STEP_GOAL, (unsigned long)(imu.steps * 100 / STEP_GOAL));
  centerText(b, 140, 2, TFT_GREEN);
  snprintf(b, sizeof(b), "%.2f km", imu.steps * 0.75f / 1000.0f);   // ~0.75 m per step
  centerText(b, 165, 2, C_TEXT);
  snprintf(b, sizeof(b), "%.0f steps/min", imu.cadenceSpm);
  centerText(b, 188, 2, C_DIM);
}

void pageGps() {
  char b[40];
  if (!gnss.powered) {
    centerText("GPS OFF", 100, 4, C_DIM);
    centerText("press BTN2 to start", 140, 2, C_TEXT);
    return;
  }
  const char *fx = gnss.fixMode == 3 ? "3D FIX" : gnss.fixMode == 2 ? "2D FIX" : "SEARCHING";
  uint16_t fc = gnss.fixMode == 3 ? TFT_GREEN : gnss.fixMode == 2 ? TFT_YELLOW : TFT_RED;
  dotRing(min(60, gnss.satsUsed * 5), fc, C_DIM);       // 5 dots per satellite
  centerText(fx, 50, 4, fc);
  snprintf(b, sizeof(b), "%d sats  HDOP %.1f", gnss.satsUsed, gnss.hdop);
  centerText(b, 80, 2, C_TEXT);
  if (gnss.fixValid) {
    snprintf(b, sizeof(b), "%.5f %c", fabs(gnss.lat), gnss.lat >= 0 ? 'N' : 'S');
    centerText(b, 108, 2, TFT_CYAN);
    snprintf(b, sizeof(b), "%.5f %c", fabs(gnss.lon), gnss.lon >= 0 ? 'E' : 'W');
    centerText(b, 128, 2, TFT_CYAN);
    snprintf(b, sizeof(b), "%.1f", gnss.speedKmh);
    centerText(b, 160, 4, C_TEXT);
    snprintf(b, sizeof(b), "km/h   alt %.0f m", gnss.altM);
    centerText(b, 185, 2, C_DIM);
  } else {
    centerText("go outdoors,", 120, 2, C_TEXT);
    centerText("clear sky view", 140, 2, C_TEXT);
  }
}

void pageLevel() {
  float p = imu.pitchDeg() - levelZeroP, r = imu.rollDeg() - levelZeroR;
  bool level = fabsf(p) < 1.5f && fabsf(r) < 1.5f;
  if (level && !wasLevel) buzzer.play(MELODY_LEVEL);
  wasLevel = level;
  uint16_t c = level ? TFT_GREEN : C_HONEY;
  g->drawCircle(120, 120, 100, C_DIM);
  g->drawCircle(120, 120, 50, C_DIM);
  g->drawCircle(120, 120, 14, C_DIM);
  g->drawFastHLine(20, 120, 200, C_DIM);
  g->drawFastVLine(120, 20, 200, C_DIM);
  // bubble moves opposite to the tilt, 3 px per degree, kept inside the ring
  float bx = -r * 3, by = p * 3, d = sqrtf(bx * bx + by * by);
  if (d > 86) { bx *= 86 / d; by *= 86 / d; }
  g->fillCircle(120 + bx, 120 + by, 12, c);
  char b[32]; snprintf(b, sizeof(b), "P %+.1f  R %+.1f", p, r);
  centerText(b, 200, 2, C_TEXT);
}

void pageStopwatch() {
  uint32_t ms = swAccum + (swRunning ? millis() - swStart : 0);
  dotRing((ms / 1000) % 60, C_HONEY, C_DIM);
  char b[24];
  snprintf(b, sizeof(b), "%02lu:%02lu", (unsigned long)(ms / 60000), (unsigned long)(ms / 1000 % 60));
  centerText(b, 110, 7, C_TEXT);
  snprintf(b, sizeof(b), ".%02lu", (unsigned long)(ms / 10 % 100));
  centerText(b, 152, 4, C_HONEY);
  centerText(swRunning ? "BTN2 stop" : "BTN2 start, hold reset", 190, 2, C_DIM);
}

void pageSystem() {
  char b[40]; int y = 45;
  auto line = [&](const char *s, uint16_t c) { centerText(s, y, 2, c); y += 19; };
  snprintf(b, sizeof(b), "Battery %.2f V  %d%%", battery.volts, battery.percent); line(b, C_TEXT);
  line(battery.charging ? "Charging" : "On battery", battery.charging ? TFT_CYAN : C_DIM);
  snprintf(b, sizeof(b), "IMU 0x%02X  %.1f C", imu.whoAmI, imu.tempC); line(b, imu.ok ? C_TEXT : TFT_RED);
  snprintf(b, sizeof(b), "a %+.2f %+.2f %+.2f", imu.ax, imu.ay, imu.az); line(b, C_DIM);
  snprintf(b, sizeof(b), "g %+4.0f %+4.0f %+4.0f", imu.gx, imu.gy, imu.gz); line(b, C_DIM);
  snprintf(b, sizeof(b), "NMEA %lu  bad %lu", (unsigned long)gnss.nmeaOk, (unsigned long)gnss.nmeaBad); line(b, C_TEXT);
  snprintf(b, sizeof(b), "PPS %lu", (unsigned long)ppsCount); line(b, C_TEXT);
  snprintf(b, sizeof(b), "Bright %d/3  up %lus", brightIdx + 1, (unsigned long)(millis() / 1000)); line(b, C_DIM);
}

void drawFrame() {
  g->fillScreen(C_BG);
  switch (page) {
    case P_WATCH:     pageWatch();     break;
    case P_ACTIVITY:  pageActivity();  break;
    case P_GPS:       pageGps();       break;
    case P_LEVEL:     pageLevel();     break;
    case P_STOPWATCH: pageStopwatch(); break;
    case P_SYSTEM:    pageSystem();    break;
  }
  if (page != P_WATCH) centerText(PAGE_NAMES[page], 225, 1, C_DIM);
  if (useSprite) spr.pushSprite(0, 0);
}

// ---------------- Screen power ----------------
void wakeScreen() {
  lastActivity = millis();
  if (screenOn) return;
  screenOn = true;
  tft.writecommand(0x11); delay(5);        // GC9A01 Sleep Out
  drawFrame();
  setBacklight(BRIGHT[brightIdx]);
}

void sleepScreen() {
  if (!screenOn) return;
  screenOn = false;
  setBacklight(0);
  tft.writecommand(0x10);                  // GC9A01 Sleep In (keeps its RAM)
}

// ---------------- Input ----------------
void nextPage() {
  page = (page + 1) % P_COUNT;
  buzzer.play(MELODY_CLICK);
}

void handleButtons() {
  BtnEvent e1 = btn1.update(), e2 = btn2.update();
  if (e1 == BTN_NONE && e2 == BTN_NONE) return;

  if (!screenOn) { wakeScreen(); return; }  // first press only wakes the screen
  lastActivity = millis();

  if (e1 == BTN_SHORT) nextPage();
  if (e1 == BTN_LONG)  { buzzer.play(MELODY_CLICK); sleepScreen(); return; }

  if (e2 == BTN_NONE) return;
  bool longP = (e2 == BTN_LONG);
  switch (page) {
    case P_WATCH:
      if (longP) { buzzer.muted = !buzzer.muted; if (!buzzer.muted) buzzer.play(MELODY_OK); }
      else { analogFace = !analogFace; buzzer.play(MELODY_CLICK); }
      break;
    case P_ACTIVITY:
      if (longP) { imu.steps = 0; goalCelebrated = false; buzzer.play(MELODY_OK); }
      break;
    case P_GPS:
      if (!longP) { if (gnss.powered) gnss.powerOff(); else gnss.powerOn(); buzzer.play(MELODY_OK); }
      break;
    case P_LEVEL:
      if (!longP) { levelZeroP = imu.pitchDeg(); levelZeroR = imu.rollDeg(); buzzer.play(MELODY_OK); }
      break;
    case P_STOPWATCH:
      if (longP) { swRunning = false; swAccum = 0; buzzer.play(MELODY_OK); }
      else if (swRunning) { swAccum += millis() - swStart; swRunning = false; buzzer.play(MELODY_CLICK); }
      else { swStart = millis(); swRunning = true; buzzer.play(MELODY_CLICK); }
      break;
    case P_SYSTEM:
      if (!longP) { brightIdx = (brightIdx + 1) % 3; setBacklight(BRIGHT[brightIdx]); buzzer.play(MELODY_CLICK); }
      break;
  }
}

// ---------------- Setup / loop ----------------
void splash() {
  g->fillScreen(C_BG);
  // a little honeycomb bee badge
  for (int i = 0; i < 6; i++) {
    float a = (i * 60) * DEG_TO_RAD;
    g->fillCircle(120 + cosf(a) * 30, 95 + sinf(a) * 30, 14, C_HONEY);
  }
  g->fillCircle(120, 95, 16, TFT_BLACK);
  g->fillCircle(120, 95, 10, C_HONEY);
  centerText("BEEWATCH", 160, 4, C_HONEY);
  centerText("MK2", 188, 2, C_TEXT);
  if (useSprite) spr.pushSprite(0, 0);
}

void setup() {
  Serial.begin(115200);
  buzzer.begin();
  btn1.begin(); btn2.begin();

  pinMode(PIN_BACKLIGHT, OUTPUT);
  setBacklight(0);
  tft.init();
  tft.setRotation(0);
  tft.fillScreen(C_BG);
  spr.setColorDepth(16);
  useSprite = spr.createSprite(240, 240) != nullptr;   // 115 KB; falls back to direct drawing
  g = useSprite ? (TFT_eSPI *)&spr : &tft;
  splash();
  setBacklight(BRIGHT[brightIdx]);

  // Melody when the watch is switched on (power-on reset), a short click otherwise
  bool powerOn = esp_reset_reason() == ESP_RST_POWERON;
  buzzer.play(powerOn ? MELODY_POWER_ON : MELODY_CLICK);

  setClockFromBuildTime();
  battery.begin();
  if (!imu.begin()) Serial.println("MPU-6050 not found on I2C 0x68");
  gnss.begin();
  gnss.powerOn();                     // start GNSS so the clock syncs; BTN2 on GPS page toggles it

  // Let the melody finish over the splash screen
  while (buzzer.playing()) { buzzer.update(); gnss.update(); imu.update(); delay(1); }
  delay(300);
  lastActivity = millis();
  drawFrame();
}

void loop() {
  buzzer.update();
  imu.update();
  gnss.update();
  battery.update();
  handleButtons();

  // IMU gestures
  if (!screenOn && imu.raisedToLook()) wakeScreen();
  if (screenOn && imu.flicked()) { nextPage(); lastActivity = millis(); }
  if (screenOn) imuMotionIrq = false;

  // Events with sound
  if (!goalCelebrated && imu.steps >= STEP_GOAL) { goalCelebrated = true; buzzer.play(MELODY_GOAL); wakeScreen(); }
  if (gnss.gotFirstFix) { gnss.gotFirstFix = false; buzzer.play(MELODY_FIX); }
  struct tm t = localNow();
  if (gnss.clockSynced && t.tm_min == 0 && t.tm_hour != lastChimeHour) {   // hourly chime
    lastChimeHour = t.tm_hour;
    if (t.tm_hour >= 8 && t.tm_hour <= 22) buzzer.play(MELODY_OK);         // quiet at night
  }

  // Screen timeout (longer on pages you watch)
  uint32_t timeout = (page == P_LEVEL || page == P_STOPWATCH || page == P_GPS) ? 60000 : 15000;
  if (screenOn && millis() - lastActivity > timeout) sleepScreen();

  // Redraw: 20 fps on the level page, 5 fps elsewhere
  static uint32_t lastDraw = 0;
  uint32_t period = (page == P_LEVEL || page == P_STOPWATCH) ? 50 : 200;
  if (screenOn && millis() - lastDraw >= period) { lastDraw = millis(); drawFrame(); }
}
