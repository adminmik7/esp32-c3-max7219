/*
 * ESP32-C3 MAX7219 LED Matrix Clock
 * Based on ESPTimeCast by M-Factory
 * 
 * Hardware: ESP32-C3 SuperMini + 4x MAX7219 8x32 LED Matrix modules
 * Pins: CLK=GPIO4, CS=GPIO10, DIN=GPIO6
 */

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <SPI.h>
#include <DNSServer.h>
#include <time.h>
#include <sntp.h>
#include <Preferences.h>

// ============================
// Pin definitions for ESP32-C3 SuperMini
// ============================
#define CLK_PIN 4
#define CS_PIN 10
#define DATA_PIN 6

#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES 4

#define AP_SSID "ESP32-MatrixClock"
#define AP_PASSWORD "12345678"
#define DEFAULT_HOSTNAME "matrix-clock"

// ============================
// Global objects
// ============================
MD_Parola P = MD_Parola(HARDWARE_TYPE, DATA_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);
AsyncWebServer server(80);
DNSServer dnsServer;
Preferences prefs;

// ============================
// Configuration
// ============================
char ssid[32] = "";
char password[64] = "";
char openWeatherApiKey[64] = "";
char openWeatherCity[64] = "";
char weatherUnits[16] = "metric";
char timeZoneStr[64] = "";
unsigned long clockDuration = 10000;
unsigned long weatherDuration = 5000;
int brightness = 8;
bool flipDisplay = false;
bool twelveHour = false;
bool showDate = false;
bool showHumidity = false;
bool showWeatherDesc = false;
char ntpServer1[64] = "pool.ntp.org";
char ntpServer2[64] = "time.nist.gov";

// Display state
int displayMode = 0; // 0=Clock, 1=Date, 2=Weather, 3=WeatherDesc
unsigned long lastSwitchTime = 0;
bool showingIP = false;
String pendingIP = "";
const int IP_SCROLL_SPEED = 85;

// Weather data
int currentTemp = -100;
int humidityVal = -100;
char weatherDesc[64] = "";
bool weatherFetched = false;
unsigned long lastWeatherFetch = 0;
const unsigned long WEATHER_INTERVAL = 900000UL; // 15 minutes

// NTP state
bool ntpSynced = false;
unsigned long lastNtpCheck = 0;
const unsigned long NTP_CHECK_INTERVAL = 3600000UL; // 1 hour

// Dimming
int brightnessVal = 8;
bool dimEnabled = false;
int dimStartHour = 22;
int dimEndHour = 7;
int dimBrightness = 2;

// ============================
// Forward declarations
// ============================
void connectWiFi();
void setupAP();
void loadConfig();
void saveConfig();
void setupTime();
void fetchWeather();
void displayClock();
void displayDate();
void displayWeather();
void displayWeatherDescription();
void showIP();

// ============================
// Setup
// ============================
void setup() {
  Serial.begin(115200);
  Serial.println("\n[BOOT] ESP32-C3 Matrix Clock");

  // Initialize LittleFS
  if (!LittleFS.begin(true)) {
    Serial.println("[FS] LittleFS mount failed, creating...");
    LittleFS.mkdir("/");
  }

  // Load config from preferences or file
  prefs.begin("clock", false);
  
  prefs.getString("ssid", ssid, sizeof(ssid));
  prefs.getString("password", password, sizeof(password));
  prefs.getString("openWeatherApiKey", openWeatherApiKey, sizeof(openWeatherApiKey));
  prefs.getString("openWeatherCity", openWeatherCity, sizeof(openWeatherCity));
  prefs.getString("weatherUnits", weatherUnits, sizeof(weatherUnits));
  prefs.getString("timeZone", timeZoneStr, sizeof(timeZoneStr));
  clockDuration = prefs.getUInt("clockDuration", 10000);
  weatherDuration = prefs.getUInt("weatherDuration", 5000);
  brightnessVal = prefs.getInt("brightness", 8);
  flipDisplay = prefs.getBool("flipDisplay", false);
  twelveHour = prefs.getBool("twelveHour", false);
  showDate = prefs.getBool("showDate", false);
  showHumidity = prefs.getBool("showHumidity", false);
  showWeatherDesc = prefs.getBool("showWeatherDesc", false);
  prefs.getString("ntpServer1", ntpServer1, sizeof(ntpServer1));
  prefs.getString("ntpServer2", ntpServer2, sizeof(ntpServer2));
  dimEnabled = prefs.getBool("dimEnabled", false);
  dimStartHour = prefs.getInt("dimStartHour", 22);
  dimEndHour = prefs.getInt("dimEndHour", 7);
  dimBrightness = prefs.getInt("dimBrightness", 2);

  // Set global brightness reference
  brightness = brightnessVal;

  // Initialize display
  P.begin();
  P.setIntensity(0); // Start with intensity 0, will update after config
  P.displayClear();

  Serial.printf("[CONFIG] SSID='%s', City='%s'\n", ssid, openWeatherCity);

  // Connect WiFi or start AP
  if (strlen(ssid) > 0 && strlen(password) > 0) {
    connectWiFi();
  } else {
    setupAP();
  }

  // Setup web server
  setupWebServer();

  // Setup time (if not in AP mode)
  if (!isAPMode()) {
    setupTime();
    
    // Fetch weather if configured
    if (strlen(openWeatherApiKey) > 0 && strlen(openWeatherCity) > 0) {
      fetchWeather();
    }
  }

  P.setIntensity(brightness);
}

