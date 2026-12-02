// XIAO ESP32C3 + Seeed XIAO LOG (Logger HAT) feature showcase.
//
// Features shown:
//   - SHT40 temperature / humidity (+ serial number, heater pulse)
//   - BH1750 ambient light
//   - PCF8563 RTC: read/set time, VL (time lost) flag, countdown timer, INT on D0
//   - Deep sleep woken up by the RTC interrupt (D0 / GPIO2)
//   - Switchable sensor supply on D10
//   - Battery voltage through the divider on D1/A1
//
// UI: joins your Wi-Fi (include/secrets.h) -> http://xiao-log.local or the printed IP.
//     If that fails it opens its own access point "XIAO-LOG" -> http://192.168.4.1
//     A serial console runs at 115200 baud (type 'h' for help).
#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

#include "web_ui.h"
#include "xiao_log.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef WIFI_SSID
#define WIFI_SSID ""
#define WIFI_PASS ""
#endif
#ifndef TZ_INFO
#define TZ_INFO "<+03>-3"  // POSIX TZ string, Turkey = UTC+3
#endif

static const char *AP_SSID = "XIAO-LOG";
static const char *AP_PASS = "xiaolog123";  // min. 8 characters
static const char *HOSTNAME = "xiao-log";
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 15000;

static constexpr uint32_t SAMPLE_PERIOD_MS = 2000;
static constexpr size_t HISTORY_LEN = 150;  // 5 minutes at 2 s

WebServer server(80);

RTC_DATA_ATTR static uint32_t bootCount = 0;

struct Reading {
  float temp = NAN, hum = NAN, lux = NAN, vbat = NAN;
};

static Reading latest;
static Reading history[HISTORY_LEN];
static size_t histHead = 0, histCount = 0;
static uint32_t readErrors = 0;
static uint32_t shtSerialNo = 0;
static String wakeCause;
static volatile uint32_t rtcIntCount = 0;
static volatile bool rtcIntPending = false;
static bool staMode = false;
static bool ntpSynced = false;

// ============================================================ helpers

static void IRAM_ATTR onRtcInt() {
  rtcIntCount = rtcIntCount + 1;
  rtcIntPending = true;
}

static uint32_t toEpoch(const xlog::DateTime &dt) {
  // Days from civil (Howard Hinnant), valid for the PCF8563 range 2000-2099.
  int y = dt.year - (dt.month <= 2);
  int era = y / 400;
  unsigned yoe = y - era * 400;
  unsigned doy = (153 * (dt.month + (dt.month > 2 ? -3 : 9)) + 2) / 5 + dt.day - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t days = (int64_t)era * 146097 + doe - 719468;
  return days * 86400 + dt.hour * 3600 + dt.minute * 60 + dt.second;
}

static void setRtcFromBuildTime() {
  // __DATE__ = "Dec  2 2026", __TIME__ = "18:30:00"
  static const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = {0};
  int d, y, hh, mm, ss;
  sscanf(__DATE__, "%3s %d %d", mon, &d, &y);
  sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
  uint8_t m = (strstr(months, mon) - months) / 3 + 1;
  xlog::DateTime dt{(uint16_t)y, m, (uint8_t)d, xlog::dayOfWeek(y, m, d),
                    (uint8_t)hh, (uint8_t)mm, (uint8_t)ss};
  xlog::rtcWrite(dt);
  Serial.printf("RTC time was lost, set to build time %s\n", xlog::formatDateTime(dt).c_str());
}

static String describeWake() {
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_GPIO: return "RTC interrupt (D0)";
    case ESP_SLEEP_WAKEUP_TIMER: return "ESP timer";
    case ESP_SLEEP_WAKEUP_UNDEFINED: return "power-on / reset";
    default: return "other (" + String((int)esp_sleep_get_wakeup_cause()) + ")";
  }
}

static void sampleSensors() {
  Reading r;
  if (xlog::sensorPower()) {
    if (!xlog::shtRead(r.temp, r.hum)) readErrors++;
    if (!xlog::bhRead(r.lux)) readErrors++;
    r.vbat = xlog::readBattery();
  }
  latest = r;
  history[histHead] = r;
  histHead = (histHead + 1) % HISTORY_LEN;
  if (histCount < HISTORY_LEN) histCount++;
}

