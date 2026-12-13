#include "DHTesp.h"

DHTesp dht;

void setup() {
  Serial.begin(115200);
  dht.setup(15, DHTesp::DHT22); // GPIO 15
}

void loop() {
  TempAndHumidity data = dht.getTempAndHumidity();
  Serial.printf("Temp: %.1f°C | Humidity: %.1f%%\n", data.temperature, data.humidity);
  delay(2000);
}