// ============================
// Main loop
// ============================
void loop() {
  // Handle DNS server
  dnsServer.processNextRequest();

  // Handle WiFi reconnection
  if (WiFi.status() != WL_CONNECTED && !isAPMode()) {
    Serial.println("[WIFI] Lost connection, reconnecting...");
    WiFi.disconnect();
    delay(100);
    WiFi.begin(ssid, password);
    
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
      delay(100);
      Serial.print(".");
    }
    
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("\n[WIFI] Reconnected!");
      setupTime();
      if (strlen(openWeatherApiKey) > 0 && strlen(openWeatherCity) > 0) {
        fetchWeather();
      }
    } else {
      Serial.println("\n[WIFI] Reconnect failed, starting AP");
      setupAP();
    }
  }

  // Auto dimming
  if (dimEnabled && !isAPMode()) {
    time_t now = time(nullptr);
    struct tm *lt = localtime(&now);
    int curMin = lt->tm_hour * 60 + lt->tm_min;
    int startMin = dimStartHour * 60;
    int endMin = dimEndHour * 60;
    
    bool isDimTime;
    if (dimStartHour > dimEndHour) {
      // Crosses midnight
      isDimTime = (curMin >= startMin || curMin < endMin);
    } else {
      isDimTime = (curMin >= startMin && curMin < endMin);
    }
    
    if (isDimTime) {
      if (brightness != dimBrightness) {
        brightness = dimBrightness;
        P.setIntensity(brightness);
        Serial.printf("[DIM] Dimming ON, brightness=%d\n", brightness);
      }
    } else {
      if (brightness != brightnessVal) {
        brightness = brightnessVal;
        P.setIntensity(brightness);
        Serial.printf("[DIM] Dimming OFF, brightness=%d\n", brightness);
      }
    }
  }

  // Weather fetch interval
  if (!isAPMode() && strlen(openWeatherApiKey) > 0 && 
      millis() - lastWeatherFetch > WEATHER_INTERVAL) {
    fetchWeather();
  }

  // NTP sync check
  if (!isAPMode() && millis() - lastNtpCheck > NTP_CHECK_INTERVAL) {
    setupTime();
    lastNtpCheck = millis();
  }

  // Display rotation (only when not showing IP and no custom message)
  if (!showingIP && !isAPMode()) {
    unsigned long now = millis();
    
    switch (displayMode) {
      case 0: // Clock
        displayClock();
        if (now - lastSwitchTime > clockDuration) {
          displayMode = showDate ? 1 : 2;
          lastSwitchTime = now;
        }
        break;
        
      case 1: // Date
        displayDate();
        if (now - lastSwitchTime > clockDuration / 2) {
          displayMode = 2;
          lastSwitchTime = now;
        }
        break;
        
      case 2: // Weather
        displayWeather();
        if (now - lastSwitchTime > weatherDuration) {
          displayMode = showWeatherDesc ? 3 : 0;
          lastSwitchTime = now;
        }
        break;
        
      case 3: // Weather description
        displayWeatherDescription();
        if (now - lastSwitchTime > 5000) {
          displayMode = 0;
          lastSwitchTime = now;
        }
        break;
    }
  }

  delay(1);
}

