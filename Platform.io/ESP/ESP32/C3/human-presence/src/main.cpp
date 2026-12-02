// Test sketch for Seeed "24GHz mmWave Sensor for XIAO - Human Static Presence"
// stacked on a Seeed XIAO ESP32C3, with a live Wi-Fi web UI.
//
// Wiring (from the module schematic, when stacked on the XIAO):
//   Module TX  -> XIAO D2 (GPIO4)  = ESP32 RX
//   Module RX  -> XIAO D3 (GPIO5)  = ESP32 TX
//   Module OUT -> XIAO D10 (GPIO10) HIGH while presence is detected
// The module speaks the HLK LD2410 protocol at 256000 baud.
//
// Wi-Fi: joins the network in include/secrets.h (copy secrets.example.h).
// If that fails, it opens its own access point. Then browse to
// http://xiao-presence.local or the IP printed on the serial monitor.
//   GET /            live page
//   GET /api/status  JSON snapshot
//
// Serial monitor commands (115200 baud):
//   c : print radar configuration
//   v : print firmware version
//   r : restart the radar
//   e : toggle radar engineering mode

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <ld2410.h>

#include "web_ui.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef WIFI_SSID
#define WIFI_SSID ""
#define WIFI_PASS ""
#endif

static constexpr int RADAR_RX_PIN = D2;
static constexpr int RADAR_TX_PIN = D3;
static constexpr int RADAR_OUT_PIN = D10;
static constexpr uint32_t RADAR_BAUD = 256000;
static constexpr uint32_t PRINT_INTERVAL_MS = 1000;

static const char *HOSTNAME = "xiao-presence";
static const char *AP_SSID = "XIAO-Presence";
static const char *AP_PASS = "presence123";  // min 8 chars
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 15000;

ld2410 radar;
HardwareSerial &radarSerial = Serial1;
WebServer server(80);

bool engineeringMode = false;
bool staMode = false;
uint32_t lastPrint = 0;

// Presence edge tracking, shared by serial log and web UI
bool lastPresence = false;
uint32_t stateSince = 0;

// ---------- Radar helpers ----------

void printFirmware() {
  if (radar.requestFirmwareVersion()) {
    Serial.printf("Firmware: v%u.%02u.%08lX\n", radar.firmware_major_version,
                  radar.firmware_minor_version,
                  (unsigned long)radar.firmware_bugfix_version);
  } else {
    Serial.println("Firmware: request failed");
  }
}

void printConfig() {
  if (!radar.requestCurrentConfiguration()) {
    Serial.println("Config: request failed");
    return;
  }
  Serial.printf("Max gate: %u, max moving gate: %u, max stationary gate: %u\n",
                radar.max_gate, radar.max_moving_gate, radar.max_stationary_gate);
  Serial.printf("No-one timeout: %u s\n", radar.sensor_idle_time);
  Serial.println("Gate | Dist(cm) | Move sens | Static sens");
  for (uint8_t g = 0; g <= radar.max_gate; g++) {
    // Each gate is 0.75 m wide
    Serial.printf("%4u | %3u-%3u  | %9u | %11u\n", g, g * 75, (g + 1) * 75,
                  radar.motion_sensitivity[g], radar.stationary_sensitivity[g]);
  }
}

void handleCommand(char c) {
  switch (c) {
    case 'c': printConfig(); break;
    case 'v': printFirmware(); break;
    case 'r':
      Serial.println(radar.requestRestart() ? "Restarting radar..." : "Restart failed");
      break;
    case 'e':
      engineeringMode = !engineeringMode;
      if (engineeringMode) {
        Serial.println(radar.requestStartEngineeringMode() ? "Engineering mode ON"
                                                           : "Engineering mode request failed");
      } else {
        Serial.println(radar.requestEndEngineeringMode() ? "Engineering mode OFF"
                                                         : "Engineering mode request failed");
      }
      break;
    default: break;
  }
}

// ---------- Wi-Fi / web ----------

bool connectStation() {
  if (strlen(WIFI_SSID) == 0) {
    Serial.println("No Wi-Fi credentials in include/secrets.h");
    return false;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.printf("Connecting to %s", WIFI_SSID);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONNECT_TIMEOUT_MS) {
    radar.read();  // keep draining the radar UART while waiting
    delay(50);
    if ((millis() - t0) % 1000 < 50) Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi connect failed");
    WiFi.disconnect(true);
    return false;
  }
  WiFi.setAutoReconnect(true);
  return true;
}

