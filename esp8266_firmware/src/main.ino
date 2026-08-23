/*
 * ESP8266 Firmware for STM32 Communication
 *
 * This sketch runs on ESP8266 and provides NTP time, weather, and stock data
 * to an STM32 microcontroller via UART (115200 baud).
 *
 * Uses the STM32Comm library for serial communication protocol handling.
 */

#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <WiFiUdp.h>
#include <NTPClient.h>
#include <ArduinoJson.h>
#include <EEPROM.h>
#include <STM32Comm.h>

// ============================================================================
// CONFIGURATION
// ============================================================================

const char* DEFAULT_WIFI_SSID = "YourWiFiSSID";
const char* DEFAULT_WIFI_PASSWORD = "YourWiFiPassword";

// Weather API (OpenWeatherMap) - defaults, can be overridden via serial
#define MAX_WEATHER_API_KEY_LEN 64
#define MAX_WEATHER_CITY_LEN 64
#define MAX_WEATHER_COUNTRY_LEN 8
char weatherApiKey[MAX_WEATHER_API_KEY_LEN + 1] = "your_api_key_here";
char weatherCity[MAX_WEATHER_CITY_LEN + 1] = "San Francisco";
char weatherCountry[MAX_WEATHER_COUNTRY_LEN + 1] = "US";

// Stock API (Alpha Vantage)
const char* STOCK_API_KEY = "your_api_key_here";

// NTP Configuration
const long UTC_OFFSET_SEC = 0;  // Return UTC, STM32 handles timezone conversion
const int NTP_UPDATE_INTERVAL = 60000;

// ============================================================================
// CREDENTIALS STORAGE
// ============================================================================

#define EEPROM_SIZE 4096
#define EEPROM_MAGIC 0xAA55
#define MAX_SSID_LEN 32
#define MAX_PASS_LEN 64

struct WiFiCredentials {
  uint16_t magic;
  char ssid[MAX_SSID_LEN + 1];
  char password[MAX_PASS_LEN + 1];
  uint8_t checksum;
};

WiFiCredentials wifiCreds;

// ============================================================================
// GLOBALS
// ============================================================================

STM32Comm comm;
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", UTC_OFFSET_SEC, NTP_UPDATE_INTERVAL);

// WiFi state machine
enum AppWiFiState { WIFI_IDLE, WIFI_CONNECTING, WIFI_CONNECTED };
AppWiFiState wifiState = WIFI_IDLE;
unsigned long wifiConnectStartTime = 0;
const unsigned long WIFI_CONNECT_TIMEOUT = 10000;
const unsigned long WIFI_CHECK_INTERVAL = 100;
unsigned long lastWifiCheck = 0;

// Cache for API responses
struct {
  unsigned long lastWeatherUpdate = 0;
  String weatherData = "";
  unsigned long lastStockUpdate = 0;
  String stockSymbol = "";
  String stockData = "";
} cache;

const unsigned long WEATHER_CACHE_TIME = 900000;  // 15 minutes
const unsigned long STOCK_CACHE_TIME = 60000;     // 1 minute

// ============================================================================
// WIFI CREDENTIALS (EEPROM)
// ============================================================================

uint8_t calculateChecksum(const WiFiCredentials& creds) {
  uint8_t sum = 0;
  const uint8_t* data = (const uint8_t*)&creds;
  for (size_t i = 0; i < sizeof(WiFiCredentials) - 1; i++) {
    sum += data[i];
  }
  return sum;
}

bool loadWiFiCredentials() {
  EEPROM.get(0, wifiCreds);
  if (wifiCreds.magic != EEPROM_MAGIC) return false;
  if (calculateChecksum(wifiCreds) != wifiCreds.checksum) return false;
  return true;
}

