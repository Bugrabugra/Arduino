#include "xiao_log.h"

namespace xlog {

static bool g_power = false;

// ============================================================ helpers

static bool writeBytes(uint8_t addr, const uint8_t *data, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(data, len);
  return Wire.endTransmission() == 0;
}

static bool writeCmd(uint8_t addr, uint8_t cmd) { return writeBytes(addr, &cmd, 1); }

static bool readBytes(uint8_t addr, uint8_t *buf, size_t len) {
  if (Wire.requestFrom(addr, (uint8_t)len) != len) return false;
  for (size_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}

static bool readReg(uint8_t addr, uint8_t reg, uint8_t *buf, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  return readBytes(addr, buf, len);
}

static bool writeReg(uint8_t addr, uint8_t reg, uint8_t value) {
  uint8_t b[2] = {reg, value};
  return writeBytes(addr, b, 2);
}

static uint8_t bcd2dec(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
static uint8_t dec2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

// ============================================================ power / bus

void begin() {
  pinMode(PIN_SENSOR_PWR, OUTPUT);
  pinMode(PIN_RTC_INT, INPUT_PULLUP);  // INT is open drain, HAT has no pull-up
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT, ADC_11db);
  Wire.begin(SDA, SCL);
  Wire.setClock(100000);
  setSensorPower(true);
}

void setSensorPower(bool on) {
  digitalWrite(PIN_SENSOR_PWR, on ? HIGH : LOW);
  g_power = on;
  if (on) {
    delay(5);  // SHT40 needs ~1 ms, BH1750 a few ms after VDD rises
    bhStart();
  }
}

bool sensorPower() { return g_power; }

uint8_t scanI2C(uint8_t *found, uint8_t maxFound) {
  uint8_t n = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0 && n < maxFound) found[n++] = a;
  }
  return n;
}

// ============================================================ SHT40

static uint8_t crc8(const uint8_t *data, int len) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
  }
  return crc;
}

static bool shtCommand(uint8_t cmd, uint16_t waitMs, uint16_t &w0, uint16_t &w1) {
  if (!writeCmd(ADDR_SHT40, cmd)) return false;
  delay(waitMs);
  uint8_t b[6];
  if (!readBytes(ADDR_SHT40, b, 6)) return false;
  if (crc8(b, 2) != b[2] || crc8(b + 3, 2) != b[5]) return false;
  w0 = (b[0] << 8) | b[1];
  w1 = (b[3] << 8) | b[4];
  return true;
}

static void shtConvert(uint16_t rawT, uint16_t rawH, float &t, float &h) {
  t = -45.0f + 175.0f * rawT / 65535.0f;
  h = constrain(-6.0f + 125.0f * rawH / 65535.0f, 0.0f, 100.0f);
}

bool shtRead(float &tempC, float &humRH) {
  uint16_t t, h;
  if (!shtCommand(0xFD, 10, t, h)) return false;  // high precision
  shtConvert(t, h, tempC, humRH);
  return true;
}

bool shtSerial(uint32_t &serial) {
  uint16_t a, b;
  if (!shtCommand(0x89, 2, a, b)) return false;
  serial = ((uint32_t)a << 16) | b;
  return true;
}

bool shtHeater(float &tempC, float &humRH) {
  uint16_t t, h;
  if (!shtCommand(0x39, 1110, t, h)) return false;  // 200 mW for 1 s
  shtConvert(t, h, tempC, humRH);
  return true;
}

// ============================================================ BH1750

bool bhStart() {
  return writeCmd(ADDR_BH1750, 0x01) &&  // power on
         writeCmd(ADDR_BH1750, 0x07) &&  // reset data register
         writeCmd(ADDR_BH1750, 0x10);    // continuous high-res mode (1 lx, 120 ms)
}

bool bhRead(float &lux) {
  uint8_t b[2];
  if (!readBytes(ADDR_BH1750, b, 2)) return false;
  lux = ((b[0] << 8) | b[1]) / 1.2f;
  return true;
}

// ============================================================ battery

float readBattery() {
  if (!g_power) return NAN;
  uint32_t sum = 0;
  const int samples = 16;
  for (int i = 0; i < samples; i++) sum += analogReadMilliVolts(PIN_VBAT);
  return (sum / (float)samples) * 2.0f / 1000.0f;  // 100k/100k divider
}

// ============================================================ PCF8563

