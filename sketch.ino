#include <WiFi.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <DHT.h>

// ---------------- Pin & Sensor Config ----------------
#define DHTPIN 15
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

// ---------------- Wi-Fi & ThingSpeak Config ----------------
const char* WIFI_SSID     = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";

// Replace with your free ThingSpeak Channel ID and Write API Key
const char* THINGSPEAK_CHANNEL_ID = "YOUR_CHANNEL_ID";
const char* THINGSPEAK_WRITE_KEY  = "YOUR_WRITE_API_KEY";
const char* THINGSPEAK_UPDATE_URL = "http://api.thingspeak.com/update";

WebServer server(80);

// ---------------- State & Timing ----------------
const unsigned long SAMPLE_INTERVAL_MS     = 2000;   // Read sensor every 2s
const unsigned long THINGSPEAK_INTERVAL_MS = 20000;  // Send to ThingSpeak every 20s

unsigned long lastSampleMs     = 0;
unsigned long lastThingSpeakMs = 0;

float latestTempC     = NAN;
float latestHumidity  = NAN;
int   lastHttpCode    = 0;
unsigned long lastUpdateSec = 0;

// ---------------- Helpers ----------------
String jsonEndpointUrl() {
  return "https://api.thingspeak.com/channels/" + String(THINGSPEAK_CHANNEL_ID) + "/feeds.json?results=20";
}

String channelPageUrl() {
  return "https://thingspeak.com/channels/" + String(THINGSPEAK_CHANNEL_ID);
}

void connectWiFi() {
  Serial.print("Connecting to Wi-Fi");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 12000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Wi-Fi connected! ESP32 IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Wi-Fi connection timed out.");
  }
}

void sendToThingSpeak(float tempC, float humidity) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[ThingSpeak] Skipped: Wi-Fi not connected.");
    return;
  }
  if (String(THINGSPEAK_WRITE_KEY) == "YOUR_WRITE_API_KEY") {
    Serial.println("[ThingSpeak] Set THINGSPEAK_WRITE_KEY before uploading data.");
    return;
  }

  HTTPClient http;
  String url = String(THINGSPEAK_UPDATE_URL) +
               "?api_key=" + String(THINGSPEAK_WRITE_KEY) +
               "&field1=" + String(tempC, 1) +
               "&field2=" + String(humidity, 1);

  http.begin(url);
  lastHttpCode = http.GET();

  if (lastHttpCode > 0) {
    String payload = http.getString();
    lastUpdateSec = millis() / 1000;
    Serial.printf("[ThingSpeak] HTTP %d | Entry ID: %s\n", lastHttpCode, payload.c_str());
  } else {
    Serial.printf("[ThingSpeak] Request failed: %s\n", http.errorToString(lastHttpCode).c_str());
  }

  http.end();
}

// ---------------- Web Server Routes ----------------
void handleRoot() {
  String tStr = isnan(latestTempC) ? "--" : String(latestTempC, 1) + " &deg;C";
  String hStr = isnan(latestHumidity) ? "--" : String(latestHumidity, 1) + " %";
  String jsonUrl = jsonEndpointUrl();
  String chanUrl = channelPageUrl();

  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0" />
  <title>ESP32 DHT22 Dashboard</title>
  <style>
    body { font-family: system-ui, -apple-system, sans-serif; margin: 16px; background: #0f172a; color: #f8fafc; }
    .card { background: #1e293b; border-radius: 12px; padding: 16px; margin-bottom: 14px; }
    .grid { display: grid; grid-template-columns: 1fr 1fr; gap: 12px; }
    .val { font-size: 1.8rem; font-weight: 700; margin-top: 6px; color: #38bdf8; }
    .label { font-size: 0.85rem; color: #94a3b8; }
    iframe { width: 100%; height: 260px; border: none; border-radius: 8px; background: #0f172a; }
    a { color: #7dd3fc; word-break: break-all; }
  </style>
</head>
<body>
  <h2>ESP32 DHT22 Monitor</h2>
  <div class="grid">
    <div class="card">
      <div class="label">Temperature</div>
      <div class="val">)rawliteral" + tStr + R"rawliteral(</div>
    </div>
    <div class="card">
      <div class="label">Humidity</div>
      <div class="val">)rawliteral" + hStr + R"rawliteral(</div>
    </div>
  </div>
  <div class="card">
    <div class="label" style="margin-bottom:8px;">ThingSpeak Live Chart (Field 1: Temp, Field 2: Humidity)</div>
    <iframe src="https://thingspeak.com/channels/)rawliteral" + String(THINGSPEAK_CHANNEL_ID) + R"rawliteral(/charts/1?bgcolor=%231e293b&color=%2338bdf8&dynamic=true&results=30&type=line"></iframe>
    <iframe style="margin-top:10px;" src="https://thingspeak.com/channels/)rawliteral" + String(THINGSPEAK_CHANNEL_ID) + R"rawliteral(/charts/2?bgcolor=%231e293b&color=%2334d399&dynamic=true&results=30&type=line"></iframe>
  </div>
  <div class="card">
    <div class="label">JSON Endpoint</div>
    <p><a href=")rawliteral" + jsonUrl + R"rawliteral(" target="_blank">)rawliteral" + jsonUrl + R"rawliteral(</a></p>
    <div class="label">ThingSpeak Channel</div>
    <p><a href=")rawliteral" + chanUrl + R"rawliteral(" target="_blank">)rawliteral" + chanUrl + R"rawliteral(</a></p>
  </div>
</body>
</html>
)rawliteral";

  server.send(200, "text/html", html);
}

void handleJson() {
  String body = "{";
  body += "\"temperature_c\":" + (isnan(latestTempC) ? String("null") : String(latestTempC, 1)) + ",";
  body += "\"humidity_pct\":" + (isnan(latestHumidity) ? String("null") : String(latestHumidity, 1)) + ",";
  body += "\"last_thingspeak_http\":" + String(lastHttpCode) + ",";
  body += "\"last_update_uptime_s\":" + String(lastUpdateSec) + ",";
  body += "\"thingspeak_json_feed\":\"" + jsonEndpointUrl() + "\"";
  body += "}";
  server.send(200, "application/json", body);
}

// ---------------- Main Lifecycle ----------------
void setup() {
  Serial.begin(115200);
  delay(200);

  dht.begin();
  Serial.println("DHT22 initialized on GPIO 15.");

  connectWiFi();

  server.on("/", handleRoot);
  server.on("/data.json", handleJson);
  server.begin();
  Serial.println("HTTP server started on port 80.");
}

void loop() {
  server.handleClient();
  unsigned long now = millis();

  if (now - lastSampleMs >= SAMPLE_INTERVAL_MS) {
    lastSampleMs = now;

    float h = dht.readHumidity();
    float t = dht.readTemperature();

    if (isnan(h) || isnan(t)) {
      Serial.println("Failed to read from DHT22 sensor (gracefully skipped).");
    } else {
      latestTempC = t;
      latestHumidity = h;
      Serial.printf("Temp: %.1f °C | Humidity: %.1f %%\n", latestTempC, latestHumidity);
    }
  }

  if (now - lastThingSpeakMs >= THINGSPEAK_INTERVAL_MS) {
    lastThingSpeakMs = now;
    if (!isnan(latestTempC) && !isnan(latestHumidity)) {
      sendToThingSpeak(latestTempC, latestHumidity);
    }
  }
}