#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <SPI.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <math.h>
#include <time.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "BuddyAnimation.h"
#include "WeatherCertificates.h"
#include "RoundedClockDigits.h"

// Edit these two lines before uploading. Use a 2.4 GHz Wi-Fi network.
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
String savedSsid;
String savedPassword;
String serialLine;

// Weather location. These coordinates are Osaka city, Japan.
constexpr double LATITUDE = 34.6937;
constexpr double LONGITUDE = 135.5023;
const char* CITY_NAME = "OSAKA";
constexpr uint8_t DISPLAY_ROTATION = 0;  // 0, 1, 2, or 3
constexpr bool DISPLAY_INVERT = true;

// A1 / A2 carrier wiring. LCD SCL and SDA are SPI signals.
Adafruit_ST7789 lcd(&SPI, D4, D1, D3);  // CS, DC, RESET
GFXcanvas16 frame(240, 240);
constexpr uint16_t BACKGROUND = 0x0863;
constexpr uint16_t MINT = 0x77F9;
constexpr uint16_t MUTED = 0xAD75;
constexpr uint16_t WHITE = 0xFFFF;
constexpr uint16_t YELLOW = 0xFE88;
constexpr uint32_t WEATHER_INTERVAL_MS = 15UL * 60UL * 1000UL;
constexpr uint32_t WEATHER_RETRY_MS = 60UL * 1000UL;
constexpr uint32_t WIFI_RETRY_MS = 30UL * 1000UL;

float temperature = NAN;
int humidity = -1;
int weatherCode = -1;
char weatherTime[6] = "--:--";
bool haveWeather = false;
bool lastWeatherOk = false;
bool wasConnected = false;
uint32_t lastWeatherAttempt = 0;
uint32_t lastWeatherSuccess = 0;
uint32_t lastWifiAttempt = 0;
uint32_t lastDraw = 0;
const char* connectionMessage = "Connecting Wi-Fi...";
BuddyAnimation buddy;
QueueHandle_t weatherResults = nullptr;
TaskHandle_t weatherTask = nullptr;
bool weatherBusy = false;
bool showingDetails = true;
bool forceRedraw = true;
uint32_t lastFullDraw = 0;
uint32_t displayStarted = 0;

struct WeatherResult {
  bool ok = false;
  float degrees = NAN;
  int humidity = -1;
  int code = -1;
  char time[6] = "--:--";
};

void readBrowserSettings() {
  while (Serial.available()) {
    char input = Serial.read();
    if (input == '\n') {
      JsonDocument request;
      DeserializationError error = deserializeJson(request, serialLine);
      serialLine = "";
      if (error) {
        continue;
      }
      const char* command = request["cmd"] | "";
      if (strcmp(command, "hello") == 0 || strcmp(command, "status") == 0) {
        JsonDocument response;
        response["device"] = "DeskBuddy";
        response["version"] = "1.3.1";
        response["connected"] = WiFi.status() == WL_CONNECTED;
        response["ip"] = WiFi.localIP().toString();
        serializeJson(response, Serial);
        Serial.println();
      } else if (strcmp(command, "wifi") == 0 &&
                 request["ssid"].is<const char*>() &&
                 request["password"].is<const char*>()) {
        String ssid = request["ssid"].as<String>();
        String password = request["password"].as<String>();
        if (ssid.length() == 0 || ssid.length() > 32 || password.length() > 64) {
          Serial.println("{\"error\":\"Invalid Wi-Fi settings\"}");
          continue;
        }
        Preferences preferences;
        if (!preferences.begin("deskbuddy", false)) {
          Serial.println("{\"error\":\"Could not save Wi-Fi settings\"}");
          continue;
        }
        String settings;
        JsonDocument stored;
        stored["ssid"] = ssid;
        stored["password"] = password;
        serializeJson(stored, settings);
        size_t written = preferences.putString("wifi", settings);
        preferences.end();
        if (written == 0) {
          Serial.println("{\"error\":\"Could not save Wi-Fi settings\"}");
          continue;
        }
        savedSsid = ssid;
        savedPassword = password;
        WiFi.disconnect();
        WiFi.begin(savedSsid.c_str(), savedPassword.c_str());
        connectionMessage = "Connecting Wi-Fi...";
        lastWifiAttempt = millis();
        Serial.println("{\"saved\":true}");
      }
    } else if (input != '\r') {
      if (serialLine.length() < 1024) {
        serialLine += input;
      } else {
        serialLine = "";
      }
    }
  }
}

