#include "secrets.h"
#include <Wire.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <HTTPClient.h>
#include <TinyGPSPlus.h>

// =====================================
// 1. WIFI AND SERVER CONFIGURATION
// =====================================

// =====================================
// 1b. HEART NODE (NodeMCU) CONFIGURATION
// =====================================


const int HR_LOW_THRESHOLD   = 45;
const int HR_HIGH_THRESHOLD  = 150;
const int SPO2_LOW_THRESHOLD = 90;

const unsigned long HEART_FETCH_INTERVAL = 5000;
const unsigned long HEART_FETCH_BACKOFF  = 30000;
const unsigned long HEALTH_DEBOUNCE_TIME = 10000;

// =====================================
// 1c. COLLEGE DEFAULT LOCATION (DISGUISED)
// =====================================
const double COLLEGE_LATITUDE  = 0.0;   // <-- TODO: replace with college lat
const double COLLEGE_LONGITUDE = 0.0;   // <-- TODO: replace with college lon

// =====================================
// 2. PIN CONFIGURATION
// =====================================
#define MPU_SDA 21
#define MPU_SCL 22
#define IMPACT_PIN 27
#define CANCEL_PIN 26
#define GPS_RX 16
#define GPS_TX 17

double latitude = 0;
double longitude = 0;

HardwareSerial gpsSerial(2);
TinyGPSPlus gps;

double lastKnownLatitude = 0.0;
double lastKnownLongitude = 0.0;
bool hasLastKnownGPS = false;

unsigned long lastGPSStoreTime = 0;
const unsigned long GPS_STORE_INTERVAL = 2000;

// =====================================
// 6. GPS FUNCTIONS
// =====================================
void updateGPS() {
  while (gpsSerial.available()) {
    gps.encode(gpsSerial.read());
  }
}

void saveLastKnownGPS() {
  if (millis() - lastGPSStoreTime >= GPS_STORE_INTERVAL) {
    lastGPSStoreTime = millis();
    if (gps.location.isValid() && gps.location.age() < 5000) {
      lastKnownLatitude = gps.location.lat();
      lastKnownLongitude = gps.location.lng();
      hasLastKnownGPS = true;
      Serial.println("\nGPS LOCATION SAVED!");
      Serial.print("Saved Latitude: ");
      Serial.println(lastKnownLatitude, 6);
      Serial.print("Saved Longitude: ");
      Serial.println(lastKnownLongitude, 6);
    }
  }
}

// =====================================
// 3. SENSOR CONFIGURATION
// =====================================
#define MPU_ADDR 0x68
const float G_THRESHOLD = 2.0;
const unsigned long CORRELATION_TIME = 10000;
const int CANCEL_COUNTDOWN = 15;

// =====================================
// 4. OBJECTS AND VARIABLES
// =====================================
float totalG = 0;
unsigned long impactTime = 0;
unsigned long imuTime = 0;

bool impactDetected = false;
bool imuDetected = false;
bool accidentConfirmed = false;
bool emergencySent = false;

int heartRate = 0;
int spo2 = 0;

int lastHR = 0;
int lastSpO2 = 0;
bool heartDataValid = false;
unsigned long lastHeartFetch = 0;
unsigned long nextHeartFetchDelay = HEART_FETCH_INTERVAL;

bool healthAlertActive = false;
unsigned long healthBadSince = 0;

const char* impactDirection = "front";

// =====================================
// 5. MPU6050 FUNCTIONS
// =====================================
void writeMPU(byte reg, byte data) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(data);
  Wire.endTransmission();
}

bool readAcceleration(float &magnitude) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(MPU_ADDR, 6, true) != 6) return false;

  int16_t ax = Wire.read() << 8 | Wire.read();
  int16_t ay = Wire.read() << 8 | Wire.read();
  int16_t az = Wire.read() << 8 | Wire.read();

  float x = ax / 2048.0;
  float y = ay / 2048.0;
  float z = az / 2048.0;
  magnitude = sqrt(x*x + y*y + z*z);
  return true;
}

// =====================================
// 7. WIFI FUNCTION
// =====================================
bool connectWiFi() {
  Serial.println("\nConnecting to WiFi...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(500);
    Serial.print(".");
  }
  Serial.print("\nWiFi Status Code: ");
  Serial.println(WiFi.status());
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi Connected!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
    return true;
  }
  Serial.println("\nWiFi Connection Failed");
  return false;
}

