/*
 * BEEWATCH MK2 - GNSS (RYS8830) demo on the GC9A01 round LCD
 *
 * What it does
 *   - Powers the RYS8830, configures it with the "@" commands and starts a fix.
 *   - Waits for each command's "[XXX] Done" reply instead of blind delays.
 *   - Parses NMEA by sentence type, so it works with both $GP... (GPS only) and
 *     $GN... (multi-GNSS) talker IDs, verifies the checksum, and copes with the
 *     empty fields the module sends before it has a fix.
 *   - Shows local time and date (UTC + offset, with date roll-over), fix, satellites,
 *     HDOP, position, altitude, speed and course, redrawn without flicker.
 *   - Serial Monitor bridge: type any "@" command (e.g. @VER) at 115200 baud,
 *     line ending "Both NL & CR" or "Newline", and the module's reply is printed.
 *
 * See GNSS_COMMANDS.md in this folder for every command and GNSS term.
 *
 * Pins (from the BEEWATCH MK2 PCB):
 *   GPS_EN 5, GPS_RST 6, GPS_PPS 7, UART1 TX 17 -> GNSS RXD, UART1 RX 18 <- GNSS TXD
 *   Backlight 21. Display SPI pins are set in TFT_eSPI (see README.md).
 */

#include <Arduino.h>
#include <HardwareSerial.h>
#include <TFT_eSPI.h>

// ---------------- Board pins ----------------
#define GPS_EN_PIN     5    // High = GNSS powered (Q4/Q8 load switch)
#define GPS_RST_PIN    6    // High = run, low = reset (through level shifter Q7)
#define GPS_PPS_PIN    7    // 1PPS pulse from the module (through D3)
#define GPS_RX_PIN     18   // ESP32 receives NMEA here
#define GPS_TX_PIN     17   // ESP32 sends "@" commands here
#define BACKLIGHT_PIN  21

// ---------------- Settings ----------------
#define GPS_BAUD          115200
#define UTC_OFFSET_MIN    330      // India (IST) = UTC + 5:30. Change for your zone.
#define TZ_LABEL          "IST"

// @GNS: which satellite systems to use (bit mask, see GNSS_COMMANDS.md)
//   0x01 GPS | 0x02 GLONASS | 0x04 SBAS | 0x08 QZSS L1-CA | 0x20 QZSS L1-S | 0x80 Galileo
//   At most 2 of GLONASS/BeiDou/Galileo, and never GLONASS together with BeiDou.
#define GNSS_SYSTEMS      "0x8F"   // GPS + GLONASS + SBAS + QZSS L1-CA + Galileo

// @BSSL: which NMEA sentences to output (bit mask)
//   0x01 GGA | 0x02 GLL | 0x04 GSA | 0x08 GSV | 0x10 GNS | 0x20 RMC | 0x40 VTG | 0x80 ZDA
#define NMEA_SENTENCES    "0x25"   // GGA + GSA + RMC: all this screen needs

HardwareSerial GNSS(1);
TFT_eSPI tft = TFT_eSPI();

// ---------------- Parsed GNSS state ----------------
struct GnssState {
  bool    timeValid = false;   // UTC time received
  bool    dateValid = false;   // UTC date received (RMC)
  int     hh = 0, mm = 0, ss = 0;
  int     day = 0, month = 0, year = 0;
  int     fixQuality = 0;      // GGA: 0 none, 1 GPS fix, 2 differential (SBAS)
  int     fixMode = 1;         // GSA: 1 none, 2 = 2D, 3 = 3D
  int     satsUsed = 0;        // GGA: satellites used in the solution
  float   hdop = 0;            // GGA: horizontal dilution of precision (lower = better)
  bool    posValid = false;    // RMC status 'A'
  double  lat = 0, lon = 0;    // decimal degrees, + = N / E
  float   altM = 0;            // GGA: metres above mean sea level
  float   speedKmh = 0;        // RMC: knots * 1.852
  float   courseDeg = 0;       // RMC: degrees from true north
  uint32_t sentences = 0, badChecksum = 0;
  volatile uint32_t ppsCount = 0;
} gps;

bool screenDirty = true;

