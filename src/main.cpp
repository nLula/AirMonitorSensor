#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <SensirionI2CScd4x.h>
#include "config.h"

// XIAO ESP32-C3 built-in LED is GPIO10, active LOW
#define LED_PIN 10

WiFiMulti wifiMulti;
SensirionI2CScd4x scd4x;
WebServer server(HTTP_PORT);

struct Reading {
    float co2         = 0;
    float temperature = 0;
    float humidity    = 0;
    bool  valid       = false;
};

Reading latest;

// ── Rate limiter ─────────────────────────────────────────
// Tracks request count per IP within the current 1-minute window.
struct RateEntry {
    uint32_t ip    = 0;
    int      count = 0;
    uint32_t winStart = 0;  // millis() when window opened
};

static const int RATE_TABLE_SIZE = 16;  // max simultaneous IPs tracked
RateEntry rateTable[RATE_TABLE_SIZE];

bool isRateLimited(uint32_t ip) {
    uint32_t now = millis();
    int freeSlot = -1;

    for (int i = 0; i < RATE_TABLE_SIZE; i++) {
        if (rateTable[i].ip == 0) { freeSlot = i; continue; }

        // Reset window if 60 s have passed
        if (now - rateTable[i].winStart >= 60000UL) {
            rateTable[i].count    = 0;
            rateTable[i].winStart = now;
        }

        if (rateTable[i].ip == ip) {
            rateTable[i].count++;
            return rateTable[i].count > RATE_LIMIT_RPM;
        }
    }

    // New IP — add to table
    int slot = (freeSlot >= 0) ? freeSlot : 0;  // evict slot 0 if table full
    rateTable[slot].ip       = ip;
    rateTable[slot].count    = 1;
    rateTable[slot].winStart = now;
    return false;
}

bool checkAuth() {
    uint32_t clientIp = server.client().remoteIP();

    if (isRateLimited(clientIp)) {
        server.send(429, "application/json", "{\"error\":\"too many requests\"}");
        Serial.printf("[SEC] Rate limited: %s\n",
                      server.client().remoteIP().toString().c_str());
        return false;
    }

    if (!server.hasHeader("X-API-Key") ||
        server.header("X-API-Key") != API_KEY) {
        server.send(401, "application/json", "{\"error\":\"unauthorized\"}");
        Serial.printf("[SEC] Unauthorized request from %s\n",
                      server.client().remoteIP().toString().c_str());
        return false;
    }

    return true;
}

// ── Helpers ──────────────────────────────────────────────

void blinkLed(int times, int ms = 120) {
    for (int i = 0; i < times; i++) {
        digitalWrite(LED_PIN, LOW);
        delay(ms);
        digitalWrite(LED_PIN, HIGH);
        delay(ms);
    }
}

bool initScd41() {
    uint16_t err;
    char     errMsg[64];

    scd4x.begin(Wire);

    err = scd4x.stopPeriodicMeasurement();
    if (err) {
        errorToString(err, errMsg, sizeof(errMsg));
        Serial.printf("[SCD41] stopPeriodicMeasurement: %s\n", errMsg);
    }
    delay(500);

    err = scd4x.setTemperatureOffset(TEMP_OFFSET_C);
    if (err) {
        errorToString(err, errMsg, sizeof(errMsg));
        Serial.printf("[SCD41] setTemperatureOffset: %s\n", errMsg);
    } else {
        Serial.printf("[SCD41] Temperature offset: %.1f C\n", TEMP_OFFSET_C);
    }

    // Save offset to EEPROM so it survives reboots.
    // EEPROM has ~2000 write cycles — only written when offset value changes.
    err = scd4x.persistSettings();
    if (err) {
        errorToString(err, errMsg, sizeof(errMsg));
        Serial.printf("[SCD41] persistSettings: %s\n", errMsg);
    } else {
        Serial.println("[SCD41] Settings persisted to EEPROM");
    }

    err = scd4x.startPeriodicMeasurement();
    if (err) {
        errorToString(err, errMsg, sizeof(errMsg));
        Serial.printf("[SCD41] startPeriodicMeasurement: %s\n", errMsg);
        return false;
    }

    Serial.println("[SCD41] Periodic measurement started");
    return true;
}

void connectWifi() {
    WiFi.mode(WIFI_STA);
    for (int i = 0; i < WIFI_NETWORK_COUNT; i++) {
        wifiMulti.addAP(WIFI_SSIDS[i], WIFI_PASSWORDS[i]);
        Serial.printf("[WiFi] Added network: %s\n", WIFI_SSIDS[i]);
    }

    Serial.print("[WiFi] Connecting");
    while (wifiMulti.run() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }

    Serial.printf("\n[WiFi] Connected to: %s\n", WiFi.SSID().c_str());
    Serial.printf("[WiFi] IP address:   %s\n", WiFi.localIP().toString().c_str());
}

