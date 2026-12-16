#include <WiFi.h>
#include <time.h>
#include <LittleFS.h>
#include <DHT.h>


#define DHTPIN 15
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);


const char* WIFI_SSID     = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";
const char* NTP_SERVER    = "pool.ntp.org";
const long  GMT_OFFSET_SEC = 0;       // Adjust if needed (e.g., 19800 for IST)
const int   DAYLIGHT_SEC   = 0;


struct SensorReading {
  char timestamp[32];
  unsigned long uptimeSec;
  float temperatureC;
  float humidity;
  bool valid;
};

const size_t RING_BUFFER_SIZE = 30;
SensorReading ringBuffer[RING_BUFFER_SIZE];
size_t headIdx = 0;       // Next write position
size_t count   = 0;       // Current number of unread items in buffer

const unsigned long SAMPLE_INTERVAL_MS = 2000;   // Sample every 2 seconds
const unsigned long FLUSH_INTERVAL_MS  = 15000;  // Save to flash every 15s (set e.g. 120000 for 2 min)
const char* LOG_FILE_PATH = "/data.log";

unsigned long lastSampleMs = 0;
unsigned long lastFlushMs  = 0;
bool timeSynced = false;

// ---------------- Helpers ----------------
void formatTimestamp(char* outBuf, size_t outLen, unsigned long uptimeSec) {
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 50)) {
    timeSynced = true;
    strftime(outBuf, outLen, "%Y-%m-%dT%H:%M:%SZ", &timeinfo);
  } else {
    snprintf(outBuf, outLen, "UPTIME_%lus", uptimeSec);
  }
}

void connectWiFiAndNTP() {
  Serial.print("Connecting to Wi-Fi");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 10000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Wi-Fi connected. IP: ");
    Serial.println(WiFi.localIP());
    configTime(GMT_OFFSET_SEC, DAYLIGHT_SEC, NTP_SERVER);
  } else {
    Serial.println("Wi-Fi not connected; continuing with uptime timestamps.");
  }
}

void pushReading(const SensorReading& reading) {
  ringBuffer[headIdx] = reading;
  headIdx = (headIdx + 1) % RING_BUFFER_SIZE;

  if (count < RING_BUFFER_SIZE) {
    count++;
  } else {
    // Buffer full: oldest entry was overwritten; advance tail conceptually by keeping count capped
    Serial.println("[RingBuffer] Buffer full — oldest unread sample overwritten.");
  }
}

void printSavedSample(size_t maxLines = 10) {
  File file = LittleFS.open(LOG_FILE_PATH, "r");
  if (!file) {
    Serial.println("[LittleFS] Failed to open log file for reading.");
    return;
  }

  Serial.println("---- Sample of Saved Data (/data.log) ----");
  size_t printed = 0;
  while (file.available() && printed < maxLines) {
    String line = file.readStringUntil('\n');
    line.trim();
    if (line.length() > 0) {
      Serial.println(line);
      printed++;
    }
  }
  Serial.printf("---- Showing %u line(s) (Total file size: %u bytes) ----\n",
                (unsigned)printed, (unsigned)file.size());
  file.close();
}

void flushRingBufferToFlash() {
  if (count == 0) {
    Serial.println("[LittleFS] No buffered readings to flush.");
    return;
  }

  File file = LittleFS.open(LOG_FILE_PATH, "a");
  if (!file) {
    Serial.println("[LittleFS] Failed to open /data.log for appending!");
    return;
  }

  // Oldest entry index in circular buffer
  size_t tailIdx = (headIdx + RING_BUFFER_SIZE - count) % RING_BUFFER_SIZE;
  size_t written = 0;

  while (count > 0) {
    const SensorReading& r = ringBuffer[tailIdx];
    if (r.valid) {
      file.printf("%s,uptime=%lus,temp=%.1fC,hum=%.1f%%\n",
                  r.timestamp, r.uptimeSec, r.temperatureC, r.humidity);
      written++;
    }
    tailIdx = (tailIdx + 1) % RING_BUFFER_SIZE;
    count--;
  }

  file.close();
  Serial.printf("[LittleFS] Flushed %u reading(s) to %s.\n", (unsigned)written, LOG_FILE_PATH);
  printSavedSample(10);
}

// ---------------- Main Lifecycle ----------------
void setup() {
  Serial.begin(115200);
  delay(200);

  if (!LittleFS.begin(true)) {
    Serial.println("[LittleFS] Mount failed!");
  } else {
    Serial.println("[LittleFS] Mounted successfully.");
  }

  dht.begin();
  Serial.println("DHT22 initialized on GPIO 15.");

  connectWiFiAndNTP();
}

void loop() {
  unsigned long now = millis();

  // 1. Sample sensor & store in ring buffer
  if (now - lastSampleMs >= SAMPLE_INTERVAL_MS) {
    lastSampleMs = now;

    float h = dht.readHumidity();
    float t = dht.readTemperature();
    unsigned long uptimeSec = now / 1000;

    SensorReading entry;
    entry.uptimeSec = uptimeSec;
    formatTimestamp(entry.timestamp, sizeof(entry.timestamp), uptimeSec);

    if (isnan(h) || isnan(t)) {
      entry.temperatureC = NAN;
      entry.humidity = NAN;
      entry.valid = false;
      Serial.printf("[%s] Failed to read from DHT22 sensor (gracefully skipped).\n", entry.timestamp);
    } else {
      entry.temperatureC = t;
      entry.humidity = h;
      entry.valid = true;
      pushReading(entry);
      Serial.printf("[%s] Buffered -> Temp: %.1f °C | Humidity: %.1f %% (Buf: %u/%u)\n",
                    entry.timestamp, entry.temperatureC, entry.humidity,
                    (unsigned)count, (unsigned)RING_BUFFER_SIZE);
    }
  }

  // 2. Periodically save buffered readings to LittleFS flash
  if (now - lastFlushMs >= FLUSH_INTERVAL_MS) {
    lastFlushMs = now;
    flushRingBufferToFlash();
  }
}