const char* weatherName(int code) {
  switch (code) {
    case 0: return "CLEAR";
    case 1: return "MOSTLY CLEAR";
    case 2: return "PARTLY CLOUDY";
    case 3: return "CLOUDY";
    case 45:
    case 48: return "FOG";
    case 51:
    case 53:
    case 55: return "DRIZZLE";
    case 56:
    case 57:
    case 66:
    case 67: return "FREEZING RAIN";
    case 61:
    case 63:
    case 65: return "RAIN";
    case 71:
    case 73:
    case 75:
    case 77: return "SNOW";
    case 80:
    case 81:
    case 82: return "SHOWERS";
    case 85:
    case 86: return "SNOW SHOWERS";
    case 95:
    case 96:
    case 99: return "THUNDERSTORM";
    default: return "WEATHER UNKNOWN";
  }
}

bool fetchWeather(WeatherResult& result) {
  WiFiClientSecure client;
  client.setCACert(WEATHER_ROOT_CERTIFICATES);
  client.setHandshakeTimeout(8);
  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(6000);
  String url = "https://api.open-meteo.com/v1/forecast?latitude=";
  url += String(LATITUDE, 4);
  url += "&longitude=";
  url += String(LONGITUDE, 4);
  url += "&current=temperature_2m,relative_humidity_2m,weather_code";
  url += "&timezone=Asia%2FTokyo&forecast_days=1";

  if (!http.begin(client, url)) {
    Serial.println("Weather: HTTP initialization failed");
    return false;
  }
  int status = http.GET();
  if (status != HTTP_CODE_OK) {
    Serial.printf("Weather: HTTP error %d\n", status);
    http.end();
    return false;
  }

  JsonDocument data;
  DeserializationError error = deserializeJson(data, http.getString());
  http.end();
  if (error) {
    Serial.printf("Weather: JSON error %s\n", error.c_str());
    return false;
  }
  JsonObject current = data["current"];
  if (!current["temperature_2m"].is<float>() ||
      !current["relative_humidity_2m"].is<int>() ||
      !current["weather_code"].is<int>() ||
      !current["time"].is<const char*>()) {
    Serial.println("Weather: missing current values");
    return false;
  }
  float newTemperature = current["temperature_2m"];
  int newHumidity = current["relative_humidity_2m"];
  int newCode = current["weather_code"];
  const char* timestamp = current["time"];
  if (!isfinite(newTemperature) || newHumidity < 0 || newHumidity > 100 ||
      newCode < 0 || strlen(timestamp) < 16) {
    Serial.println("Weather: invalid current values");
    return false;
  }
  result.degrees = newTemperature;
  result.humidity = newHumidity;
  result.code = newCode;
  memcpy(result.time, timestamp + 11, 5);
  result.time[5] = '\0';
  return true;
}

// Only this worker uses HTTP. The main loop owns all screen and UI state.
void weatherWorker(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    WeatherResult result;
    result.ok = fetchWeather(result);
    xQueueSend(weatherResults, &result, portMAX_DELAY);
  }
}

void textAt(int x, int y, uint8_t size, uint16_t color, const char* text) {
  frame.setCursor(x, y);
  frame.setTextSize(size);
  frame.setTextColor(color);
  frame.print(text);
}

constexpr uint16_t DASHBOARD_BG = 0x0885;
constexpr uint16_t CARD_BG = 0x1149;
constexpr uint16_t TRACK_BG = 0x21ED;
constexpr uint16_t ICE = 0xAFDF;
constexpr uint16_t LIME = 0xDFA9;
constexpr uint16_t BLUE = 0x4D7F;


void drawWeatherIcon(int x, int y, int code) {
  if (code < 0) {
    frame.drawRoundRect(x + 3, y + 6, 38, 31, 8, MUTED);
    textAt(x + 16, y + 14, 2, MUTED, "-");
    return;
  }
  if (code <= 2) {
    frame.fillCircle(x + 26, y + 16, 9, LIME);
    frame.drawFastHLine(x + 37, y + 16, 5, LIME);
    frame.drawFastVLine(x + 26, y + 3, 3, LIME);
    frame.drawFastVLine(x + 26, y + 27, 5, LIME);
    if (code == 0) {
      frame.drawFastHLine(x + 10, y + 16, 5, LIME);
      return;
    }
  }
  frame.fillCircle(x + 17, y + 19, 10, ICE);
  frame.fillCircle(x + 30, y + 23, 8, ICE);
  frame.fillRoundRect(x + 5, y + 23, 32, 10, 5, ICE);
  if (code == 45 || code == 48) {
    frame.drawFastHLine(x + 8, y + 37, 26, BLUE);
    frame.drawFastHLine(x + 14, y + 41, 26, BLUE);
  } else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
    for (int offset = 10; offset <= 34; offset += 10) frame.fillCircle(x + offset, y + 38, 1, WHITE);
  } else if (code >= 95) {
    frame.fillTriangle(x + 24, y + 31, x + 15, y + 40, x + 26, y + 40, LIME);
    frame.fillTriangle(x + 20, y + 37, x + 28, y + 37, x + 18, y + 46, LIME);
  } else if (code >= 51) {
    for (int offset = 12; offset <= 33; offset += 9) {
      frame.drawLine(x + offset, y + 36, x + offset - 3, y + 42, BLUE);
    }
  }
}