// ---------------- 1PPS ----------------
void IRAM_ATTR onPps() { gps.ppsCount++; }

// ---------------- GNSS command helper ----------------
// Sends "@CMD args" + CRLF and waits for "[CMD] Done". Any NMEA that arrives
// meanwhile is still parsed. Returns true on Done.
void handleLine(char *line);
static char rxLine[128];
static size_t rxLen = 0;
static char lastReply[64] = "";

// Read bytes from the module; returns true when a complete line was handled.
bool pumpGnss() {
  bool gotLine = false;
  while (GNSS.available()) {
    char c = (char)GNSS.read();
    if (c == '\r') continue;
    if (c == '\n') {
      rxLine[rxLen] = '\0';
      if (rxLen > 0) handleLine(rxLine);
      rxLen = 0;
      gotLine = true;
    } else if (rxLen < sizeof(rxLine) - 1) {
      rxLine[rxLen++] = c;
    } else {
      rxLen = 0;  // overlong line: drop it
    }
  }
  return gotLine;
}

bool gnssCommand(const char *cmd, uint32_t timeoutMs = 1500) {
  // Command name without the '@' and without arguments, e.g. "GNS"
  char name[8] = {0};
  const char *p = cmd + (cmd[0] == '@' ? 1 : 0);
  for (int i = 0; i < 7 && p[i] && p[i] != ' '; i++) name[i] = p[i];

  char expect[16];
  snprintf(expect, sizeof(expect), "[%s]", name);

  lastReply[0] = '\0';
  GNSS.print(cmd);
  GNSS.print("\r\n");
  Serial.printf(">> %s\n", cmd);

  uint32_t start = millis();
  while (millis() - start < timeoutMs) {
    pumpGnss();
    if (strncmp(lastReply, expect, strlen(expect)) == 0) {
      bool ok = strstr(lastReply, "Done") != nullptr;
      if (!ok) Serial.printf("!! %s failed: %s\n", name, lastReply);
      return ok;
    }
    delay(2);
  }
  Serial.printf("!! %s: no reply in %lu ms\n", name, (unsigned long)timeoutMs);
  return false;
}

// ---------------- NMEA helpers ----------------
bool checksumOk(const char *s) {
  // s starts with '$' and contains "*hh"
  const char *star = strchr(s, '*');
  if (!star || strlen(star) < 3) return false;
  uint8_t sum = 0;
  for (const char *q = s + 1; q < star; q++) sum ^= (uint8_t)*q;
  return sum == (uint8_t)strtol(star + 1, nullptr, 16);
}

// Split in place at commas. Empty fields become "" (unlike sscanf %[^,]).
int splitFields(char *s, char **f, int maxF) {
  int n = 0;
  f[n++] = s;
  for (char *q = s; *q && n < maxF; q++) {
    if (*q == ',') { *q = '\0'; f[n++] = q + 1; }
  }
  return n;
}

// "ddmm.mmmm" + hemisphere -> decimal degrees
double nmeaToDeg(const char *v, const char *hemi) {
  if (!*v) return 0;
  double raw = atof(v);
  int deg = (int)(raw / 100);
  double deg_dec = deg + (raw - deg * 100) / 60.0;
  if (*hemi == 'S' || *hemi == 'W') deg_dec = -deg_dec;
  return deg_dec;
}

void parseUtcTime(const char *t) {
  if (strlen(t) < 6) return;
  gps.hh = (t[0] - '0') * 10 + (t[1] - '0');
  gps.mm = (t[2] - '0') * 10 + (t[3] - '0');
  gps.ss = (t[4] - '0') * 10 + (t[5] - '0');
  gps.timeValid = true;
}

void handleGGA(char **f, int n) {
  // $--GGA,time,lat,N,lon,E,quality,sats,hdop,alt,M,...
  if (n < 10) return;
  parseUtcTime(f[1]);
  gps.fixQuality = atoi(f[6]);
  gps.satsUsed   = atoi(f[7]);
  gps.hdop       = *f[8] ? atof(f[8]) : 0;
  if (*f[9]) gps.altM = atof(f[9]);
}