static void enterDeepSleep(uint32_t seconds) {
  Serial.printf("Deep sleep: RTC will wake the board in ~%lu s\n", (unsigned long)seconds);
  Serial.flush();
  xlog::rtcStopTimer();
  if (!xlog::rtcStartTimer(seconds)) {
    Serial.println("Could not program the RTC timer, sleep aborted");
    return;
  }
  WiFi.mode(WIFI_OFF);
  detachInterrupt(xlog::PIN_RTC_INT);

  // Cut sensor power and keep D10 low during sleep.
  xlog::setSensorPower(false);
  gpio_hold_en((gpio_num_t)xlog::PIN_SENSOR_PWR);
  gpio_deep_sleep_hold_en();

  // INT is open drain and active low; IDF enables the internal pull-up for LOW wake-up.
  esp_deep_sleep_enable_gpio_wakeup(1ULL << xlog::PIN_RTC_INT, ESP_GPIO_WAKEUP_GPIO_LOW);
  esp_deep_sleep_start();
}

static void appendJsonNum(String &s, const char *key, float v, int digits) {
  s += '"';
  s += key;
  s += "\":";
  s += isnan(v) ? String("null") : String(v, digits);
  s += ',';
}

// ============================================================ JSON API

static String statusJson() {
  String s;
  s.reserve(700);
  s += '{';
  appendJsonNum(s, "temp", latest.temp, 2);
  appendJsonNum(s, "hum", latest.hum, 2);
  appendJsonNum(s, "lux", latest.lux, 1);
  appendJsonNum(s, "vbat", latest.vbat, 3);
  appendJsonNum(s, "cpuTemp", temperatureRead(), 1);

  xlog::DateTime dt;
  bool valid = false;
  if (xlog::rtcRead(dt, valid)) {
    s += "\"rtc\":\"" + xlog::formatDateTime(dt) + "\",\"rtcEpoch\":" + String(toEpoch(dt)) + ',';
  } else {
    s += "\"rtc\":null,\"rtcEpoch\":null,";
  }
  s += "\"rtcValid\":" + String(valid ? "true" : "false") + ',';

  uint8_t tv = 0;
  bool tmin = false, ton = false;
  xlog::rtcTimerRemaining(tv, tmin, ton);
  s += "\"timerOn\":" + String(ton ? "true" : "false") + ",\"timerVal\":" + String(tv) +
       ",\"timerMin\":" + String(tmin ? "true" : "false") + ',';
  s += "\"ctrl2\":" + String(xlog::rtcControl2()) + ',';
  s += "\"intLow\":" + String(xlog::rtcIntAsserted() ? "true" : "false") + ',';
  s += "\"intCount\":" + String(rtcIntCount) + ',';
  s += "\"power\":" + String(xlog::sensorPower() ? "true" : "false") + ',';

  uint8_t found[16];
  uint8_t n = xlog::scanI2C(found, sizeof(found));
  s += "\"i2c\":[";
  for (uint8_t i = 0; i < n; i++) s += (i ? "," : "") + String(found[i]);
  s += "],";

  char sn[12];
  snprintf(sn, sizeof(sn), "%08lX", (unsigned long)shtSerialNo);
  s += "\"shtSerial\":" + (shtSerialNo ? "\"" + String(sn) + "\"" : String("null")) + ',';
  s += "\"wake\":\"" + wakeCause + "\",\"boots\":" + String(bootCount) + ',';
  s += "\"uptime\":" + String(millis() / 1000) + ",\"heap\":" + String(ESP.getFreeHeap()) + ',';
  s += "\"net\":\"" + String(staMode ? "Wi-Fi: " + WiFi.SSID() : "Access point") + "\",";
  s += "\"ip\":\"" + (staMode ? WiFi.localIP() : WiFi.softAPIP()).toString() + "\",";
  s += "\"rssi\":" + (staMode ? String(WiFi.RSSI()) : String("null")) + ',';
  s += "\"ntp\":" + String(ntpSynced ? "true" : "false") + ',';
  s += "\"clients\":" + String(WiFi.softAPgetStationNum()) + ",\"errors\":" + String(readErrors);
  s += '}';
  return s;
}