// ============================
// WiFi functions
// ============================
bool isAPMode() {
  return (WiFi.getMode() & WIFI_AP) != 0 && WiFi.status() != WL_CONNECTED;
}

void connectWiFi() {
  Serial.print("[WIFI] Connecting to ");
  Serial.println(ssid);
  
  WiFi.begin(ssid, password);
  
  unsigned long start = millis();
  int dots = 0;
  
  while (WiFi.status() != WL_CONNECTED && millis() - start < 30000) {
    delay(100);
    Serial.print(".");
    dots++;
    if (dots > 29) { // ~3 seconds per line
      Serial.println();
      dots = 0;
    }
  }
  
  Serial.println();
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[WIFI] Connected! IP: %s\n", WiFi.localIP().toString().c_str());
    
    // Show IP on display briefly
    pendingIP = WiFi.localIP().toString();
    for (int i = 0; i < pendingIP.length(); i++) {
      if (pendingIP[i] == '.') pendingIP[i] = '.'; // Keep dots as-is or customize
    }
    
    P.displayClear();
    P.setTextAlignment(PA_CENTER);
    P.print(pendingIP.c_str());
    delay(3000);
    P.displayClear();
    
    displayMode = 0;
    lastSwitchTime = millis();
  } else {
    Serial.println("[WIFI] Connection failed, starting AP");
    setupAP();
  }
}

void setupAP() {
  Serial.println("[AP] Starting Access Point...");
  
  WiFi.mode(WIFI_AP);
  WiFi.disconnect(false);
  delay(100);
  
  IPAddress apIP(192, 168, 4, 1);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  
  dnsServer.start(53, "*", apIP);
  
  Serial.printf("[AP] AP started! IP: %s\n", WiFi.softAPIP().toString().c_str());
  
  // Show SSID on display
  P.displayClear();
  P.setTextAlignment(PA_CENTER);
  P.print("Connect to:");
  delay(2000);
  P.print(AP_SSID);
  delay(3000);
  P.print("Pass: " AP_PASSWORD);
  delay(3000);
  P.displayClear();
  
  displayMode = 0;
  lastSwitchTime = millis();
}

// ============================
// Time / NTP functions
// ============================
void setupTime() {
  if (strlen(timeZoneStr) == 0) {
    strcpy(timeZoneStr, "UTC");
  }
  
  configTzTime(timeZoneStr, ntpServer1, ntpServer2);
  
  // Wait for sync (non-blocking, max 5 seconds)
  unsigned long start = millis();
  int attempts = 0;
  while (!ntpSynced && millis() - start < 5000 && attempts < 50) {
    delay(100);
    time_t t = time(nullptr);
    if (t > 1700000000UL) { // Reasonable timestamp after Jan 2024
      ntpSynced = true;
      Serial.println("[TIME] NTP synced!");
    }
    attempts++;
  }
  
  if (!ntpSynced) {
    Serial.println("[TIME] NTP sync timeout");
  }
}

// ============================
// Weather functions
// ============================
void fetchWeather() {
  if (strlen(openWeatherApiKey) == 0 || strlen(openWeatherCity) == 0) return;
  
  String url = "http://api.openweathermap.org/data/2.5/weather?q=";
  url += openWeatherCity;
  url += "&appid=";
  url += openWeatherApiKey;
  url += "&units=";
  url += weatherUnits;
  
  HTTPClient http;
  http.begin(url);
  int httpResponse = http.GET();
  
  if (httpResponse == 200) {
    String payload = http.getString();
    DynamicJsonDocument doc(1024);
    DeserializationError err = deserializeJson(doc, payload);
    
    if (!err) {
      currentTemp = doc["main"]["temp"] | -100;
      humidityVal = doc["main"]["humidity"] | -100;
      
      // Get weather description from first item in array
      JsonArray weatherArr = doc["weather"];
      if (weatherArr.size() > 0) {
        String desc = weatherArr[0]["description"].as<String>();
        int len = min((int)desc.length(), 63);
        for (int i = 0; i < len; i++) {
          // Convert to uppercase and filter
          char c = desc[i];
          if (c >= 'a' && c <= 'z') c -= 32;
          weatherDesc[i] = c;
        }
        weatherDesc[len] = '\0';
      } else {
        strcpy(weatherDesc, "N/A");
      }
      
      weatherFetched = true;
      Serial.printf("[WEATHER] Temp: %d°C, Humidity: %d%%, Desc: %s\n", 
                    currentTemp, humidityVal, weatherDesc);
    } else {
      Serial.println("[WEATHER] JSON parse error");
    }
  } else {
    Serial.printf("[WEATHER] HTTP error: %d\n", httpResponse);
  }
  
  http.end();
  lastWeatherFetch = millis();
}