void handleRMC(char **f, int n) {
  // $--RMC,time,status,lat,N,lon,E,speed(kn),course,ddmmyy,...
  if (n < 10) return;
  parseUtcTime(f[1]);
  gps.posValid = (f[2][0] == 'A');
  if (gps.posValid) {
    gps.lat = nmeaToDeg(f[3], f[4]);
    gps.lon = nmeaToDeg(f[5], f[6]);
  }
  gps.speedKmh  = *f[7] ? atof(f[7]) * 1.852f : 0;
  gps.courseDeg = *f[8] ? atof(f[8]) : 0;
  if (strlen(f[9]) == 6) {
    gps.day   = (f[9][0] - '0') * 10 + (f[9][1] - '0');
    gps.month = (f[9][2] - '0') * 10 + (f[9][3] - '0');
    gps.year  = 2000 + (f[9][4] - '0') * 10 + (f[9][5] - '0');
    gps.dateValid = true;
  }
  screenDirty = true;  // RMC arrives once per fix cycle: redraw then
}

void handleGSA(char **f, int n) {
  // $--GSA,A,mode,... With several systems one GSA comes per system;
  // they all carry the same mode, so the last one wins.
  if (n < 3) return;
  if (*f[2]) gps.fixMode = atoi(f[2]);
}

void handleLine(char *line) {
  if (line[0] == '[') {                 // Reply to an "@" command
    strncpy(lastReply, line, sizeof(lastReply) - 1);
    lastReply[sizeof(lastReply) - 1] = '\0';
    Serial.printf("<< %s\n", line);
    return;
  }
  if (line[0] != '$') {                 // Boot banner, @VER reply, etc.
    Serial.printf("<< %s\n", line);
    return;
  }
  if (!checksumOk(line)) { gps.badChecksum++; return; }
  gps.sentences++;

  *strchr(line, '*') = '\0';            // drop checksum before splitting
  char *f[24];
  int n = splitFields(line, f, 24);

  // f[0] is e.g. "$GNGGA": skip '$' + 2-letter talker ID, compare the type
  const char *type = f[0] + 3;
  if      (!strcmp(type, "GGA")) handleGGA(f, n);
  else if (!strcmp(type, "RMC")) handleRMC(f, n);
  else if (!strcmp(type, "GSA")) handleGSA(f, n);
}

// ---------------- Local time (UTC + offset, with date roll-over) ----------------
// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long)doe - 719468;
}

void localDateTime(struct tm &out) {
  long days = gps.dateValid ? daysFromCivil(gps.year, gps.month, gps.day) : 0;
  time_t t = (time_t)days * 86400 + gps.hh * 3600 + gps.mm * 60 + gps.ss
             + (time_t)UTC_OFFSET_MIN * 60;
  gmtime_r(&t, &out);
}

// ---------------- Display ----------------
// Round 240x240 screen: lines are centred and kept inside the circle.
void drawLine(int y, uint16_t color, uint8_t size, const char *text) {
  tft.setTextSize(size);
  tft.setTextColor(color, TFT_BLACK);       // background colour = no flicker
  tft.setTextPadding(200);                  // erase the old, longer text
  tft.drawString(text, 120, y);
}

