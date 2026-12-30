# Accident Detection & Driver Health Monitoring System

An IoT-based vehicle safety system built on **ESP32** and **ESP8266**.

The system detects road accidents by combining a physical impact sensor with
accelerometer data, gives the driver a short window to cancel false alarms,
and automatically reports the accident location and the driver's vital signs
to a backend server over WiFi.

---

## Table of Contents

- [Overview](#overview)
- [How It Works](#how-it-works)
- [Hardware Required](#hardware-required)
- [System Architecture](#system-architecture)
- [Repository Structure](#repository-structure)
- [Wiring](#wiring)
- [Software Setup](#software-setup)
- [Deployment Steps](#deployment-steps)
- [API Reference](#api-reference)
- [Troubleshooting](#troubleshooting)
- [Notes](#notes)

---

## Overview

Road accidents often go unreported for critical minutes, especially on
isolated roads. This project is a low-cost prototype that detects a crash
and immediately notifies a server with:

- GPS coordinates of the vehicle
- The driver's heart rate and blood oxygen (SpO2)
- The direction of impact

The system uses **two independent sensors** to confirm an accident (a
physical impact sensor and an accelerometer), which dramatically reduces
false alarms compared to using a single sensor.

It also includes a **15-second cancel window**: if the driver is conscious
and the alert was a false positive (e.g., a hard pothole), they can press
a button to cancel the emergency report.

---

## How It Works

### 1. Normal operation

The ESP32 continuously:

- Reads GPS coordinates from a NEO-6M module
- Reads acceleration (in G) from an MPU6050 sensor
- Watches the physical impact sensor pin
- Polls the ESP8266 heart node every 5 seconds for HR and SpO2
- Checks the driver's vitals against safe thresholds

### 2. Accident detection

An accident is **confirmed** only when **both** of these happen within a
10-second window:

- The **physical impact sensor** triggers (LOW signal)
- The **MPU6050** measures acceleration **≥ 2.0 G**

This correlation is the core logic — a single sensor trigger is not enough.

### 3. Driver cancel window

When an accident is confirmed, the system starts a **15-second countdown**.
During this time:

- The driver can press the **cancel button** to abort the alert
- If the button is not pressed within 15 seconds, the emergency is confirmed

### 4. Location resolution

The system resolves the accident location in this priority order:

1. **Live GPS** — if the GPS has a valid fix younger than 5 seconds
2. **Last known GPS** — the most recent valid fix saved every 2 seconds
3. **Default location** — a hardcoded fallback (e.g., college campus)

### 5. Reporting

Once confirmed, the ESP32 sends a JSON POST to the backend server:

```json
{
  "vehicle_id": "CAR_ESP32_TEST",
  "impact": "front",
  "latitude": 12.971599,
  "longitude": 77.594563,
  "heart_rate": 78,
  "spo2": 97,
  "driver_response": false
}
The request includes an X-API-Key header for authentication.

6. Driver health monitoring
Independently of accident detection, the ESP32 monitors the driver's vitals
fetched from the heart node. If any of these persist for 10 seconds:

Heart rate < 45 BPM

Heart rate > 150 BPM

SpO2 < 90%

...the system logs a health alert (separate from accident alerts).

7. Heart node (ESP8266 + MAX30100)
The ESP8266 runs a small HTTP server on port 80. It:

Reads HR and SpO2 from the MAX30100 every second

Caches the latest valid reading

Serves it at GET /heart as JSON:

json
{"hr": 78, "spo2": 97}
The ESP32 polls this endpoint every 5 seconds (with a 30-second backoff
on failure).

Hardware Required
Component	Quantity	Purpose
ESP32 DevKit	1	Main controller
ESP8266 (NodeMCU)	1	Heart-rate node
MPU6050	1	3-axis accelerometer
NEO-6M GPS module	1	Location
MAX30100	1	Pulse oximeter (HR / SpO2)
Impact / vibration sensor	1	Physical impact trigger
Push button	1	Driver cancel
Jumper wires	—	Connections
Breadboard / PCB	1	Assembly
System Architecture
text
┌─────────────────┐    HTTP GET /heart     ┌──────────────────┐
│   ESP8266       │◄───────────────────────│     ESP32        │
│   + MAX30100    │  {"hr":78,"spo2":97}   │   (main)         │
│   (heart node)  │                        └────────┬─────────┘
└─────────────────┘                                 │
                                                    │
                    ┌───────────────────────────────┼───────────────────────────────┐
                    │                               │                               │
              ┌─────▼─────┐                   ┌─────▼─────┐                   ┌─────▼─────┐
              │  MPU6050  │                   │   GPS     │                   │  Impact   │
              │  (I2C)    │                   │  (UART2)  │                   │  sensor   │
              └───────────┘                   └───────────┘                   └───────────┘
                                                    │
                                                    │  POST /api/accident
                                                    │  (JSON + X-API-Key)
                                                    ▼
                                          ┌──────────────────┐
                                          │  Backend Server  │
                                          │  (HTTP :8000)    │
                                          └──────────────────┘
Data flow:

ESP8266 reads MAX30100 → caches HR/SpO2 → serves at /heart

ESP32 polls /heart every 5s → checks health thresholds

ESP32 reads MPU6050 + impact sensor + GPS continuously

On confirmed accident → POSTs JSON to backend server

Repository Structure
text
accident-detection-system/
├── README.md
├── .gitignore
└── firmware/
    ├── esp32_main/
    │   ├── esp32_main.ino        # ESP32 main controller
    │   ├── secrets.h             # local config (not committed)
    │   └── secrets.h.example     # template
    └── heart_node/
        ├── heart_node.ino        # ESP8266 + MAX30100 server
        ├── secrets.h             # local config (not committed)
        └── secrets.h.example     # template
Wiring
ESP32
ESP32 Pin	Connected To
GPIO21 (SDA)	MPU6050 SDA
GPIO22 (SCL)	MPU6050 SCL
GPIO27	Impact sensor output (active LOW)
GPIO26	Cancel button (to GND, active LOW)
GPIO16 (RX2)	GPS TX
GPIO17 (TX2)	GPS RX
3.3V / GND	Sensors (common ground)
ESP8266 (NodeMCU)
NodeMCU Pin	Connected To
D1 (GPIO5)	MAX30100 SDA
D2 (GPIO4)	MAX30100 SCL
3.3V / GND	MAX30100 VIN / GND
Both the impact sensor and cancel button use INPUT_PULLUP, so they
read LOW when triggered.

Software Setup
Prerequisites
Arduino IDE (1.8.x or 2.x)

ESP32 board package — Boards Manager → search "esp32" → install by Espressif

ESP8266 board package — Boards Manager → search "esp8266" → install by ESP8266 Community

Required libraries
Install via Sketch → Include Library → Manage Libraries:

Library	Used by
TinyGPSPlus	ESP32 (GPS parsing)
MAX30100lib (by Oxullo Intersecans)	ESP8266 (pulse oximeter)
Wire, WiFi, HTTPClient, ESP8266WiFi, ESP8266WebServer are
included with the board packages.

Deployment Steps
Step 1 — Clone the repository
bash
git clone https://github.com/YOUR_USERNAME/accident-detection-system.git
cd accident-detection-system
Step 2 — Configure secrets
In both firmware folders, copy the template and fill in your values:

bash
cp firmware/esp32_main/secrets.h.example firmware/esp32_main/secrets.h
cp firmware/heart_node/secrets.h.example firmware/heart_node/secrets.h
firmware/esp32_main/secrets.h:

cpp
#pragma once
const char* WIFI_SSID      = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD  = "YOUR_WIFI_PASSWORD";
const char* SERVER_URL     = "http://YOUR_SERVER_IP:8000/api/accident";
const char* API_KEY        = "YOUR_API_KEY";
const char* HEART_NODE_URL = "http://YOUR_HEART_NODE_IP/heart";
firmware/heart_node/secrets.h:

cpp
#pragma once
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
Step 3 — Set the heart node static IP
In firmware/heart_node/heart_node.ino, update these lines to match your
network:

cpp
IPAddress local_IP(10, 60, 85, 150);   // desired IP for the ESP8266
IPAddress gateway (10, 60, 85, 195);   // your router gateway
IPAddress subnet  (255, 255, 255, 0);  // subnet mask
Make sure HEART_NODE_URL in the ESP32 secrets.h points to this same IP.

Step 4 — Flash the ESP8266 (heart node)
Open firmware/heart_node/heart_node.ino in Arduino IDE

Select Tools → Board → NodeMCU 1.0 (ESP-12E Module)

Select the correct Port

Click Upload

Open Serial Monitor at 115200 baud — you should see:

text
HEART NODE
MAX30100 OK
Connecting WiFi.....
WiFi Connected, IP: 10.60.85.150
Server Started
READY
Test: open http://10.60.85.150/heart in a browser → should return
{"hr":..,"spo2":..}

Step 5 — Flash the ESP32 (main controller)
Open firmware/esp32_main/esp32_main.ino in Arduino IDE

Select Tools → Board → ESP32 Dev Module

Select the correct Port

Click Upload

Open Serial Monitor at 115200 baud — you should see:

text
ACCIDENT DETECTION SYSTEM
=========================
MPU6050 initialized
Connecting to WiFi...
WiFi Connected!
SYSTEM READY
Step 6 — Start the backend server
The backend must expose:

text
POST http://YOUR_SERVER_IP:8000/api/accident
Header: X-API-Key: YOUR_API_KEY
Body:   JSON (see API Reference)
Confirm the server is reachable from the same network as the ESP32, and
that SERVER_URL in secrets.h matches.

Step 7 — Test the system
Normal state — Serial Monitor shows GPS updates and HR/SpO2 readings

Accident simulation — trigger the impact sensor and shake the MPU6050
within 10 seconds → countdown starts

Cancel — press the cancel button during countdown → "EMERGENCY CANCELLED"

Full flow — let the countdown expire → JSON POST appears in server logs

API Reference
POST /api/accident
Headers:

text
Content-Type: application/json
X-API-Key: YOUR_API_KEY
Body:

json
{
  "vehicle_id": "CAR_ESP32_TEST",
  "impact": "front",
  "latitude": 12.971599,
  "longitude": 77.594563,
  "heart_rate": 78,
  "spo2": 97,
  "driver_response": false
}
Field	Type	Description
vehicle_id	string	Vehicle identifier
impact	string	Impact direction (front by default)
latitude	float	Accident latitude (6 decimals)
longitude	float	Accident longitude (6 decimals)
heart_rate	int	Last known heart rate (BPM)
spo2	int	Last known SpO2 (%)
driver_response	bool	false = no driver cancel
GET /heart (on ESP8266)
Response:

json
{"hr": 78, "spo2": 97}
Troubleshooting
Symptom	Likely cause	Fix
MAX30100 init failed	Wiring or power	Check SDA/SCL on D1/D2, ensure 3.3V
WiFi never connects	Wrong SSID/password	Check secrets.h
ESP32 can't reach heart node	Different subnet or IP	Verify static IP and HEART_NODE_URL
GPS never gets a fix	Indoors / antenna	Move outdoors, wait 1–2 min for cold start
No accident trigger	Threshold too high	Lower G_THRESHOLD or check impact sensor wiring
Server returns 401	Wrong API key	Update API_KEY in secrets.h
Server unreachable	Firewall / wrong IP	Confirm server IP and port 8000
Notes
Credentials are kept out of version control via secrets.h and
.gitignore. Never commit real WiFi passwords or API keys.

Heart node static IP is used so the ESP32 can reliably reach it on the
local network. Update the IPs in heart_node.ino and secrets.h if your
network changes.

Default location — if GPS is unavailable and no last-known fix exists,
the system falls back to a hardcoded default (set in esp32_main.ino as
COLLEGE_LATITUDE / COLLEGE_LONGITUDE).

Impact direction is currently hardcoded to "front". Extending it to
derive direction from MPU6050 axis signs is a straightforward next step.