void drawWeatherMeter(int x, const char* label, const char* value, const char* unit,
                      float fraction, uint16_t color) {
  frame.fillRoundRect(x, 159, 105, 53, 7, CARD_BG);
  textAt(x + 9, 166, 1, ICE, label);
  textAt(x + 9, 178, 2, WHITE, value);
  textAt(x + 11 + strlen(value) * 12, 182, 1, ICE, unit);
  frame.fillRoundRect(x + 9, 200, 87, 5, 2, TRACK_BG);
  int fill = lroundf(constrain(fraction, 0.0f, 1.0f) * 87);
  if (fill > 0) frame.fillRoundRect(x + 9, 200, fill, 5, min(fill / 2, 2), color);
}

void drawDetailsScreen() {
  frame.fillScreen(DASHBOARD_BG);
  textAt(12, 13, strlen(CITY_NAME) <= 13 ? 2 : 1, LIME, CITY_NAME);
  const char* condition = haveWeather ? weatherName(weatherCode) : "WEATHER PENDING";
  textAt(12, 37, strlen(condition) <= 13 ? 2 : 1, ICE, condition);
  drawWeatherIcon(183, 8, haveWeather ? weatherCode : -1);
  frame.drawFastHLine(12, 57, 216, TRACK_BG);
  time_t now = time(nullptr);
  bool clockReady = now > 1700000000;
  char clockText[6] = "--:--";
  char dateText[15] = "----/--/-- ---";
  char secondText[3] = "--";
  if (clockReady) {
    struct tm local;
    localtime_r(&now, &local);
    strftime(clockText, sizeof(clockText), "%H:%M", &local);
    strftime(dateText, sizeof(dateText), "%Y/%m/%d %a", &local);
    strftime(secondText, sizeof(secondText), "%S", &local);
  }
  rounded_clock::draw(frame, 12, 67, clockText[0], ICE, DASHBOARD_BG);
  rounded_clock::draw(frame, 55, 67, clockText[1], ICE, DASHBOARD_BG);
  frame.fillCircle(106, 87, 4, ICE);
  frame.fillCircle(106, 106, 4, ICE);
  rounded_clock::draw(frame, 122, 67, clockText[3], LIME, DASHBOARD_BG);
  rounded_clock::draw(frame, 165, 67, clockText[4], LIME, DASHBOARD_BG);
  rounded_clock::draw(frame, 205, 106, secondText[0], ICE, DASHBOARD_BG, 3);
  rounded_clock::draw(frame, 219, 106, secondText[1], ICE, DASHBOARD_BG, 3);
  textAt(12, 136, 2, ICE, dateText);
  textAt(207, 140, 1, MUTED, "JST");

  char degrees[12] = "--";
  char moisture[5] = "--";
  if (haveWeather) {
    snprintf(degrees, sizeof(degrees), "%.1f", temperature);
    snprintf(moisture, sizeof(moisture), "%d", humidity);
  }
  drawWeatherMeter(12, "OUTDOOR TEMP", degrees, "C", haveWeather ? (temperature + 10) / 50 : 0, LIME);
  drawWeatherMeter(123, "HUMIDITY", moisture, "%", haveWeather ? humidity / 100.0f : 0, BLUE);

  const char* status = connectionMessage;
  if (WiFi.status() == WL_CONNECTED) {
    status = clockReady ? "Getting weather..." : "Syncing time...";
    if (haveWeather) {
      bool stale = millis() - lastWeatherSuccess > 30UL * 60UL * 1000UL;
      status = (stale || !lastWeatherOk) ? "Cached weather / retrying" : "Wi-Fi OK";
    } else if (clockReady && lastWeatherAttempt != 0 && !lastWeatherOk) {
      status = "Weather failed / retrying";
    }
  }
  textAt(12, 218, 1, MUTED, status);
  char source[34];
  snprintf(source, sizeof(source), "Open-Meteo | Data %s", weatherTime);
  textAt(12, 230, 1, MUTED, source);
  lcd.drawRGBBitmap(0, 0, frame.getBuffer(), 240, 240);
}