void drawScreen() {
  char buf[40];
  struct tm lt;
  localDateTime(lt);

  if (gps.timeValid) snprintf(buf, sizeof(buf), "%02d:%02d:%02d", lt.tm_hour, lt.tm_min, lt.tm_sec);
  else               snprintf(buf, sizeof(buf), "--:--:--");
  drawLine(48, TFT_WHITE, 3, buf);

  if (gps.dateValid) snprintf(buf, sizeof(buf), "%02d-%02d-%04d %s", lt.tm_mday, lt.tm_mon + 1, lt.tm_year + 1900, TZ_LABEL);
  else               snprintf(buf, sizeof(buf), "no date yet");
  drawLine(78, TFT_LIGHTGREY, 1, buf);

  const char *fixTxt = gps.fixMode == 3 ? "3D fix" : gps.fixMode == 2 ? "2D fix" : "no fix";
  uint16_t fixCol    = gps.fixMode == 3 ? TFT_GREEN : gps.fixMode == 2 ? TFT_YELLOW : TFT_RED;
  snprintf(buf, sizeof(buf), "%s  sats %d", fixTxt, gps.satsUsed);
  drawLine(102, fixCol, 2, buf);

  if (gps.hdop > 0) snprintf(buf, sizeof(buf), "HDOP %.1f%s", gps.hdop, gps.fixQuality == 2 ? "  SBAS" : "");
  else              snprintf(buf, sizeof(buf), "HDOP --");
  drawLine(124, TFT_LIGHTGREY, 1, buf);

  if (gps.posValid) {
    snprintf(buf, sizeof(buf), "%.5f %c", fabs(gps.lat), gps.lat >= 0 ? 'N' : 'S');
    drawLine(142, TFT_CYAN, 2, buf);
    snprintf(buf, sizeof(buf), "%.5f %c", fabs(gps.lon), gps.lon >= 0 ? 'E' : 'W');
    drawLine(162, TFT_CYAN, 2, buf);
    snprintf(buf, sizeof(buf), "alt %.0f m  %.1f km/h", gps.altM, gps.speedKmh);
    drawLine(184, TFT_WHITE, 1, buf);
    snprintf(buf, sizeof(buf), "course %.0f deg", gps.courseDeg);
    drawLine(198, TFT_LIGHTGREY, 1, buf);
  } else {
    drawLine(142, TFT_CYAN, 2, "searching...");
    drawLine(162, TFT_CYAN, 2, "go outdoors");
    drawLine(184, TFT_WHITE, 1, "");
    drawLine(198, TFT_LIGHTGREY, 1, "");
  }
}

// ---------------- GNSS start-up ----------------
void startGnss() {
  pinMode(GPS_RST_PIN, OUTPUT);
  digitalWrite(GPS_RST_PIN, HIGH);     // not in reset
  pinMode(GPS_EN_PIN, OUTPUT);
  digitalWrite(GPS_EN_PIN, HIGH);      // power on
  delay(1000);                         // let the module boot (it prints a banner)
  pumpGnss();

  GNSS.print("@VER\r\n");             // firmware version: proves the link works.
  delay(300);                          // (@VER answers with a plain string,
  pumpGnss();                          //  not "[VER] Done", so no wait for Done)
  gnssCommand("@GSTP");                // to Idle: @GNS and @BSSL need Idle
  gnssCommand("@GNS " GNSS_SYSTEMS);   // satellite systems
  gnssCommand("@BSSL " NMEA_SENTENCES);// NMEA sentences to output
  gnssCommand("@GPPS 1");              // 1PPS pulse on GPIO7 once time is known
  // No @GTIM here: this demo has no time source before the first fix.
  // @GSR tries a hot start and falls back to warm/cold start by itself.
  gnssCommand("@GSR");                 // start positioning
}

void setup() {
  Serial.begin(115200);
  GNSS.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  pinMode(BACKLIGHT_PIN, OUTPUT);
  digitalWrite(BACKLIGHT_PIN, HIGH);

  pinMode(GPS_PPS_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(GPS_PPS_PIN), onPps, RISING);

  tft.init();
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(MC_DATUM);          // drawString(x, y) = centre of the text
  drawLine(110, TFT_GREEN, 2, "Starting GNSS");

  startGnss();
  tft.fillScreen(TFT_BLACK);
  drawScreen();
}

// Serial Monitor -> module bridge for trying commands by hand
void pumpSerialCommands() {
  static char cmd[64];
  static size_t len = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (len) { cmd[len] = '\0'; gnssCommand(cmd, 3000); len = 0; }
    } else if (len < sizeof(cmd) - 1) {
      cmd[len++] = c;
    }
  }
}

void loop() {
  pumpGnss();
  pumpSerialCommands();

  static uint32_t lastDraw = 0;
  if (screenDirty || millis() - lastDraw > 2000) {
    drawScreen();
    screenDirty = false;
    lastDraw = millis();
  }

  static uint32_t lastStats = 0;
  if (millis() - lastStats > 10000) {
    lastStats = millis();
    Serial.printf("NMEA ok %lu, bad checksum %lu, PPS pulses %lu\n",
                  (unsigned long)gps.sentences, (unsigned long)gps.badChecksum,
                  (unsigned long)gps.ppsCount);
  }
}