void handleStatus() {
  bool connected = radar.isConnected();
  bool presence = connected && radar.presenceDetected();
  bool moving = connected && radar.movingTargetDetected();
  bool stationary = connected && radar.stationaryTargetDetected();

  String s;
  s.reserve(384);
  s += "{\"connected\":" + String(connected ? "true" : "false");
  s += ",\"presence\":" + String(presence ? "true" : "false");
  s += ",\"moving\":" + String(moving ? "true" : "false");
  s += ",\"moving_cm\":" + String(moving ? radar.movingTargetDistance() : 0);
  s += ",\"moving_energy\":" + String(moving ? radar.movingTargetEnergy() : 0);
  s += ",\"stationary\":" + String(stationary ? "true" : "false");
  s += ",\"stationary_cm\":" + String(stationary ? radar.stationaryTargetDistance() : 0);
  s += ",\"stationary_energy\":" + String(stationary ? radar.stationaryTargetEnergy() : 0);
  // Nearest target distance (library exposes moving/stationary separately)
  uint16_t nearest = 0;
  if (moving) nearest = radar.movingTargetDistance();
  if (stationary && (!nearest || radar.stationaryTargetDistance() < nearest))
    nearest = radar.stationaryTargetDistance();
  s += ",\"nearest_cm\":" + String(nearest);
  s += ",\"out\":" + String(digitalRead(RADAR_OUT_PIN));
  s += ",\"since_s\":" + String((millis() - stateSince) / 1000);
  s += ",\"uptime_s\":" + String(millis() / 1000);
  s += ",\"net\":\"" + String(staMode ? "Wi-Fi: " + WiFi.SSID() : "Access point") + "\"";
  s += ",\"ip\":\"" + (staMode ? WiFi.localIP() : WiFi.softAPIP()).toString() + "\"";
  s += ",\"rssi\":" + (staMode ? String(WiFi.RSSI()) : String("null"));
  s += "}";
  server.send(200, "application/json", s);
}

void setupNetwork() {
  staMode = connectStation();
  if (!staMode) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
  }
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);

  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/api/status", HTTP_GET, handleStatus);
  server.onNotFound([] { server.send(404, "text/plain", "Not found"); });
  server.begin();

  if (staMode) {
    Serial.printf("Web UI: http://%s  (http://%s.local)\n",
                  WiFi.localIP().toString().c_str(), HOSTNAME);
  } else {
    Serial.printf("AP '%s' (pass '%s') -> http://%s\n", AP_SSID, AP_PASS,
                  WiFi.softAPIP().toString().c_str());
  }
}

// ---------- Main ----------

void setup() {
  Serial.begin(115200);
  delay(2000);  // give USB CDC time to enumerate
  Serial.println("\n=== XIAO ESP32C3 + 24GHz mmWave presence test ===");

  pinMode(RADAR_OUT_PIN, INPUT);

  radarSerial.begin(RADAR_BAUD, SERIAL_8N1, RADAR_RX_PIN, RADAR_TX_PIN);
  delay(500);

  if (radar.begin(radarSerial)) {
    Serial.println("Radar connected");
    printFirmware();
    printConfig();
  } else {
    Serial.println("Radar NOT responding - check stacking / power (needs >200 mA)");
  }

  setupNetwork();
  stateSince = millis();
  Serial.println("Commands: c=config, v=firmware, r=restart, e=engineering mode");
}

void loop() {
  radar.read();  // must be called often to parse incoming frames
  server.handleClient();

  while (Serial.available()) handleCommand((char)Serial.read());

  bool presence = radar.isConnected() && radar.presenceDetected();
  if (presence != lastPresence) {
    lastPresence = presence;
    stateSince = millis();
    Serial.println(presence ? ">>> Presence detected" : "<<< Presence cleared");
  }

  if (millis() - lastPrint < PRINT_INTERVAL_MS) return;
  lastPrint = millis();

  int outPin = digitalRead(RADAR_OUT_PIN);

  if (!radar.isConnected()) {
    Serial.printf("[OUT=%d] No data from radar\n", outPin);
    return;
  }

  if (!presence) {
    Serial.printf("[OUT=%d] No presence\n", outPin);
    return;
  }

  Serial.printf("[OUT=%d] PRESENCE", outPin);
  if (radar.movingTargetDetected()) {
    Serial.printf(" | moving: %u cm (energy %u)", radar.movingTargetDistance(),
                  radar.movingTargetEnergy());
  }
  if (radar.stationaryTargetDetected()) {
    Serial.printf(" | stationary: %u cm (energy %u)", radar.stationaryTargetDistance(),
                  radar.stationaryTargetEnergy());
  }
  Serial.println();
}
