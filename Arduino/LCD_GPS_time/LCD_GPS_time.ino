#include <HardwareSerial.h>
#include <Wire.h>
#include <TFT_eSPI.h>

#define GPS_EN_PIN     5
#define GPS_RST        6
#define BACKLIGHT_PIN  21

#define I2C_SDA        3
#define I2C_SCL        4

HardwareSerial GNSS(1);  // UART1 for GPS
TFT_eSPI tft = TFT_eSPI();

String nmeaBuffer = "";
bool gpsReady = false;

void setup() {
  // Init serials
  Serial.begin(115200);
  GNSS.begin(115200, SERIAL_8N1, 18, 17); // GPS on UART1

  pinMode(GPS_EN_PIN, OUTPUT);
  digitalWrite(GPS_EN_PIN, HIGH);

  pinMode(GPS_RST, OUTPUT);
  digitalWrite(GPS_RST, HIGH);

  pinMode(BACKLIGHT_PIN, OUTPUT);
  digitalWrite(BACKLIGHT_PIN, HIGH);

  // Display init
  tft.init();
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_GREEN);
  tft.setTextSize(1);
  tft.setCursor(40, 40);
  tft.println("Initializing GPS...");

  delay(1000);
  sendCommand("@GNS47");  // Enable GPS + all systems
  delay(500);
  sendCommand("@GSR");     // Start output
  delay(500);
  tft.setCursor(40, 60);
  tft.println("GPS commands sent.");
}

void loop() {
  while (GNSS.available()) {
    char c = GNSS.read();
    if (c == '\n') {
      processNMEA(nmeaBuffer);
      nmeaBuffer = "";
    } else if (c != '\r') {
      nmeaBuffer += c;
    }
  }
}

// === Add this utility at the top ===
String convertUTCtoIST(const char* utcTime) {
  int hh = (utcTime[0] - '0') * 10 + (utcTime[1] - '0');
  int mm = (utcTime[2] - '0') * 10 + (utcTime[3] - '0');
  int ss = (utcTime[4] - '0') * 10 + (utcTime[5] - '0');

  mm += 30;
  if (mm >= 60) {
    mm -= 60;
    hh += 1;
  }
  hh += 5;
  if (hh >= 24) hh -= 24;

  char istTime[9];
  sprintf(istTime, "%02d:%02d:%02d", hh, mm, ss);
  return String(istTime);
}

// ==== Send custom GPS commands ====
void sendCommand(const String &cmd) {
  GNSS.print(cmd);
  GNSS.print("\r\n"); // REYAX expects CRLF
  Serial.print("CMD: ");
  Serial.println(cmd);
}

// ==== Process NMEA sentences ====
void processNMEA(const String &line) {
  if (line.startsWith("$GPGGA")) {
    // GGA = Fix data
    displayGGA(line);
  } else if (line.startsWith("$GPRMC")) {
    // RMC = Recommended minimum data
    displayRMC(line);
  } else if (line.startsWith("$GPGSA")) {
    // GSA = Fix type and satellites
    displayGSA(line);
  }
}

// ==== Display Functions ====

void displayGGA(const String &line) {
  // Sample: $GPGGA,155242.00,1259.7462,N,07743.0356,E,1,04,4.0,912.8,M,-85.3,M,,*47
  char time[11], lat[12], ns[2], lon[13], ew[2], fix[2], sats[3], alt[8];
  sscanf(line.c_str(), "$GPGGA,%10[^,],%11[^,],%1[^,],%12[^,],%1[^,],%1[^,],%2[^,],%*[^,],%7[^,]", time, lat, ns, lon, ew, fix, sats, alt);

  tft.fillScreen(TFT_BLACK);
  tft.setCursor(40, 40);
  String istTime = convertUTCtoIST(time);
  tft.printf("Time: %s IST\n", istTime.c_str());
   tft.setCursor(40, 60);
  tft.printf("Fix: %s | Sats: %s\n", fix, sats);
   tft.setCursor(40, 80);
  tft.printf("Lat: %s %s\n", lat, ns);
   tft.setCursor(40, 100);
  tft.printf("Lon: %s %s\n", lon, ew);
   tft.setCursor(40, 120);
  tft.printf("Alt: %s m\n", alt);
}

void displayRMC(const String &line) {
  // Sample: $GPRMC,155242.00,A,1259.7462,N,07743.0356,E,0.8,233.3,170725,,,A,V*21
  char time[11], status[2], lat[12], ns[2], lon[13], ew[2], speed[6], date[7];
  sscanf(line.c_str(), "$GPRMC,%10[^,],%1[^,],%11[^,],%1[^,],%12[^,],%1[^,],%5[^,],%*[^,],%6[^,]", time, status, lat, ns, lon, ew, speed, date);

  tft.setCursor(40, 140);
  float speedKnots = atof(speed);
  float speedKmph = speedKnots * 1.852;
  tft.printf("Speed: %.2f km/h\n", speedKmph);
   tft.setCursor(40, 160);
  tft.printf("Date: %s\n", date);
   tft.setCursor(40, 180);
  tft.printf("Status: %s\n", status[0] == 'A' ? "Valid" : "Void");
}

void displayGSA(const String &line) {
  // GSA shows fix type
  char mode[2], fix[2];
  sscanf(line.c_str(), "$GPGSA,%1[^,],%1[^,]", mode, fix);

  tft.setCursor(40, 200);
  tft.printf("Mode: %s | Dim Fix: %sD\n", mode, fix);
}