bool rtcPresent() {
  Wire.beginTransmission(ADDR_PCF8563);
  return Wire.endTransmission() == 0;
}

bool rtcRead(DateTime &dt, bool &valid) {
  uint8_t r[7];
  if (!readReg(ADDR_PCF8563, 0x02, r, 7)) return false;
  valid = !(r[0] & 0x80);
  dt.second = bcd2dec(r[0] & 0x7F);
  dt.minute = bcd2dec(r[1] & 0x7F);
  dt.hour = bcd2dec(r[2] & 0x3F);
  dt.day = bcd2dec(r[3] & 0x3F);
  dt.weekday = r[4] & 0x07;
  dt.month = bcd2dec(r[5] & 0x1F);
  dt.year = 2000 + bcd2dec(r[6]);
  return true;
}

bool rtcWrite(const DateTime &dt) {
  uint8_t b[8] = {
      0x02,
      dec2bcd(dt.second),  // writing seconds also clears the VL flag
      dec2bcd(dt.minute),
      dec2bcd(dt.hour),
      dec2bcd(dt.day),
      (uint8_t)(dt.weekday & 0x07),
      dec2bcd(dt.month),
      dec2bcd(dt.year % 100),
  };
  return writeReg(ADDR_PCF8563, 0x00, 0x00) &&  // make sure the clock runs
         writeBytes(ADDR_PCF8563, b, sizeof(b));
}

uint8_t dayOfWeek(uint16_t y, uint8_t m, uint8_t d) {
  static const uint8_t t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

bool rtcSetFromEpoch(uint32_t epoch) {
  time_t t = epoch;
  struct tm tmv;
  gmtime_r(&t, &tmv);
  DateTime dt{(uint16_t)(tmv.tm_year + 1900), (uint8_t)(tmv.tm_mon + 1), (uint8_t)tmv.tm_mday,
              (uint8_t)tmv.tm_wday,           (uint8_t)tmv.tm_hour,      (uint8_t)tmv.tm_min,
              (uint8_t)tmv.tm_sec};
  return rtcWrite(dt);
}

uint8_t rtcControl2() {
  uint8_t v = 0;
  readReg(ADDR_PCF8563, 0x01, &v, 1);
  return v;
}

bool rtcStartTimer(uint32_t seconds) {
  if (seconds == 0) return false;
  uint8_t td, count;
  if (seconds <= 255) {
    td = 0x02;  // 1 Hz
    count = seconds;
  } else {
    td = 0x03;  // 1/60 Hz
    count = (uint8_t)min<uint32_t>((seconds + 59) / 60, 255);
  }
  // Keep AIE, clear TF + AF, enable TIE, level mode (TI_TP = 0).
  uint8_t ctrl2 = (rtcControl2() & 0x02) | 0x01;
  return writeReg(ADDR_PCF8563, 0x0E, td) &&           // timer off while loading
         writeReg(ADDR_PCF8563, 0x0F, count) &&
         writeReg(ADDR_PCF8563, 0x01, ctrl2) &&
         writeReg(ADDR_PCF8563, 0x0E, 0x80 | td);       // TE = 1
}

bool rtcStopTimer() {
  uint8_t ctrl2 = rtcControl2() & 0x02;  // keep AIE only, clear TF/AF/TIE
  return writeReg(ADDR_PCF8563, 0x0E, 0x03) && writeReg(ADDR_PCF8563, 0x01, ctrl2);
}

bool rtcAckTimer() {
  uint8_t ctrl2 = rtcControl2() & ~0x04 & 0x1F;  // clear TF, keep the rest
  return writeReg(ADDR_PCF8563, 0x01, ctrl2 | 0x08);  // writing 1 to AF leaves it unchanged
}

bool rtcTimerRemaining(uint8_t &value, bool &minutes, bool &enabled) {
  uint8_t r[2];
  if (!readReg(ADDR_PCF8563, 0x0E, r, 2)) return false;
  enabled = r[0] & 0x80;
  minutes = (r[0] & 0x03) == 0x03;
  value = r[1];
  return true;
}

bool rtcIntAsserted() { return digitalRead(PIN_RTC_INT) == LOW; }

String formatDateTime(const DateTime &dt) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u", dt.year, dt.month, dt.day, dt.hour,
           dt.minute, dt.second);
  return String(buf);
}

}  // namespace xlog