// A row of overlapping discs gives the eyelids and mouth rounded tips.
void drawFaceArc(int x, int y, int halfWidth, int bend, int radius) {
  for (int dx = -halfWidth; dx <= halfWidth; ++dx) {
    float u = static_cast<float>(dx) / halfWidth;
    frame.fillCircle(x + dx, y + lroundf(bend * (1.0f - u * u)), radius, MINT);
  }
}

void drawEye(int centerX, int centerY, int height, float smile) {
  float closing = fminf(smile * 2.0f, 1.0f);
  int visible = 4 + lroundf((height - 4) * buddy.openness * (1.0f - closing));
  if (smile >= 0.5f) {
    float curve = (smile - 0.5f) * 2.0f;
    drawFaceArc(centerX, centerY + lroundf(4 * curve),
                26 - lroundf(5 * curve), -lroundf(11 * curve), 2 + lroundf(2 * curve));
    return;
  }
  int top = centerY - visible / 2;
  int radius = min(16, visible / 2);
  frame.fillRoundRect(centerX - 28, top, 56, visible, radius, MINT);
  if (visible > 14) {
    int pupilHeight = min(26, visible - 10);
    int px = centerX + lroundf(buddy.gazeX);
    int py = centerY + constrain(lroundf(buddy.gazeY),
                                -(visible - pupilHeight) / 2 + 3,
                                (visible - pupilHeight) / 2 - 3);
    frame.fillRoundRect(px - 8, py - pupilHeight / 2, 16, pupilHeight,
                        min(7, pupilHeight / 2), BACKGROUND);
    if (visible > 40) frame.fillCircle(px + 3, py - 6, 2, WHITE);
  }
}

void drawBuddyScreen(uint32_t now, bool full) {
  if (full) {
    frame.fillScreen(BACKGROUND);
    char clockText[6] = "--:--";
    time_t timestamp = time(nullptr);
    if (timestamp > 1700000000) {
      struct tm local;
      localtime_r(&timestamp, &local);
      strftime(clockText, sizeof(clockText), "%H:%M", &local);
    }
    textAt(12, 12, 3, WHITE, clockText);
    textAt(135, 19, 1, MUTED, "DESK BUDDY");
    frame.fillCircle(223, 23, 4,
                     WiFi.status() == WL_CONNECTED ? MINT : YELLOW);
    frame.drawFastHLine(12, 182, 216, 0x320A);
    if (haveWeather) {
      char summary[24];
      snprintf(summary, sizeof(summary), "%s  %.1f C", CITY_NAME, temperature);
      textAt(12, 190, 2, WHITE, summary);
      textAt(12, 213, 1, MINT, weatherName(weatherCode));
      bool stale = now - lastWeatherSuccess > 30UL * 60UL * 1000UL;
      textAt(180, 213, 1, YELLOW,
             (stale || !lastWeatherOk) ? "CACHED" : "");
    } else {
      textAt(12, 190, 2, MINT, "HELLO!");
      const char* status = WiFi.status() == WL_CONNECTED
          ? (weatherTask ? "Getting time / weather" : "Weather task unavailable")
          : connectionMessage;
      textAt(12, 213, 1, MUTED, status);
    }
    textAt(12, 231, 1, MUTED, "Weather: Open-Meteo.com");
  }

  // Transfer only these rows between once-per-second full refreshes.
  frame.fillRect(0, 48, 240, 128, BACKGROUND);
  uint32_t expression = (now - displayStarted) % 18000;
  float smile = 0;
  if (expression >= 12000 && expression < 15000) {
    uint32_t edge = min(expression - 12000U, 15000U - expression);
    float t = fminf(edge / 420.0f, 1.0f);
    smile = t * t * (3.0f - 2.0f * t);
  }
  bool curious = expression >= 15000;
  int bob = lroundf(2.0f * sinf(now * 0.002f));
  drawEye(73, 104 + bob, curious ? 56 : 66, smile);
  drawEye(167, 104 + bob, curious ? 78 : 66, smile);
  if (smile > 0.01f) {
    int cheekWidth = lroundf(18 * smile);
    if (cheekWidth >= 4) {
      int cheekHeight = min(7, cheekWidth);
      for (int x : {59, 181}) {
        frame.fillRoundRect(x - cheekWidth / 2, 122 + bob, cheekWidth, cheekHeight,
                            cheekHeight / 2, 0xFCD7);
      }
    }
    drawFaceArc(120, 159 + bob - lroundf(26 * smile),
                7 + lroundf(2 * smile), lroundf(5 * smile), 2);
  } else {
    frame.fillRoundRect(111, 157 + bob, 18, 5, 2, MINT);
  }
  if (full) {
    lcd.drawRGBBitmap(0, 0, frame.getBuffer(), 240, 240);
  } else {
    lcd.drawRGBBitmap(0, 48, frame.getBuffer() + 48 * 240, 240, 128);
  }
}