static String historyJson() {
  String t = "[", h = "[", l = "[", v = "[";
  size_t start = (histHead + HISTORY_LEN - histCount) % HISTORY_LEN;
  for (size_t i = 0; i < histCount; i++) {
    const Reading &r = history[(start + i) % HISTORY_LEN];
    const char *sep = i ? "," : "";
    t += sep + (isnan(r.temp) ? String("null") : String(r.temp, 2));
    h += sep + (isnan(r.hum) ? String("null") : String(r.hum, 1));
    l += sep + (isnan(r.lux) ? String("null") : String(r.lux, 1));
    v += sep + (isnan(r.vbat) ? String("null") : String(r.vbat, 3));
  }
  return "{\"t\":" + t + "],\"h\":" + h + "],\"l\":" + l + "],\"v\":" + v + "]}";
}

// ============================================================ actions (web + serial)

static String doPower(bool on) {
  xlog::setSensorPower(on);
  if (on && !shtSerialNo) xlog::shtSerial(shtSerialNo);
  return on ? "Sensor supply ON" : "Sensor supply OFF (D10 low)";
}

static String doTimer(uint32_t s) {
  if (s == 0) {
    xlog::rtcStopTimer();
    return "RTC timer stopped";
  }
  s = constrain(s, 1u, 255u);
  xlog::rtcStartTimer(s);
  return "RTC periodic interrupt every " + String(s) + " s";
}

static String doHeater() {
  if (!xlog::sensorPower()) return "Turn sensor power on first";
  float t, h;
  if (!xlog::shtHeater(t, h)) return "Heater command failed";
  return "Heater pulse done, reading at end: " + String(t, 1) + " C / " + String(h, 1) + " %";
}

static String doSetEpoch(uint32_t epoch) {
  if (epoch < 946684800UL) return "Invalid epoch";  // before 2000-01-01
  return xlog::rtcSetFromEpoch(epoch) ? "RTC synchronised" : "RTC write failed";
}

// ============================================================ web server

static bool connectStation() {
  if (strlen(WIFI_SSID) == 0) {
    Serial.println("No Wi-Fi credentials in include/secrets.h");
    return false;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.printf("Connecting to '%s'", WIFI_SSID);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONNECT_TIMEOUT_MS) {
    delay(250);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi connection failed, falling back to access point");
    WiFi.disconnect(true);
    return false;
  }
  WiFi.setAutoReconnect(true);
  configTzTime(TZ_INFO, "pool.ntp.org", "time.google.com");
  return true;
}

// Copy NTP time into the RTC once it is available (RTC keeps local time).
static void syncRtcFromNtp() {
  if (ntpSynced || !staMode) return;
  static uint32_t lastTry = 0;
  if (millis() - lastTry < 1000) return;
  lastTry = millis();
  struct tm t;
  if (!getLocalTime(&t, 0) || t.tm_year < 124) return;
  xlog::DateTime dt{(uint16_t)(t.tm_year + 1900), (uint8_t)(t.tm_mon + 1), (uint8_t)t.tm_mday,
                    (uint8_t)t.tm_wday,           (uint8_t)t.tm_hour,      (uint8_t)t.tm_min,
                    (uint8_t)t.tm_sec};
  if (xlog::rtcWrite(dt)) {
    ntpSynced = true;
    Serial.printf("RTC synchronised from NTP: %s\n", xlog::formatDateTime(dt).c_str());
  }
}