void startMdns() {
    if (!MDNS.begin(MDNS_HOSTNAME)) {
        Serial.println("[mDNS] Failed to start");
        return;
    }
    MDNS.addService("http", "tcp", HTTP_PORT);
    Serial.printf("[mDNS] Reachable at http://%s.local/\n", MDNS_HOSTNAME);
}

// ── HTTP handlers ─────────────────────────────────────────

void handleData() {
    if (!checkAuth()) return;

    if (!latest.valid) {
        server.send(503, "application/json", "{\"error\":\"no reading yet\"}");
        return;
    }

    char buf[256];
    snprintf(buf, sizeof(buf),
        "{"
          "\"sensor_id\":%d,"
          "\"sensor_name\":\"%s\","
          "\"co2\":%.0f,"
          "\"temperature\":%.1f,"
          "\"humidity\":%.1f"
        "}",
        SENSOR_ID, SENSOR_NAME,
        latest.co2, latest.temperature, latest.humidity
    );

    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(200, "application/json", buf);
}

void handleRoot() {
    if (isRateLimited(server.client().remoteIP())) {
        server.send(429, "text/plain", "too many requests");
        return;
    }
    String html =
        "<!DOCTYPE html><html><head>"
        "<meta charset='utf-8'>"
        "<meta http-equiv='refresh' content='10'>"
        "<title>" SENSOR_NAME "</title>"
        "<style>body{font-family:monospace;padding:2em;background:#111;color:#eee}"
        "h1{color:#f59e0b} .val{font-size:2em;color:#22c55e}"
        ".ip{color:#555;font-size:0.8em}</style>"
        "</head><body>"
        "<h1>" SENSOR_NAME "</h1>";

    if (latest.valid) {
        html += "<p>CO&#8322; &nbsp;<span class='val'>" + String((int)latest.co2) + " ppm</span></p>";
        html += "<p>Temp &nbsp;<span class='val'>" + String(latest.temperature, 1) + " &deg;C</span></p>";
        html += "<p>RH &nbsp;&nbsp;<span class='val'>" + String(latest.humidity, 1) + " %</span></p>";
    } else {
        html += "<p>Waiting for first reading...</p>";
    }

    html += "<p class='ip'>Network: " + WiFi.SSID() + " &nbsp;|&nbsp; IP: " + WiFi.localIP().toString() + "</p>";
    html += "<p class='ip'>Auto-refresh 10 s &nbsp;|&nbsp; "
            "<a href='/data' style='color:#60a5fa'>/data</a> JSON</p>"
            "</body></html>";

    server.send(200, "text/html", html);
}

// ── Setup & Loop ──────────────────────────────────────────

void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("\n=== SCD41 Sensor Node ===");

    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);

    Wire.begin(PIN_SDA, PIN_SCL);

    if (!initScd41()) {
        Serial.println("[SCD41] Init failed — check wiring!");
        while (true) { blinkLed(5, 80); delay(500); }
    }

    connectWifi();
    startMdns();
    blinkLed(3);

    const char* headers[] = { "X-API-Key" };
    server.collectHeaders(headers, 1);

    server.on("/",     handleRoot);
    server.on("/data", handleData);
    server.begin();
    Serial.printf("[HTTP] Server on http://%s.local/ (%s)\n",
                  MDNS_HOSTNAME, WiFi.localIP().toString().c_str());
}

void loop() {
    server.handleClient();

    // Reconnect if WiFi drops
    if (wifiMulti.run() != WL_CONNECTED) {
        Serial.println("[WiFi] Connection lost, reconnecting...");
        delay(1000);
        return;
    }

    static unsigned long lastRead = 0;
    unsigned long now = millis();

    if (now - lastRead >= (unsigned long)MEASURE_INTERVAL_S * 1000UL) {
        lastRead = now;

        uint16_t err;
        char     errMsg[64];
        bool     dataReady = false;

        err = scd4x.getDataReadyFlag(dataReady);
        if (err) {
            errorToString(err, errMsg, sizeof(errMsg));
            Serial.printf("[SCD41] getDataReadyFlag: %s\n", errMsg);
            return;
        }

        if (!dataReady) {
            Serial.println("[SCD41] Data not ready yet");
            return;
        }

        uint16_t co2;
        float temp, hum;
        err = scd4x.readMeasurement(co2, temp, hum);
        if (err) {
            errorToString(err, errMsg, sizeof(errMsg));
            Serial.printf("[SCD41] readMeasurement: %s\n", errMsg);
            return;
        }

        // CO2: round to nearest 10 ppm
        latest.co2         = (float)(((int)round(co2 / 10.0)) * 10);
        // Temp & humidity: round to nearest 0.1
        latest.temperature = round(temp * 10.0f) / 10.0f;
        latest.humidity    = round(hum  * 10.0f) / 10.0f;
        latest.valid       = true;

        Serial.printf("[SCD41] CO2: %.0f ppm | Temp: %.1f C | RH: %.1f %%\n",
                      latest.co2, latest.temperature, latest.humidity);
        blinkLed(1);
    }
}
