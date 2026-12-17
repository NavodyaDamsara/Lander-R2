
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <math.h>

// =====================================================
// LANDER R2 - PREMIUM SCI-FI HUD
// ESP32 + ST7735 128x160
// =====================================================

// WiFi: enter your hotspot details
const char* WIFI_SSID = "Damsara";
const char* WIFI_PASSWORD = "04050809";

// Original TFT pins - unchanged
#define TFT_CS    5
#define TFT_DC    2
#define TFT_RST   4
#define TFT_MOSI  23
#define TFT_SCLK  18

Adafruit_ST7735 tft(TFT_CS, TFT_DC, TFT_RST);

// Premium palette
#define BG       0x0008
#define PANEL    0x0861
#define PANEL2   0x10A3
#define CYAN     0x07FF
#define GREEN    0x07E0
#define WHITE    0xFFFF
#define MUTED    0x9CF3
#define YELLOW   0xFFE0
#define RED      0xF800
#define ORANGE   0xFD20
#define LINE     0x22CB

// Weather values
float temperatureC = 0.0;
float windSpeedMS = 0.0;
float tempMaxC = 0.0;
float tempMinC = 0.0;

int humidity = 0;
int windDirection = 0;
int weatherCode = -1;
int forecastCode = -1;

bool weatherValid = false;
bool wifiWasConnected = false;

unsigned long lastSuccessfulWeather = 0;
unsigned long lastWeatherAttempt = 0;
unsigned long lastWiFiAttempt = 0;
unsigned long lastPageChange = 0;
unsigned long lastAnimation = 0;

const unsigned long WEATHER_INTERVAL = 60000UL;
const unsigned long PAGE_INTERVAL = 7000UL;
const unsigned long WIFI_RETRY_INTERVAL = 15000UL;
const unsigned long ANIMATION_INTERVAL = 80UL;

int currentPage = 0;
int animationFrame = 0;

// Function declarations
void connectWiFi();
bool fetchWeather();
void drawCurrentPage();
void drawHeader(const char* title, int page);
void drawFooter();
void drawHomePage();
void drawWeatherPage();
void drawWindPage();
void drawSystemPage();
void drawReactor(int cx, int cy, int frame);
void drawWeatherIcon(int x, int y, int code);
void drawCloud(int x, int y, uint16_t color);
void drawSun(int x, int y);
void drawCard(int x, int y, int w, int h,
              const char* label, String value,
              const char* unit);
String weatherDescription(int code);
String compassDirection(int degrees);

// =====================================================
// SETUP
// =====================================================
void setup() {
  Serial.begin(115200);
  delay(500);

  Serial.println();
  Serial.println("LANDER R2 PREMIUM HUD STARTING");

  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_BLACKTAB);
  tft.setRotation(0);
  tft.fillScreen(BG);
  tft.setTextWrap(false);

  tft.setTextSize(1);
  tft.setTextColor(CYAN);
  tft.setCursor(8, 45);
  tft.println("LANDER R2");

  tft.setTextColor(WHITE);
  tft.setCursor(8, 63);
  tft.println("SCI-FI WEATHER HUD");

  tft.setTextColor(MUTED);
  tft.setCursor(8, 83);
  tft.println("BOOTING SYSTEM...");

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  connectWiFi();

  if (WiFi.status() == WL_CONNECTED) {
    lastWeatherAttempt = millis();
    fetchWeather();
  }

  drawCurrentPage();

  lastPageChange = millis();
  lastAnimation = millis();
}