// ============================
// Display functions
// ============================
void displayClock() {
  time_t now = time(nullptr);
  struct tm *lt = localtime(&now);
  
  P.displayClear();
  
  if (!ntpSynced) {
    P.setTextAlignment(PA_CENTER);
    P.print("NTP SYNCING...");
    return;
  }
  
  char buf[16];
  
  if (twelveHour) {
    int hours = lt->tm_hour % 12;
    if (hours == 0) hours = 12;
    snprintf(buf, sizeof(buf), "%d:%02d", hours, lt->tm_min);
  } else {
    snprintf(buf, sizeof(buf), "%02d:%02d", lt->tm_hour, lt->tm_min);
  }
  
  // Blinking colon effect
  if ((millis() / 1000) % 2 == 0 && strlen(buf) >= 6) {
    buf[5] = ' ';
  }
  
  P.setTextAlignment(PA_CENTER);
  P.print(buf);
}

void displayDate() {
  time_t now = time(nullptr);
  struct tm *lt = localtime(&now);
  
  P.displayClear();
  P.setTextAlignment(PA_CENTER);
  
  char buf[20];
  snprintf(buf, sizeof(buf), "%02d/%02d/%04d", 
           lt->tm_mday, lt->tm_mon + 1, lt->tm_year + 1900);
  P.print(buf);
}

void displayWeather() {
  P.displayClear();
  
  if (!weatherFetched || currentTemp < -50) {
    P.setTextAlignment(PA_CENTER);
    P.print("NO DATA");
    return;
  }
  
  char buf[24];
  
  if (showHumidity && humidityVal >= 0) {
    snprintf(buf, sizeof(buf), "%dC %d%%", currentTemp, humidityVal);
  } else {
    snprintf(buf, sizeof(buf), "%dC", currentTemp);
  }
  
  P.setTextAlignment(PA_CENTER);
  P.print(buf);
}

void displayWeatherDescription() {
  P.displayClear();
  
  if (!weatherFetched || weatherDesc[0] == '\0') return;
  
  // Scroll the description
  textEffect_t scrollDir = PA_SCROLL_LEFT;
  if (flipDisplay) scrollDir = PA_SCROLL_RIGHT;
  
  P.displayScroll(weatherDesc, PA_CENTER, scrollDir, 100);
}