void setup() {
  Serial.begin(115200);
  SPI.begin(D2, -1, D10, D4);
  lcd.init(240, 240, SPI_MODE0);
  lcd.setSPISpeed(10000000);
  lcd.setRotation(DISPLAY_ROTATION);
  lcd.invertDisplay(DISPLAY_INVERT);
  frame.setTextWrap(false);

  // Red, green, and blue first help verify the display and its color order.
  for (uint16_t color : {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE}) {
    lcd.fillScreen(color);
    delay(500);
  }
  if (frame.getBuffer() == nullptr) {
    lcd.fillScreen(ST77XX_BLACK);
    lcd.setTextColor(ST77XX_WHITE);
    lcd.setCursor(8, 8);
    lcd.print("Screen buffer unavailable");
    return;
  }
  Preferences preferences;
  if (preferences.begin("deskbuddy", true)) {
    JsonDocument stored;
    if (!deserializeJson(stored, preferences.getString("wifi", "{}"))) {
      savedSsid = stored["ssid"] | "";
      savedPassword = stored["password"] | "";
    }
    preferences.end();
  }
  if (savedSsid.isEmpty() && strcmp(WIFI_SSID, "YOUR_WIFI_SSID") != 0) {
    savedSsid = WIFI_SSID;
    savedPassword = WIFI_PASSWORD;
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (savedSsid.isEmpty()) {
    connectionMessage = "Set Wi-Fi in browser";
  } else {
    WiFi.begin(savedSsid.c_str(), savedPassword.c_str());
  }
  lastWifiAttempt = millis();
  configTime(9 * 3600, 0, "ntp.nict.jp", "time.cloudflare.com", "pool.ntp.org");
  weatherResults = xQueueCreate(1, sizeof(WeatherResult));
  if (weatherResults != nullptr &&
      xTaskCreate(weatherWorker, "weather", 8192, nullptr, 1, &weatherTask) != pdPASS) {
    weatherTask = nullptr;
  }
  displayStarted = millis();
  buddy.begin(displayStarted, esp_random());
  drawDetailsScreen();
}

void loop() {
  readBrowserSettings();
  if (frame.getBuffer() == nullptr) {
    delay(100);
    return;
  }
  bool connected = WiFi.status() == WL_CONNECTED;
  bool justConnected = connected && !wasConnected;
  wasConnected = connected;
  uint32_t now = millis();
  WeatherResult result;
  if (weatherResults && xQueueReceive(weatherResults, &result, 0) == pdTRUE) {
    weatherBusy = false;
    lastWeatherOk = result.ok;
    if (result.ok) {
      temperature = result.degrees;
      humidity = result.humidity;
      weatherCode = result.code;
      memcpy(weatherTime, result.time, sizeof(weatherTime));
      haveWeather = true;
      lastWeatherSuccess = now;
      Serial.printf("Weather: %.1f C, %d%%, %s at %s JST\n",
                    temperature, humidity, weatherName(weatherCode), weatherTime);
    }
    forceRedraw = true;
  }
  if (!connected && !savedSsid.isEmpty() &&
      now - lastWifiAttempt >= WIFI_RETRY_MS) {
    connectionMessage = "Wi-Fi retry: check SSID";
    WiFi.reconnect();
    lastWifiAttempt = now;
  }
  uint32_t retryInterval = lastWeatherOk ? WEATHER_INTERVAL_MS : WEATHER_RETRY_MS;
  if (connected && weatherTask && !weatherBusy && time(nullptr) > 1700000000 &&
      (justConnected || lastWeatherAttempt == 0 ||
       now - lastWeatherAttempt >= retryInterval)) {
    lastWeatherAttempt = now;
    weatherBusy = true;
    xTaskNotifyGive(weatherTask);
  }
  now = millis();
  bool details = (now - displayStarted) % 32000 < 12000;
  if (details != showingDetails) {
    showingDetails = details;
    forceRedraw = true;
  }
  buddy.update(now);
  bool full = forceRedraw || now - lastFullDraw >= 1000;
  if (full || (!showingDetails && now - lastDraw >= 60)) {
    if (showingDetails) drawDetailsScreen();
    else drawBuddyScreen(now, full);
    lastDraw = now;
    if (full) lastFullDraw = now;
    forceRedraw = false;
  }
  delay(1);
}