// =====================================================
// MAIN LOOP
// =====================================================
void loop() {
  unsigned long now = millis();

  // WiFi reconnect
  if (WiFi.status() != WL_CONNECTED &&
      now - lastWiFiAttempt >= WIFI_RETRY_INTERVAL) {

    lastWiFiAttempt = now;

    Serial.println("WiFi reconnecting...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }

  bool connected = (WiFi.status() == WL_CONNECTED);

  if (connected != wifiWasConnected) {
    wifiWasConnected = connected;
    drawCurrentPage();
  }

  // Live weather update
  if (connected &&
      (lastWeatherAttempt == 0 ||
       now - lastWeatherAttempt >= WEATHER_INTERVAL)) {

    lastWeatherAttempt = now;
    fetchWeather();
    drawCurrentPage();
  }

  // Change page
  if (now - lastPageChange >= PAGE_INTERVAL) {
    lastPageChange = now;
    currentPage = (currentPage + 1) % 4;
    animationFrame = 0;
    drawCurrentPage();
  }

  // Animate only HOME and WIND pages
  if ((currentPage == 0 || currentPage == 2) &&
      now - lastAnimation >= ANIMATION_INTERVAL) {

    lastAnimation = now;
    animationFrame++;

    if (currentPage == 0) {
      drawHomePage();
    } else {
      drawWindPage();
    }
  }

  delay(10);
}

// =====================================================
// WIFI
// =====================================================
void connectWiFi() {
  Serial.print("Connecting to hotspot: ");
  Serial.println(WIFI_SSID);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - start < 15000UL) {
    delay(300);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    wifiWasConnected = true;
    Serial.println("WiFi connected!");
    Serial.println(WiFi.localIP());
  } else {
    wifiWasConnected = false;
    Serial.println("WiFi connection failed.");
  }
}

// =====================================================
// LIVE WEATHER API - ORIGINAL SETTINGS RETAINED
// =====================================================
bool fetchWeather() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("ERROR: WiFi disconnected");
    return false;
  }

  String url =
    "https://api.open-meteo.com/v1/forecast"
    "?latitude=6.9271"
    "&longitude=79.8612"
    "&current=temperature_2m,relative_humidity_2m,"
    "wind_speed_10m,wind_direction_10m,weather_code"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min"
    "&forecast_days=2"
    "&timezone=Asia%2FColombo"
    "&wind_speed_unit=ms";

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient https;
  https.setTimeout(15000);

  Serial.println("Fetching Colombo weather...");

  if (!https.begin(client, url)) {
    Serial.println("HTTPS begin failed");
    return false;
  }

  https.addHeader("Accept", "application/json");

  int httpCode = https.GET();

  Serial.print("HTTP status: ");
  Serial.println(httpCode);

  if (httpCode != HTTP_CODE_OK) {
    Serial.println(https.errorToString(httpCode));
    Serial.println(https.getString());
    https.end();
    return false;
  }

  String payload = https.getString();
  https.end();

  DynamicJsonDocument doc(8192);
  DeserializationError error = deserializeJson(doc, payload);

  if (error) {
    Serial.print("JSON error: ");
    Serial.println(error.c_str());
    Serial.println(payload);
    return false;
  }

  if (doc["error"].as<bool>()) {
    Serial.print("API error: ");
    Serial.println(doc["reason"] | "Unknown");
    return false;
  }

  JsonObject current = doc["current"];

  if (current.isNull() ||
      current["temperature_2m"].isNull() ||
      current["relative_humidity_2m"].isNull() ||
      current["wind_speed_10m"].isNull() ||
      current["wind_direction_10m"].isNull() ||
      current["weather_code"].isNull()) {

    Serial.println("Missing weather fields");
    return false;
  }

  temperatureC = current["temperature_2m"].as<float>();
  humidity = current["relative_humidity_2m"].as<int>();
  windSpeedMS = current["wind_speed_10m"].as<float>();
  windDirection = current["wind_direction_10m"].as<int>();
  weatherCode = current["weather_code"].as<int>();

  JsonObject daily = doc["daily"];
  JsonArray maxArray = daily["temperature_2m_max"];
  JsonArray minArray = daily["temperature_2m_min"];
  JsonArray codeArray = daily["weather_code"];

  if (!maxArray.isNull() && maxArray.size() > 0)
    tempMaxC = maxArray[0].as<float>();

  if (!minArray.isNull() && minArray.size() > 0)
    tempMinC = minArray[0].as<float>();

  if (!codeArray.isNull() && codeArray.size() > 0)
    forecastCode = codeArray[0].as<int>();

  weatherValid = true;
  lastSuccessfulWeather = millis();

  Serial.println("WEATHER UPDATED SUCCESSFULLY");
  Serial.printf("Temperature: %.1f C\n", temperatureC);
  Serial.printf("Humidity: %d %%\n", humidity);
  Serial.printf("Wind: %.1f m/s\n", windSpeedMS);
  Serial.printf("Direction: %d degrees\n", windDirection);

  return true;
}

// =====================================================
// WEATHER DESCRIPTION
// =====================================================
String weatherDescription(int code) {
  if (code < 0) return "Unknown";
  if (code == 0) return "Clear sky";
  if (code == 1) return "Mainly clear";
  if (code == 2) return "Partly cloudy";
  if (code == 3) return "Overcast";
  if (code == 45 || code == 48) return "Fog";
  if (code >= 51 && code <= 57) return "Drizzle";
  if (code >= 61 && code <= 67) return "Rain";
  if (code >= 71 && code <= 77) return "Snow";
  if (code >= 80 && code <= 82) return "Rain showers";
  if (code == 85 || code == 86) return "Snow showers";
  if (code >= 95 && code <= 99) return "Thunderstorm";
  return "Unknown";
}