// ============================
// Web Server
// ============================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<title>Matrix Clock Config</title>
<style>
* { margin: 0; padding: 0; box-sizing: border-box; }
body { font-family: 'Segoe UI', Arial, sans-serif; background: #1a1a2e; color: #eee; min-height: 100vh; display: flex; justify-content: center; align-items: flex-start; padding: 40px 20px; }
.container { max-width: 500px; width: 100%; background: #16213e; border-radius: 16px; padding: 32px; box-shadow: 0 8px 32px rgba(0,0,0,0.4); }
h1 { text-align: center; margin-bottom: 8px; color: #e94560; font-size: 1.6em; }
.subtitle { text-align: center; color: #888; margin-bottom: 24px; font-size: 0.9em; }
.section { background: #0f3460; border-radius: 10px; padding: 20px; margin-bottom: 16px; }
.section h2 { color: #e94560; margin-bottom: 16px; font-size: 1.1em; }
label { display: block; margin-bottom: 4px; color: #aaa; font-size: 0.85em; }
input, select { width: 100%; padding: 10px; border: 1px solid #333; border-radius: 6px; background: #1a1a2e; color: #eee; font-size: 0.95em; margin-bottom: 12px; }
input:focus, select:focus { outline: none; border-color: #e94560; }
.checkbox-row { display: flex; align-items: center; justify-content: space-between; padding: 8px 0; }
.checkbox-row label { margin: 0; cursor: pointer; }
.toggle { position: relative; width: 44px; height: 24px; }
.toggle input { opacity: 0; width: 0; height: 0; }
.slider { position: absolute; cursor: pointer; top: 0; left: 0; right: 0; bottom: 0; background: #333; border-radius: 24px; transition: 0.3s; }
.slider:before { content: ""; position: absolute; height: 18px; width: 18px; left: 3px; bottom: 3px; background: white; border-radius: 50%; transition: 0.3s; }
input:checked + .slider { background: #e94560; }
input:checked + .slider:before { transform: translateX(20px); }
button { width: 100%; padding: 14px; border: none; border-radius: 8px; font-size: 1em; font-weight: bold; cursor: pointer; margin-top: 8px; }
.save-btn { background: #e94560; color: white; }
.save-btn:hover { background: #c73a52; }
.restart-btn { background: #333; color: #aaa; margin-top: 12px; }
.restart-btn:hover { background: #444; }
.status { text-align: center; padding: 8px; border-radius: 6px; margin-bottom: 16px; font-size: 0.9em; display: none; }
.status.success { display: block; background: #2d6a4f; color: #fff; }
.status.error { display: block; background: #9b2226; color: #fff; }
</style>
</head>
<body>
<div class="container">
  <h1>MATRIX CLOCK</h1>
  <p class="subtitle">ESP32-C3 Configuration</p>
  
  <div id="status" class="status"></div>

  <div class="section">
    <h2>WiFi</h2>
    <label>SSID</label>
    <input type="text" id="ssid" placeholder="Your WiFi network">
    <label>Password</label>
    <input type="password" id="password" placeholder="WiFi password">
  </div>

  <div class="section">
    <h2>Clock Settings</h2>
    <div class="checkbox-row">
      <label for="twelveHour">12-hour format</label>
      <label class="toggle"><input type="checkbox" id="twelveHour"><span class="slider"></span></label>
    </div>
    <div class="checkbox-row">
      <label for="showDate">Show date</label>
      <label class="toggle"><input type="checkbox" id="showDate"><span class="slider"></span></label>
    </div>
  </div>

  <div class="section">
    <h2>Weather (OpenWeatherMap)</h2>
    <label>API Key</label>
    <input type="text" id="openWeatherApiKey" placeholder="Your API key">
    <label>City</label>
    <input type="text" id="openWeatherCity" placeholder="e.g. Tokyo">
    <label>Units</label>
    <select id="weatherUnits">
      <option value="metric">Celsius (°C)</option>
      <option value="imperial">Fahrenheit (°F)</option>
    </select>
  </div>

  <div class="section">
    <h2>Display</h2>
    <label>Brightness: <span id="brightVal">8</span></label>
    <input type="range" id="brightness" min="0" max="15" value="8" style="width:100%;margin-bottom:12px;">
    <div class="checkbox-row">
      <label for="flipDisplay">Flip display 180°</label>
      <label class="toggle"><input type="checkbox" id="flipDisplay"><span class="slider"></span></label>
    </div>
    <div class="checkbox-row">
      <label for="showHumidity">Show humidity</label>
      <label class="toggle"><input type="checkbox" id="showHumidity"><span class="slider"></span></label>
    </div>
    <div class="checkbox-row">
      <label for="showWeatherDesc">Show weather description</label>
      <label class="toggle"><input type="checkbox" id="showWeatherDesc"><span class="slider"></span></label>
    </div>
  </div>

  <div class="section">
    <h2>Auto Dimming</h2>
    <div class="checkbox-row">
      <label for="dimEnabled">Enable dimming</label>
      <label class="toggle"><input type="checkbox" id="dimEnabled"><span class="slider"></span></label>
    </div>
    <label>Start Hour (24h):</label>
    <select id="dimStartHour">
      <option value="0">00</option><option value="1">01</option><option value="2">02</option>
      <option value="3">03</option><option value="4">04</option><option value="5">05</option>
      <option value="6">06</option><option value="7" selected>07</option><option value="8">08</option>
      <option value="9">09</option><option value="10">10</option><option value="11">11</option>
      <option value="12">12</option><option value="13">13</option><option value="14">14</option>
      <option value="15">15</option><option value="16">16</option><option value="17">17</option>
      <option value="18" selected>18</option><option value="19">19</option><option value="20">20</option>
      <option value="21">21</option><option value="22">22</option><option value="23">23</option>
    </select>
    <label>Brightness at night:</label>
    <input type="range" id="dimBrightness" min="0" max="15" value="2" style="width:100%;margin-bottom:12px;">
  </div>

  <button class="save-btn" onclick="saveSettings()">SAVE SETTINGS</button>
  <button class="restart-btn" onclick="restartDevice()">RESTART DEVICE</button>
</div>

<script>
// Load current settings on page load
fetch('/config.json')
  .then(r => r.json())
  .then(data => {
    document.getElementById('ssid').value = data.ssid || '';
    document.getElementById('password').value = data.password || '';
    document.getElementById('openWeatherApiKey').value = data.openWeatherApiKey || '';
    document.getElementById('openWeatherCity').value = data.openWeatherCity || '';
    document.getElementById('weatherUnits').value = data.weatherUnits || 'metric';
    document.getElementById('twelveHour').checked = data.twelveHour || false;
    document.getElementById('showDate').checked = data.showDate || false;
    document.getElementById('brightness').value = data.brightness || 8;
    document.getElementById('brightVal').textContent = data.brightness || 8;
    document.getElementById('flipDisplay').checked = data.flipDisplay || false;
    document.getElementById('showHumidity').checked = data.showHumidity || false;
    document.getElementById('showWeatherDesc').checked = data.showWeatherDesc || false;
    document.getElementById('dimEnabled').checked = data.dimEnabled || false;
    document.getElementById('dimStartHour').value = data.dimStartHour ?? 22;
    document.getElementById('dimBrightness').value = data.dimBrightness ?? 2;
  })
  .catch(e => console.error('Load config error:', e));

document.getElementById('brightness').addEventListener('input', function() {
  document.getElementById('brightVal').textContent = this.value;
});

function showStatus(msg, type) {
  const el = document.getElementById('status');
  el.textContent = msg;
  el.className = 'status ' + type;
  setTimeout(() => el.className = 'status', 3000);
}

async function saveSettings() {
  const data = {
    ssid: document.getElementById('ssid').value,
    password: document.getElementById('password').value,
    openWeatherApiKey: document.getElementById('openWeatherApiKey').value,
    openWeatherCity: document.getElementById('openWeatherCity').value,
    weatherUnits: document.getElementById('weatherUnits').value,
    twelveHour: document.getElementById('twelveHour').checked,
    showDate: document.getElementById('showDate').checked,
    brightness: parseInt(document.getElementById('brightness').value),
    flipDisplay: document.getElementById('flipDisplay').checked,
    showHumidity: document.getElementById('showHumidity').checked,
    showWeatherDesc: document.getElementById('showWeatherDesc').checked,
    dimEnabled: document.getElementById('dimEnabled').checked,
    dimStartHour: parseInt(document.getElementById('dimStartHour').value),
    dimBrightness: parseInt(document.getElementById('dimBrightness').value)
  };

  try {
    const resp = await fetch('/save', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify(data)
    });
    
    if (resp.ok) {
      showStatus('Settings saved! Device will restart...', 'success');
      setTimeout(() => location.reload(), 2000);
    } else {
      showStatus('Error saving settings', 'error');
    }
  } catch(e) {
    showStatus('Connection error', 'error');
  }
}

async function restartDevice() {
  try {
    await fetch('/restart', {method: 'POST'});
    showStatus('Restarting...', 'success');
  } catch(e) {
    showStatus('Send restart signal (device will reboot)', 'success');
  }
}
</script>
</body>
</html>
)rawliteral";

void setupWebServer() {
  // CORS headers
  server.onNotFound([](AsyncWebServerRequest *request) {
    request->send(404, "text/plain", "Not Found");
  });

  // Main page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", INDEX_HTML);
    response->addHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    request->send(response);
  });

  // Get config as JSON
  server.on("/config.json", HTTP_GET, [](AsyncWebServerRequest *request) {
    DynamicJsonDocument doc(1024);
    
    String passDisplay = strlen(password) > 0 ? "********" : "";
    
    doc["ssid"] = ssid;
    doc["password"] = passDisplay;
    doc["openWeatherApiKey"] = strlen(openWeatherApiKey) > 0 ? "********" : "";
    doc["openWeatherCity"] = openWeatherCity;
    doc["weatherUnits"] = weatherUnits;
    doc["twelveHour"] = twelveHour;
    doc["showDate"] = showDate;
    doc["brightness"] = brightnessVal;
    doc["flipDisplay"] = flipDisplay;
    doc["showHumidity"] = showHumidity;
    doc["showWeatherDesc"] = showWeatherDesc;
    doc["dimEnabled"] = dimEnabled;
    doc["dimStartHour"] = dimStartHour;
    doc["dimBrightness"] = dimBrightness;
    
    String response;
    serializeJson(doc, response);
    
    AsyncWebServerResponse *responseObj = request->beginResponse(200, "application/json", response);
    responseObj->addHeader("Access-Control-Allow-Origin", "*");
    request->send(responseObj);
  });

  // Save settings
  server.on("/save", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (request->contentType() != "application/json") {
      request->send(400, "text/plain", "Invalid content type");
      return;
    }

    DynamicJsonDocument doc(1024);
    DeserializationError err = deserializeJson(doc, request->plain());
    
    if (err) {
      request->send(400, "text/plain", "JSON parse error");
      return;
    }

    // Save to variables
    strlcpy(ssid, doc["ssid"] | "", sizeof(ssid));
    strlcpy(password, doc["password"] | "", sizeof(password));
    strlcpy(openWeatherApiKey, doc["openWeatherApiKey"] | "", sizeof(openWeatherApiKey));
    strlcpy(openWeatherCity, doc["openWeatherCity"] | "", sizeof(openWeatherCity));
    strlcpy(weatherUnits, doc["weatherUnits"] | "metric", sizeof(weatherUnits));
    
    twelveHour = doc["twelveHour"] | false;
    showDate = doc["showDate"] | false;
    brightnessVal = doc["brightness"] | 8;
    flipDisplay = doc["flipDisplay"] | false;
    showHumidity = doc["showHumidity"] | false;
    showWeatherDesc = doc["showWeatherDesc"] | false;
    dimEnabled = doc["dimEnabled"] | false;
    dimStartHour = doc["dimStartHour"] | 22;
    dimBrightness = doc["dimBrightness"] | 2;

    // Save to preferences
    prefs.putBytes("ssid", ssid, strlen(ssid) + 1);
    prefs.putBytes("password", password, strlen(password) + 1);
    prefs.putBytes("openWeatherApiKey", openWeatherApiKey, strlen(openWeatherApiKey) + 1);
    prefs.putBytes("openWeatherCity", openWeatherCity, strlen(openWeatherCity) + 1);
    prefs.putBytes("weatherUnits", weatherUnits, strlen(weatherUnits) + 1);
    prefs.putBool("twelveHour", twelveHour);
    prefs.putBool("showDate", showDate);
    prefs.putInt("brightness", brightnessVal);
    prefs.putBool("flipDisplay", flipDisplay);
    prefs.putBool("showHumidity", showHumidity);
    prefs.putBool("showWeatherDesc", showWeatherDesc);
    prefs.putBool("dimEnabled", dimEnabled);
    prefs.putInt("dimStartHour", dimStartHour);
    prefs.putInt("dimBrightness", dimBrightness);

    Serial.println("[CONFIG] Settings saved");
    
    request->send(200, "text/plain", "OK");
    
    // Trigger restart after brief delay to send response
    delay(100);
    ESP.restart();
  });

  // Restart endpoint
  server.on("/restart", HTTP_POST, [](AsyncWebServerRequest *request) {
    request->send(200, "text/plain", "OK");
    delay(100);
    ESP.restart();
  });

  server.begin();
  Serial.println("[WEB] Server started");
}