void saveWiFiCredentials(const char* ssid, const char* password) {
  wifiCreds.magic = EEPROM_MAGIC;
  strncpy(wifiCreds.ssid, ssid, MAX_SSID_LEN);
  wifiCreds.ssid[MAX_SSID_LEN] = '\0';
  strncpy(wifiCreds.password, password, MAX_PASS_LEN);
  wifiCreds.password[MAX_PASS_LEN] = '\0';
  wifiCreds.checksum = calculateChecksum(wifiCreds);
  EEPROM.put(0, wifiCreds);
  EEPROM.commit();
}

// ============================================================================
// WIFI CONNECTION (NON-BLOCKING)
// ============================================================================

void startWiFiConnect() {
  if (wifiState == WIFI_CONNECTING) return;

  comm.debugf("Starting WiFi connection to: %s", wifiCreds.ssid);
  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiCreds.ssid, wifiCreds.password);

  wifiState = WIFI_CONNECTING;
  wifiConnectStartTime = millis();
  lastWifiCheck = millis();
}

void handleAppWiFiState() {
  unsigned long now = millis();

  switch (wifiState) {
    case WIFI_IDLE:
      if (WiFi.status() != WL_CONNECTED) {
        startWiFiConnect();
      }
      break;

    case WIFI_CONNECTING:
      if (now - lastWifiCheck >= WIFI_CHECK_INTERVAL) {
        lastWifiCheck = now;
        if (WiFi.status() == WL_CONNECTED) {
          wifiState = WIFI_CONNECTED;
          comm.debugf("WiFi connected, IP: %s", WiFi.localIP().toString().c_str());
        } else if (now - wifiConnectStartTime >= WIFI_CONNECT_TIMEOUT) {
          wifiState = WIFI_IDLE;
          comm.debug("WiFi connection timeout");
          comm.sendError("WIFI_CONNECT_FAILED");
        }
      }
      break;

    case WIFI_CONNECTED:
      if (WiFi.status() != WL_CONNECTED) {
        comm.debug("WiFi connection lost");
        wifiState = WIFI_IDLE;
      }
      break;
  }
}

// ============================================================================
// COMMAND HANDLERS
// ============================================================================

void handleWifiCommand(const char* params) {
  // Parse SSID,PASSWORD
  char ssid[MAX_SSID_LEN + 1];
  char password[MAX_PASS_LEN + 1];

  int nextPos = stm32comm_parseParam(params, ssid, sizeof(ssid), 0);
  if (nextPos < 0) {
    comm.sendError("INVALID_WIFI_FORMAT");
    return;
  }
  stm32comm_parseParam(params, password, sizeof(password), nextPos);

  if (strlen(ssid) == 0 || strlen(ssid) > MAX_SSID_LEN || strlen(password) > MAX_PASS_LEN) {
    comm.sendError("INVALID_WIFI_PARAMS");
    return;
  }

  // Save and reconnect
  saveWiFiCredentials(ssid, password);
  strncpy(wifiCreds.ssid, ssid, MAX_SSID_LEN);
  strncpy(wifiCreds.password, password, MAX_PASS_LEN);

  WiFi.disconnect();
  wifiState = WIFI_IDLE;
  startWiFiConnect();

  comm.sendOK();
}