// =====================================================
// COMPASS LABEL
// =====================================================
String compassDirection(int degrees) {
  if (degrees < 0) return "--";

  const char* dirs[] = {
    "N", "NNE", "NE", "ENE",
    "E", "ESE", "SE", "SSE",
    "S", "SSW", "SW", "WSW",
    "W", "WNW", "NW", "NNW"
  };

  return String(dirs[((degrees + 11) % 360) / 22]);
}

// =====================================================
// HEADER
// =====================================================
void drawHeader(const char* title, int page) {
  tft.fillScreen(BG);
  tft.fillRect(0, 0, 128, 22, PANEL);
  tft.drawFastHLine(0, 22, 128, CYAN);

  tft.setTextSize(1);
  tft.setTextColor(CYAN);
  tft.setCursor(5, 7);
  tft.print(title);

  tft.setTextColor(
    WiFi.status() == WL_CONNECTED ? GREEN : RED
  );
  tft.setCursor(98, 7);
  tft.print(WiFi.status() == WL_CONNECTED ? "WIFI+" : "WIFI-");

  for (int i = 0; i < 4; i++) {
    tft.fillCircle(49 + i * 10, 29, 2,
                   i == page ? CYAN : PANEL2);
  }
}

// =====================================================
// FOOTER
// =====================================================
void drawFooter() {
  tft.drawFastHLine(0, 147, 128, LINE);

  tft.setTextSize(1);
  tft.setTextColor(MUTED);
  tft.setCursor(5, 152);

  if (weatherValid) {
    unsigned long age =
      (millis() - lastSuccessfulWeather) / 1000UL;

    tft.print("LIVE ");
    tft.print(age);
    tft.print("s");
  } else {
    tft.print("WAITING FOR DATA");
  }

  tft.fillCircle(118, 155, 2,
                 weatherValid ? GREEN : YELLOW);
}

// =====================================================
// REACTOR ANIMATION
// =====================================================
void drawReactor(int cx, int cy, int frame) {
  // Draw circular reactor rings
  tft.drawCircle(cx, cy, 29, LINE);
  tft.drawCircle(cx, cy, 25, CYAN);
  tft.drawCircle(cx, cy, 18, PANEL2);
  tft.drawCircle(cx, cy, 12, CYAN);

  // Rotating outer markers
  for (int i = 0; i < 12; i++) {
    float a = (i * 30 + frame * 5) * 0.0174533f;

    int x1 = cx + (int)(32 * cos(a));
    int y1 = cy + (int)(32 * sin(a));
    int x2 = cx + (int)(36 * cos(a));
    int y2 = cy + (int)(36 * sin(a));

    uint16_t col = (i % 3 == 0) ? GREEN : CYAN;
    tft.drawLine(x1, y1, x2, y2, col);
  }

  // Rotating inner markers
  for (int i = 0; i < 4; i++) {
    float a = (i * 90 - frame * 7) * 0.0174533f;

    int x = cx + (int)(20 * cos(a));
    int y = cy + (int)(20 * sin(a));

    tft.fillCircle(x, y, 2, GREEN);
  }

  // Reactor core pulse
  int pulse = (frame / 3) % 3;
  int radius = 5 + pulse;

  tft.fillCircle(cx, cy, radius, CYAN);
  tft.fillCircle(cx, cy, 3, WHITE);
}

// =====================================================
// WEATHER ICONS
// =====================================================
void drawSun(int x, int y) {
  tft.fillCircle(x, y, 5, YELLOW);
  tft.drawCircle(x, y, 8, YELLOW);

  for (int a = 0; a < 8; a++) {
    float angle = a * 0.785398f;

    int x1 = x + (int)(10 * cos(angle));
    int y1 = y + (int)(10 * sin(angle));
    int x2 = x + (int)(13 * cos(angle));
    int y2 = y + (int)(13 * sin(angle));

    tft.drawLine(x1, y1, x2, y2, YELLOW);
  }
}