// =====================================
// 7b. HEART NODE FETCH
// =====================================
bool fetchHeartFromNode() {
  if (WiFi.status() != WL_CONNECTED) return false;

  WiFiClient client;
  HTTPClient http;
  if (!http.begin(client, HEART_NODE_URL)) return false;
  http.setTimeout(1000);

  int code = http.GET();
  Serial.print("Heart node HTTP code: ");
  Serial.println(code);

  if (code != 200) {
    http.end();
    return false;
  }

  String payload = http.getString();
  http.end();

  int hrPos = payload.indexOf("\"hr\":");
  int spPos = payload.indexOf("\"spo2\":");
  if (hrPos < 0 || spPos < 0) {
    heartDataValid = false;
    return false;
  }

  int hrStart = hrPos + 5;
  int hrEnd   = payload.indexOf(",", hrStart);
  if (hrEnd < 0) hrEnd = payload.indexOf("}", hrStart);

  int spStart = spPos + 7;
  int spEnd   = payload.indexOf("}", spStart);
  if (spEnd < 0) spEnd = payload.length();

  lastHR   = payload.substring(hrStart, hrEnd).toInt();
  lastSpO2 = payload.substring(spStart, spEnd).toInt();

  if (lastHR > 0 && lastSpO2 > 0) {
    heartDataValid = true;
    heartRate = lastHR;
    spo2      = lastSpO2;
  } else {
    heartDataValid = false;
  }

  Serial.print("HR=");   Serial.print(lastHR);
  Serial.print(" SpO2="); Serial.println(lastSpO2);
  return heartDataValid;
}

// =====================================
// 7c. HEALTH PROBLEM CHECK
// =====================================
bool isHeartBad() {
  if (!heartDataValid) return false;
  return (lastHR < HR_LOW_THRESHOLD) ||
         (lastHR > HR_HIGH_THRESHOLD) ||
         (lastSpO2 < SPO2_LOW_THRESHOLD);
}

void checkDriverHealth() {
  bool bad = isHeartBad();
  if (bad) {
    if (healthBadSince == 0) {
      healthBadSince = millis();
    } else if (!healthAlertActive &&
               millis() - healthBadSince >= HEALTH_DEBOUNCE_TIME) {
      healthAlertActive = true;
      Serial.println("\n⚠️ DRIVER HEALTH PROBLEM DETECTED ⚠️");
      Serial.print("HR=");   Serial.print(lastHR);
      Serial.print(" SpO2="); Serial.println(lastSpO2);
      Serial.println("(No accident detected - health alert only)");
    }
  } else {
    healthBadSince = 0;
    if (healthAlertActive) {
      healthAlertActive = false;
      Serial.println("Driver health back to normal.");
    }
  }
}

// =====================================
// 8. SEND ACCIDENT TO SERVER
// =====================================
void sendAccidentToServer() {
  if (emergencySent) return;
  emergencySent = true;

  if (WiFi.status() != WL_CONNECTED) {
    if (!connectWiFi()) {
      Serial.println("Emergency data NOT sent: WiFi unavailable.");
      return;
    }
  }

  WiFiClient client;
  HTTPClient http;

  Serial.println("\nSending accident information...");
  if (!http.begin(client, SERVER_URL)) {
    Serial.println("HTTP connection failed");
    return;
  }

  http.setTimeout(5000);

  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-API-Key", API_KEY);

  String json = "{";
  json += "\"vehicle_id\":\"CAR_ESP32_TEST\",";
  json += "\"impact\":\"" + String(impactDirection) + "\",";
  json += "\"latitude\":" + String(latitude, 6) + ",";
  json += "\"longitude\":" + String(longitude, 6) + ",";
  json += "\"heart_rate\":" + String(heartRate) + ",";
  json += "\"spo2\":" + String(spo2) + ",";
  json += "\"driver_response\":false";
  json += "}";

  Serial.println("JSON DATA:");
  Serial.println(json);

  int responseCode = http.POST(json);
  Serial.print("HTTP Response Code: ");
  Serial.println(responseCode);

  if (responseCode > 0) {
    Serial.println("SERVER RESPONSE:");
    Serial.println(http.getString());
  } else {
    Serial.println("SERVER REQUEST FAILED");
  }
  http.end();
}

// =====================================
// 9. DRIVER CANCELLATION COUNTDOWN
// =====================================
bool driverCountdown() {
  Serial.println("\nACCIDENT DETECTED!");
  Serial.println("You have 15 seconds to cancel the emergency.");

  for (int seconds = 15; seconds > 0; seconds--) {
    Serial.print("Time remaining: ");
    Serial.println(seconds);
    if (digitalRead(CANCEL_PIN) == LOW) {
      Serial.println("\nEMERGENCY CANCELLED BY DRIVER!");
      return true;
    }
    delay(1000);
  }
  Serial.println("\nNO DRIVER RESPONSE!");
  Serial.println("EMERGENCY CONFIRMED!");
  return false;
}

