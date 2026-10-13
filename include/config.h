#pragma once
#include <stdio.h>

// ── !! CHANGE THIS FOR EACH SENSOR !! ───────────────────
#define SENSOR_NUMBER 4
// ─────────────────────────────────────────────────────────

// Auto-generates "sensor-0", "sensor-1", etc. from SENSOR_NUMBER
#define _STR(x) #x
#define _XSTR(x) _STR(x)
#define SENSOR_NAME   "sensor-" _XSTR(SENSOR_NUMBER)
#define MDNS_HOSTNAME "sensor-" _XSTR(SENSOR_NUMBER)
#define SENSOR_ID     SENSOR_NUMBER

// ── WiFi networks (tries in order, first match wins) ────
#define WIFI_NETWORK_COUNT 2

const char* WIFI_SSIDS[]     = { "wifi SSID",     "second wifi SSID" };     // <-- your WiFi network names
const char* WIFI_PASSWORDS[] = { "password here", "second password here" }; // <-- matching passwords

// ── I2C pins (XIAO ESP32-C3) ────────────────────────────
#define PIN_SDA  6
#define PIN_SCL  7

// ── HTTP server port ─────────────────────────────────────
#define HTTP_PORT 80

// ── Security ─────────────────────────────────────────────
// Poller must send header:  X-API-Key: your-secret-key
// Change this to any random string — same value goes in poller.py
#define API_KEY "api key here"  // <-- long random string, same value in poller.py / .env

// Max requests per IP per minute before returning 429
#define RATE_LIMIT_RPM 20

// ── SCD41 measurement interval (seconds, min 5) ─────────
#define MEASURE_INTERVAL_S 10

// ── Temperature offset to compensate ESP32 self-heating ──
#define TEMP_OFFSET_C 5.5f