void drawCloud(int x, int y, uint16_t color) {
  tft.fillCircle(x - 6, y, 5, color);
  tft.fillCircle(x, y - 4, 7, color);
  tft.fillCircle(x + 7, y, 5, color);
  tft.fillRoundRect(x - 11, y, 22, 6, 3, color);
}

void drawWeatherIcon(int x, int y, int code) {
  if (code == 0) {
    drawSun(x, y);
  } else if (code == 1 || code == 2) {
    drawSun(x - 6, y - 5);
    drawCloud(x + 4, y + 4, CYAN);
  } else if (code == 3 || code == 45 || code == 48) {
    drawCloud(x, y, MUTED);
  } else if ((code >= 51 && code <= 67) ||
             (code >= 80 && code <= 82)) {
    drawCloud(x, y - 3, MUTED);
    tft.drawLine(x - 6, y + 6, x - 9, y + 11, CYAN);
    tft.drawLine(x, y + 6, x - 3, y + 11, CYAN);
    tft.drawLine(x + 6, y + 6, x + 3, y + 11, CYAN);
  } else if (code >= 95 && code <= 99) {
    drawCloud(x, y - 4, MUTED);
    tft.drawLine(x + 2, y + 3, x - 3, y + 10, YELLOW);
    tft.drawLine(x - 3, y + 10, x + 1, y + 10, YELLOW);
    tft.drawLine(x + 1, y + 10, x - 3, y + 15, YELLOW);
  } else {
    drawCloud(x, y, CYAN);
  }
}

// =====================================================
// METRIC CARD
// =====================================================
void drawCard(int x, int y, int w, int h,
              const char* label, String value,
              const char* unit) {
  tft.fillRoundRect(x, y, w, h, 5, PANEL);
  tft.drawRoundRect(x, y, w, h, 5, LINE);

  tft.setTextSize(1);
  tft.setTextColor(MUTED);
  tft.setCursor(x + 5, y + 5);
  tft.print(label);

  tft.setTextColor(WHITE);
  tft.setCursor(x + 5, y + 19);
  tft.print(value);

  tft.setTextColor(CYAN);
  tft.print(unit);
}

// =====================================================
// PAGE 1 - HOME REACTOR
// =====================================================
void drawHomePage() {
  drawHeader("LANDER R2", 0);

  tft.setTextSize(1);
  tft.setTextColor(MUTED);
  tft.setCursor(5, 38);
  tft.print("REACTOR CORE / 01");

  // Animated reactor
  drawReactor(64, 78, animationFrame);

  tft.setTextColor(GREEN);
  tft.setCursor(33, 119);
  tft.print("SYSTEM READY");

  tft.setTextColor(WHITE);
  tft.setCursor(8, 133);

  if (weatherValid) {
    tft.print("TEMP ");
    tft.print(temperatureC, 1);
    tft.print("C");
  } else {
    tft.print("WEATHER WAITING");
  }

  drawFooter();
}

// =====================================================
// PAGE 2 - WEATHER
// =====================================================
void drawWeatherPage() {
  drawHeader("WEATHER HUD", 1);

  if (!weatherValid) {
    tft.setTextSize(1);
    tft.setTextColor(YELLOW);
    tft.setCursor(8, 70);
    tft.println("Waiting for weather");
    drawFooter();
    return;
  }

  tft.setTextSize(1);
  tft.setTextColor(MUTED);
  tft.setCursor(6, 39);
  tft.print("COLOMBO / LIVE");

  drawWeatherIcon(103, 57, weatherCode);

  tft.setTextSize(2);
  tft.setTextColor(WHITE);
  tft.setCursor(6, 53);
  tft.print(temperatureC, 1);
  tft.print((char)247);
  tft.print("C");

  tft.setTextSize(1);
  tft.setTextColor(GREEN);
  tft.setCursor(6, 76);
  tft.print(weatherDescription(weatherCode));

  drawCard(5, 89, 57, 27,
           "HUMIDITY", String(humidity), "%");

  drawCard(66, 89, 57, 27,
           "WIND", String(windSpeedMS, 1), "m/s");

  tft.setTextColor(YELLOW);
  tft.setCursor(7, 128);
  tft.print("H ");
  tft.print(tempMaxC, 1);
  tft.print("C");

  tft.setTextColor(CYAN);
  tft.setCursor(69, 128);
  tft.print("L ");
  tft.print(tempMinC, 1);
  tft.print("C");

  drawFooter();
}