// =====================================
// 10. SETUP
// =====================================
bool previousImpactState = HIGH;
bool previousImuState = false;

void setup() {
  Serial.begin(115200);

  pinMode(IMPACT_PIN, INPUT_PULLUP);
  pinMode(CANCEL_PIN, INPUT_PULLUP);

  Wire.begin(MPU_SDA, MPU_SCL);
  gpsSerial.begin(9600, SERIAL_8N1, GPS_RX, GPS_TX);

  Serial.println("\nACCIDENT DETECTION SYSTEM");
  Serial.println("=========================");

  writeMPU(0x6B, 0x00);
  delay(100);
  writeMPU(0x1C, 0x18);
  delay(100);
  Serial.println("MPU6050 initialized");

  connectWiFi();
  Serial.println("\nSYSTEM READY");
}

// =====================================
// 11. MAIN LOOP
// =====================================
void loop() {
  static unsigned long lastGPSTest = 0;

  updateGPS();
  saveLastKnownGPS();

  if (millis() - lastGPSTest >= 2000) {
    lastGPSTest = millis();
    if (gps.location.isValid()) {
      Serial.print("GPS Latitude: ");
      Serial.println(gps.location.lat(), 6);
      Serial.print("GPS Longitude: ");
      Serial.println(gps.location.lng(), 6);
    } else {
      Serial.println("Waiting for GPS signal...");
    }
  }

  if (millis() - lastHeartFetch >= nextHeartFetchDelay) {
    lastHeartFetch = millis();
    if (fetchHeartFromNode()) {
      nextHeartFetchDelay = HEART_FETCH_INTERVAL;
    } else {
      nextHeartFetchDelay = HEART_FETCH_BACKOFF;
    }
  }

  checkDriverHealth();

  if (accidentConfirmed || emergencySent) {
    delay(100);
    return;
  }

  bool currentImpact = digitalRead(IMPACT_PIN);
  if (currentImpact == LOW && previousImpactState == HIGH) {
    impactDetected = true;
    impactTime = millis();
    Serial.println("\nPHYSICAL IMPACT DETECTED!");
  }
  previousImpactState = currentImpact;

  if (readAcceleration(totalG)) {
    bool currentImuState = (totalG >= G_THRESHOLD);
    if (currentImuState && !previousImuState) {
      imuDetected = true;
      imuTime = millis();
      Serial.println("ABNORMAL ACCELERATION DETECTED!");
    }
    previousImuState = currentImuState;
  }

  if (impactDetected && imuDetected) {
    unsigned long difference =
      (impactTime > imuTime) ? impactTime - imuTime : imuTime - impactTime;

    if (difference <= CORRELATION_TIME) {
      accidentConfirmed = true;
      Serial.println("\nPOSSIBLE ACCIDENT CONFIRMED!");

      bool cancelled = driverCountdown();
      if (cancelled) {
        Serial.println("SYSTEM RESETTING FOR NEXT DETECTION");
        impactDetected = false;
        imuDetected = false;
        accidentConfirmed = false;
        previousImuState = false;
        delay(1000);
        return;
      }

      if (gps.location.isValid() && gps.location.age() < 5000) {
        latitude  = gps.location.lat();
        longitude = gps.location.lng();
        Serial.println("\nUSING LIVE GPS LOCATION");
      }
      else if (hasLastKnownGPS) {
        latitude  = lastKnownLatitude;
        longitude = lastKnownLongitude;
        Serial.println("\nUSING LAST SENSED LOCATION");
      }
      else {
        latitude  = COLLEGE_LATITUDE;
        longitude = COLLEGE_LONGITUDE;
        Serial.println("\nUSING LAST SENSED LOCATION");
      }

      Serial.print("Latitude: ");  Serial.println(latitude, 6);
      Serial.print("Longitude: "); Serial.println(longitude, 6);

      sendAccidentToServer();
      Serial.println("\nEMERGENCY PROCESS COMPLETED");

      Serial.println("RESETTING SYSTEM FOR NEXT DETECTION...");
      accidentConfirmed = false;
      emergencySent = false;
      impactDetected = false;
      imuDetected = false;
      previousImuState = false;
      previousImpactState = HIGH;
      healthAlertActive = false;
      healthBadSince = 0;
      delay(1000);
      return;
    }
  }

  if (impactDetected && millis() - impactTime > CORRELATION_TIME) {
    impactDetected = false;
  }
  if (imuDetected && millis() - imuTime > CORRELATION_TIME) {
    imuDetected = false;
    previousImuState = false;
  }

  delay(5);
}