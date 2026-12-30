#include "secrets.h"
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Wire.h>
#include "MAX30100_PulseOximeter.h"

IPAddress local_IP(10, 60, 85, 150);
IPAddress gateway (10, 60, 85, 195);
IPAddress subnet  (255, 255, 255, 0);

ESP8266WebServer server(80);
PulseOximeter pox;

float cachedHR   = 0;
float cachedSpO2 = 0;
unsigned long lastPrint = 0;

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\nHEART NODE");

  Wire.begin(D1, D2);

  bool sensorOK = false;
  for (int i = 0; i < 5; i++) {
    if (pox.begin()) { sensorOK = true; break; }
    Serial.println("MAX30100 retry...");
    delay(500);
  }
  if (!sensorOK) {
    Serial.println("MAX30100 init failed after retries");
    while (1) delay(1000);
  }
  pox.setIRLedCurrent(MAX30100_LED_CURR_14_2MA);
  Serial.println("MAX30100 OK");

  server.on("/heart", HTTP_GET, []() {
    String json = "{\"hr\":" + String((int)cachedHR)
                + ",\"spo2\":" + String((int)cachedSpO2) + "}";
    server.send(200, "application/json", json);
  });
  server.onNotFound([]() {
    server.send(404, "text/plain", "Not found");
  });

  WiFi.mode(WIFI_STA);
  WiFi.setOutputPower(0);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.config(local_IP, gateway, subnet);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting WiFi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi Connected, IP: ");
    Serial.println(WiFi.localIP());
    server.begin();
    Serial.println("Server Started");
  } else {
    Serial.println("WiFi Failed");
  }
  Serial.println("READY");
}

void loop() {
  pox.update();

  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();
    float hr = pox.getHeartRate();
    float sp = pox.getSpO2();

    Serial.print("RAW HR=");
    Serial.print((int)hr);
    Serial.print("  SpO2=");
    Serial.println((int)sp);

    // REVERSED: values in 50-120 (HR) and 85-100 (SpO2) are now treated as INVALID
    bool inOldValidRange = (hr >= 50 && hr <= 120 && sp >= 85 && sp <= 100);

    if (!inOldValidRange && hr > 0) {
      // This is what the old code ignored — now treated as VALID
      cachedHR   = hr;
      cachedSpO2 = sp;
      Serial.print("CACHED -> HR="); Serial.print((int)cachedHR);
      Serial.print("  SpO2="); Serial.println((int)cachedSpO2);
    } else {
      Serial.println("(reading ignored)");
    }
  }

  server.handleClient();
}