static void setupWeb() {
  staMode = connectStation();
  if (!staMode) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);  // less self-heating near the SHT40
  }
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);

  server.on("/", [] { server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/api/status", [] { server.send(200, "application/json", statusJson()); });
  server.on("/api/history", [] { server.send(200, "application/json", historyJson()); });
  server.on("/api/power", [] { server.send(200, "text/plain", doPower(server.arg("on") == "1")); });
  server.on("/api/timer", [] { server.send(200, "text/plain", doTimer(server.arg("s").toInt())); });
  server.on("/api/heater", [] { server.send(200, "text/plain", doHeater()); });
  server.on("/api/rtc", [] {
    server.send(200, "text/plain", doSetEpoch(strtoul(server.arg("epoch").c_str(), nullptr, 10)));
  });
  server.on("/api/sleep", [] {
    uint32_t s = constrain(server.arg("s").toInt(), 5L, 255L * 60L);
    server.send(200, "text/plain", "Going to deep sleep for ~" + String(s) + " s");
    delay(300);
    enterDeepSleep(s);
  });
  server.begin();
  if (staMode) {
    Serial.printf("Connected to '%s' -> http://%s or http://%s.local\n", WIFI_SSID,
                  WiFi.localIP().toString().c_str(), HOSTNAME);
  } else {
    Serial.printf("Wi-Fi AP '%s' (password '%s') -> http://%s\n", AP_SSID, AP_PASS,
                  WiFi.softAPIP().toString().c_str());
  }
}

// ============================================================ serial console

static void printHelp() {
  Serial.println(
      "\nCommands:\n"
      "  h               help\n"
      "  s               status (JSON)\n"
      "  i               I2C scan\n"
      "  p 0|1           sensor supply off/on (D10)\n"
      "  t YYYY-MM-DD HH:MM:SS   set RTC time\n"
      "  r N             RTC periodic interrupt every N s (0 = stop)\n"
      "  x               SHT40 heater pulse\n"
      "  d N             deep sleep N seconds, woken by RTC on D0");
}

static void handleSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') {
      line += c;
      continue;
    }
    line.trim();
    if (!line.length()) continue;
    char cmd = line[0];
    String arg = line.substring(1);
    arg.trim();
    line = "";

    switch (cmd) {
      case 'h': printHelp(); break;
      case 's': Serial.println(statusJson()); break;
      case 'i': {
        uint8_t f[16];
        uint8_t n = xlog::scanI2C(f, sizeof(f));
        Serial.printf("%u device(s):", n);
        for (uint8_t k = 0; k < n; k++) Serial.printf(" 0x%02X", f[k]);
        Serial.println();
        break;
      }
      case 'p': Serial.println(doPower(arg.toInt() != 0)); break;
      case 'r': Serial.println(doTimer(arg.toInt())); break;
      case 'x': Serial.println(doHeater()); break;
      case 'd': enterDeepSleep(max(5L, arg.toInt())); break;
      case 't': {
        int y, mo, d, hh, mi, ss;
        if (sscanf(arg.c_str(), "%d-%d-%d %d:%d:%d", &y, &mo, &d, &hh, &mi, &ss) == 6) {
          xlog::DateTime dt{(uint16_t)y, (uint8_t)mo, (uint8_t)d, xlog::dayOfWeek(y, mo, d),
                            (uint8_t)hh, (uint8_t)mi, (uint8_t)ss};
          Serial.println(xlog::rtcWrite(dt) ? "RTC set" : "RTC write failed");
        } else {
          Serial.println("Format: t 2026-12-02 18:30:00");
        }
        break;
      }
      default: Serial.println("Unknown command, 'h' for help");
    }
  }
}

// ============================================================ setup / loop

void setup() {
  Serial.begin(115200);
  delay(1500);  // give USB-CDC time to enumerate

  // Release the pad hold that was set before deep sleep.
  gpio_deep_sleep_hold_dis();
  gpio_hold_dis((gpio_num_t)xlog::PIN_SENSOR_PWR);

  bootCount++;
  wakeCause = describeWake();
  Serial.printf("\n=== XIAO LOG showcase === boot #%lu, wake-up: %s\n", (unsigned long)bootCount,
                wakeCause.c_str());

  xlog::begin();

  if (!xlog::rtcPresent()) {
    Serial.println("PCF8563 not found on I2C!");
  } else {
    // Release INT (it stays low until TF is cleared) and stop the sleep timer.
    xlog::rtcStopTimer();
    xlog::DateTime dt;
    bool valid;
    if (xlog::rtcRead(dt, valid) && !valid) setRtcFromBuildTime();
  }

  xlog::shtSerial(shtSerialNo);
  attachInterrupt(xlog::PIN_RTC_INT, onRtcInt, FALLING);

  delay(130);  // first BH1750 conversion
  sampleSensors();
  setupWeb();
  printHelp();
}

void loop() {
  server.handleClient();
  handleSerial();
  syncRtcFromNtp();

  if (rtcIntPending) {
    rtcIntPending = false;
    xlog::rtcAckTimer();  // clear TF so INT goes high again for the next period
    xlog::DateTime dt;
    bool valid;
    xlog::rtcRead(dt, valid);
    Serial.printf("RTC interrupt #%lu at %s\n", (unsigned long)rtcIntCount,
                  xlog::formatDateTime(dt).c_str());
  }

  static uint32_t lastSample = 0;
  if (millis() - lastSample >= SAMPLE_PERIOD_MS) {
    lastSample = millis();
    sampleSensors();
  }
}
