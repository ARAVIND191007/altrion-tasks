#include <WiFi.h>
#include <time.h>
#include <LittleFS.h>
#include <DHT.h>

#define DHT_PIN 15
#define DHT_TYPE DHT22
#define LOG_PATH "/data.log"

const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASS = "";
const char* NTP_SERVER = "pool.ntp.org";
const long  GMT_OFFSET_SEC = 0;
const int   DAYLIGHT_OFFSET_SEC = 0;

const uint64_t SLEEP_DURATION_US = 30ULL * 1000000ULL; // 30 seconds
const size_t RING_CAPACITY = 6;
const size_t FLUSH_THRESHOLD = 6;

struct Sample {
  time_t ts;
  float temp;
  float hum;
};

// Stored in RTC slow memory so data survives deep sleep
RTC_DATA_ATTR Sample ringBuf[RING_CAPACITY];
RTC_DATA_ATTR size_t ringHead = 0;
RTC_DATA_ATTR size_t ringCount = 0;
RTC_DATA_ATTR uint32_t bootCount = 0;
RTC_DATA_ATTR uint32_t flashFlushCount = 0;

DHT dht(DHT_PIN, DHT_TYPE);

bool syncTimeNtp() {
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 8000) {
    delay(200);
  }
  if (WiFi.status() != WL_CONNECTED) return false;

  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);
  struct tm timeinfo;
  start = millis();
  while (!getLocalTime(&timeinfo) && millis() - start < 8000) {
    delay(200);
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  return getLocalTime(&timeinfo);
}

void flushRingToLittleFS() {
  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS mount failed");
    return;
  }
  File f = LittleFS.open(LOG_PATH, FILE_APPEND);
  if (!f) {
    Serial.println("Failed to open /data.log");
    return;
  }

  size_t startIdx = (ringHead + RING_CAPACITY - ringCount) % RING_CAPACITY;
  for (size_t i = 0; i < ringCount; i++) {
    Sample s = ringBuf[(startIdx + i) % RING_CAPACITY];
    f.printf("%ld,%.2f,%.2f\n", (long)s.ts, s.temp, s.hum);
  }
  f.close();
  flashFlushCount++;
  Serial.printf("Flushed %u samples to %s (flush #%u)\n",
                (unsigned)ringCount, LOG_PATH, (unsigned)flashFlushCount);
  ringCount = 0;
}

void setup() {
  Serial.begin(115200);
  uint32_t awakeStartUs = micros();
  bootCount++;

  dht.begin();
  delay(1500); // Wait for DHT22 stabilization

  float hum = dht.readHumidity();
  float temp = dht.readTemperature();

  time_t now = 0;
  if (bootCount == 1 || (bootCount % 10 == 0)) {
    syncTimeNtp();
  }
  time(&now);

  if (!isnan(temp) && !isnan(hum)) {
    ringBuf[ringHead] = {now, temp, hum};
    ringHead = (ringHead + 1) % RING_CAPACITY;
    if (ringCount < RING_CAPACITY) ringCount++;
    Serial.printf("[Boot %u] ts=%ld T=%.2fC H=%.2f%% buf=%u/%u\n",
                  (unsigned)bootCount, (long)now, temp, hum,
                  (unsigned)ringCount, (unsigned)RING_CAPACITY);
  } else {
    Serial.printf("[Boot %u] DHT22 read failed\n", (unsigned)bootCount);
  }

  if (ringCount >= FLUSH_THRESHOLD) {
    flushRingToLittleFS();
  }

  uint32_t awakeMs = (micros() - awakeStartUs) / 1000;
  Serial.printf("Awake time: %u ms | Entering deep sleep for %llu s\n",
                (unsigned)awakeMs, SLEEP_DURATION_US / 1000000ULL);
  Serial.flush();

  esp_sleep_enable_timer_wakeup(SLEEP_DURATION_US);
  esp_deep_sleep_start();
}

void loop() {}