// =====================================================
// PAGE 3 - WIND COMPASS HUD
// =====================================================
void drawWindPage() {
  drawHeader("WIND COMPASS", 2);

  if (!weatherValid) {
    tft.setTextSize(1);
    tft.setTextColor(YELLOW);
    tft.setCursor(8, 70);
    tft.println("Waiting for weather");
    drawFooter();
    return;
  }

  int cx = 34;
  int cy = 85;
  int r = 25;

  // Compass rings
  tft.drawCircle(cx, cy, r, LINE);
  tft.drawCircle(cx, cy, r - 4, PANEL2);

  // Compass labels
  tft.setTextSize(1);
  tft.setTextColor(CYAN);

  tft.setCursor(cx - 2, cy - r - 9);
  tft.print("N");

  tft.setCursor(cx - 2, cy + r + 1);
  tft.print("S");

  tft.setCursor(cx - r - 8, cy - 3);
  tft.print("W");

  tft.setCursor(cx + r + 2, cy - 3);
  tft.print("E");

  // Wind pointer; angle indicates wind direction
  float a = (windDirection - 90) * 0.0174533f;

  int ex = cx + (int)(18 * cos(a));
  int ey = cy + (int)(18 * sin(a));

  tft.drawLine(cx, cy, ex, ey, CYAN);
  tft.fillCircle(ex, ey, 3, GREEN);
  tft.fillCircle(cx, cy, 3, WHITE);

  // Animated sweep marker
  float sweepAngle = animationFrame * 0.09f;
  int sx = cx + (int)(20 * cos(sweepAngle));
  int sy = cy + (int)(20 * sin(sweepAngle));
  tft.fillCircle(sx, sy, 1, YELLOW);

  // Speed panel
  tft.setTextSize(1);
  tft.setTextColor(MUTED);
  tft.setCursor(69, 43);
  tft.print("WIND SPEED");

  tft.setTextSize(2);
  tft.setTextColor(GREEN);
  tft.setCursor(69, 59);
  tft.print(windSpeedMS, 1);

  tft.setTextSize(1);
  tft.setTextColor(WHITE);
  tft.setCursor(71, 80);
  tft.print("m/s");

  tft.setTextColor(MUTED);
  tft.setCursor(6, 123);
  tft.print("DIRECTION");

  tft.setTextColor(CYAN);
  tft.setCursor(68, 123);
  tft.print(compassDirection(windDirection));

  tft.setTextColor(WHITE);
  tft.setCursor(6, 136);
  tft.print("Bearing: ");
  tft.print(windDirection);
  tft.print((char)247);

  drawFooter();
}

// =====================================================
// PAGE 4 - SYSTEM
// =====================================================
void drawSystemPage() {
  drawHeader("SYSTEM STATUS", 3);

  tft.setTextSize(1);
  tft.setTextColor(MUTED);
  tft.setCursor(6, 39);
  tft.print("DEVICE MONITOR");

  tft.fillRoundRect(5, 51, 118, 24, 4, PANEL);
  tft.drawRoundRect(5, 51, 118, 24, 4, LINE);

  tft.setTextColor(WHITE);
  tft.setCursor(11, 60);
  tft.print("WiFi");

  tft.setTextColor(
    WiFi.status() == WL_CONNECTED ? GREEN : RED
  );
  tft.setCursor(67, 60);
  tft.print(
    WiFi.status() == WL_CONNECTED
      ? "CONNECTED" : "OFFLINE"
  );

  tft.fillRoundRect(5, 81, 118, 24, 4, PANEL);
  tft.drawRoundRect(5, 81, 118, 24, 4, LINE);

  tft.setTextColor(WHITE);
  tft.setCursor(11, 90);
  tft.print("Weather API");

  tft.setTextColor(weatherValid ? GREEN : YELLOW);
  tft.setCursor(76, 90);
  tft.print(weatherValid ? "LIVE" : "WAITING");

  tft.setTextColor(MUTED);
  tft.setCursor(6, 113);
  tft.print("IP ADDRESS");

  tft.setTextColor(CYAN);
  tft.setCursor(6, 127);

  if (WiFi.status() == WL_CONNECTED) {
    tft.print(WiFi.localIP().toString());
  } else {
    tft.print("Not connected");
  }

  drawFooter();
}

// =====================================================
// PAGE ROUTER
// =====================================================
void drawCurrentPage() {
  switch (currentPage) {
    case 0:
      drawHomePage();
      break;

    case 1:
      drawWeatherPage();
      break;

    case 2:
      drawWindPage();
      break;

    case 3:
      drawSystemPage();
      break;
  }
}