void handleStatusCommand(const char* params) {
  (void)params;

  if (WiFi.status() == WL_CONNECTED) {
    comm.sendf("STATUS:CONNECTED,%s,%d", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else if (wifiState == WIFI_CONNECTING) {
    comm.send("STATUS:CONNECTING");
  } else {
    comm.send("STATUS:DISCONNECTED");
  }
}

void handleTimeCommand(const char* params) {
  (void)params;
  if (!timeClient.isTimeSet()) {
    timeClient.forceUpdate();
  }

  if (!timeClient.isTimeSet()) {
    comm.sendError("NTP_FAILED");
    return;
  }

  unsigned long epochTime = timeClient.getEpochTime();
  time_t rawTime = epochTime;
  struct tm* timeInfo = gmtime(&rawTime);

  comm.sendf("TIME:%04d-%02d-%02dT%02d:%02d:%02dZ",
             timeInfo->tm_year + 1900, timeInfo->tm_mon + 1, timeInfo->tm_mday,
             timeInfo->tm_hour, timeInfo->tm_min, timeInfo->tm_sec);
}

void handleWeatherCommand(const char* params) {
  (void)params;

  // Check cache
  unsigned long now = millis();
  if (cache.weatherData.length() > 0 &&
      (now - cache.lastWeatherUpdate) < WEATHER_CACHE_TIME) {
    comm.send(cache.weatherData.c_str());
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    comm.sendError("NO_WIFI");
    return;
  }

  // Check if weather API key is configured
  if (strlen(weatherApiKey) == 0 || strcmp(weatherApiKey, "your_api_key_here") == 0) {
    comm.sendError("WEATHER_API_KEY_NOT_SET");
    return;
  }

  // Use forecast API to get precipitation probability (pop)
  String url = "http://api.openweathermap.org/data/2.5/forecast?q=";
  url += weatherCity;
  url += ",";
  url += weatherCountry;
  url += "&appid=";
  url += weatherApiKey;
  url += "&units=metric&cnt=1";  // Only get first forecast period

  WiFiClient client;
  HTTPClient http;
  http.begin(client, url);
  int httpCode = http.GET();

  if (httpCode != 200) {
    http.end();
    comm.sendf("ERROR:HTTP_%d", httpCode);
    return;
  }

  String payload = http.getString();
  http.end();

  // Forecast API response is larger than current weather API
  StaticJsonDocument<2048> doc;
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    comm.debugf("JSON parse error: %s", err.c_str());
    comm.sendError("JSON_PARSE");
    return;
  }

  // Forecast API returns data in list[0] for first period
  JsonObject forecast = doc["list"][0];
  float temp_c = forecast["main"]["temp"];
  int temp_f = (int)(temp_c * 9.0 / 5.0 + 32.0);
  const char* condition = forecast["weather"][0]["main"];
  int humidity = forecast["main"]["humidity"];

  // pop is probability of precipitation (0.0 to 1.0)
  float pop = forecast["pop"] | 0.0;
  int precip_chance = (int)(pop * 100);

  String response = "WEATHER:";
  response += String(temp_f) + "," + String((int)temp_c) + "," + String(condition) + "," + String(humidity) + "," + String(precip_chance);

  cache.weatherData = response;
  cache.lastWeatherUpdate = now;

  comm.send(response.c_str());
}

void handleStockCommand(const char* params) {
  String symbol = String(params);
  symbol.trim();
  symbol.toUpperCase();

  unsigned long now = millis();
  if (symbol == cache.stockSymbol && cache.stockData.length() > 0 &&
      (now - cache.lastStockUpdate) < STOCK_CACHE_TIME) {
    comm.send(cache.stockData.c_str());
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    comm.sendError("NO_WIFI");
    return;
  }

  String url = "http://www.alphavantage.co/query?function=GLOBAL_QUOTE&symbol=";
  url += symbol;
  url += "&apikey=";
  url += STOCK_API_KEY;

  WiFiClient client;
  HTTPClient http;
  http.begin(client, url);
  int httpCode = http.GET();

  if (httpCode != 200) {
    http.end();
    comm.sendf("ERROR:HTTP_%d", httpCode);
    return;
  }

  String payload = http.getString();
  http.end();

  StaticJsonDocument<1024> doc;
  if (deserializeJson(doc, payload)) {
    comm.sendError("JSON_PARSE");
    return;
  }

  const char* priceStr = doc["Global Quote"]["05. price"];
  if (!priceStr) {
    comm.sendError("INVALID_SYMBOL");
    return;
  }

  float price = atof(priceStr);
  String response = "STOCK:" + symbol + ":" + String(price, 2);

  cache.stockSymbol = symbol;
  cache.stockData = response;
  cache.lastStockUpdate = now;

  comm.send(response.c_str());
}

void handleSetWeatherApiKeyCommand(const char* params) {
  if (strlen(params) == 0 || strlen(params) > MAX_WEATHER_API_KEY_LEN) {
    comm.sendError("INVALID_WEATHER_API_KEY");
    return;
  }
  strncpy(weatherApiKey, params, MAX_WEATHER_API_KEY_LEN);
  weatherApiKey[MAX_WEATHER_API_KEY_LEN] = '\0';
  // Clear weather cache when API key changes
  cache.weatherData = "";
  cache.lastWeatherUpdate = 0;
  comm.debugf("Weather API key set, len: %d", strlen(weatherApiKey));
  comm.sendOK();
}

void handleSetWeatherLocationCommand(const char* params) {
  // Parse city,country
  char city[MAX_WEATHER_CITY_LEN + 1];
  char country[MAX_WEATHER_COUNTRY_LEN + 1];

  int nextPos = stm32comm_parseParam(params, city, sizeof(city), 0);
  if (nextPos < 0) {
    comm.sendError("INVALID_WEATHER_LOCATION_FORMAT");
    return;
  }
  stm32comm_parseParam(params, country, sizeof(country), nextPos);

  if (strlen(city) == 0 || strlen(city) > MAX_WEATHER_CITY_LEN ||
      strlen(country) == 0 || strlen(country) > MAX_WEATHER_COUNTRY_LEN) {
    comm.sendError("INVALID_WEATHER_LOCATION_PARAMS");
    return;
  }

  strncpy(weatherCity, city, MAX_WEATHER_CITY_LEN);
  weatherCity[MAX_WEATHER_CITY_LEN] = '\0';
  strncpy(weatherCountry, country, MAX_WEATHER_COUNTRY_LEN);
  weatherCountry[MAX_WEATHER_COUNTRY_LEN] = '\0';

  // Clear weather cache when location changes
  cache.weatherData = "";
  cache.lastWeatherUpdate = 0;

  comm.debugf("Weather location set: %s, %s", weatherCity, weatherCountry);
  comm.sendOK();
}

// ============================================================================
// SETUP
// ============================================================================

void setup() {
  // Set large RX buffer before Serial.begin()
  Serial.setRxBufferSize(2048);
  Serial.begin(115200);
  Serial1.begin(115200);
  Serial.setTimeout(100);

  delay(100);

  // Initialize communication library
  comm.begin(Serial);
  comm.setDebugStream(Serial1);

  // Register command handlers
  comm.onCommand("WIFI", handleWifiCommand);
  comm.onCommand("STATUS", handleStatusCommand);
  comm.onCommand("TIME", handleTimeCommand);
  comm.onCommand("WEATHER", handleWeatherCommand);
  comm.onCommand("STOCK", handleStockCommand);
  comm.onCommand("SET_WEATHER_API_KEY", handleSetWeatherApiKeyCommand);
  comm.onCommand("SET_WEATHER_LOCATION", handleSetWeatherLocationCommand);

  // Initialize EEPROM and credentials
  EEPROM.begin(EEPROM_SIZE);

  if (!loadWiFiCredentials()) {
    strncpy(wifiCreds.ssid, DEFAULT_WIFI_SSID, MAX_SSID_LEN);
    strncpy(wifiCreds.password, DEFAULT_WIFI_PASSWORD, MAX_PASS_LEN);
  }

  // Start WiFi and NTP
  startWiFiConnect();
  timeClient.begin();

  comm.sendError("READY");  // Signal ready to STM32
}

// ============================================================================
// MAIN LOOP
// ============================================================================

void loop() {
  // Handle WiFi state machine
  handleAppWiFiState();

  // Process incoming commands
  comm.process();

  // Keep NTP updated when connected
  if (wifiState == WIFI_CONNECTED) {
    timeClient.update();
  }

  yield();
}
