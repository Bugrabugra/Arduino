// Minimal drivers for the Seeed XIAO LOG (Logger HAT) V3.
//
// Hardware (from the V3 schematic, potblitd/XIAO-log):
//   D4/SDA (GPIO6), D5/SCL (GPIO7) : I2C bus, 10k pull-ups to 3V3
//   D10 (GPIO10)                    : powers SHT40 + BH1750 + battery divider
//   D0  (GPIO2)                     : PCF8563 INT (open drain, no external pull-up)
//   D1/A1 (GPIO3)                   : battery voltage, 100k/100k divider (x2)
//   PCF8563 runs from 3V3 permanently (always-on RTC).
#pragma once

#include <Arduino.h>
#include <Wire.h>

namespace xlog {

constexpr uint8_t PIN_SENSOR_PWR = D10;
constexpr uint8_t PIN_RTC_INT = D0;
constexpr uint8_t PIN_VBAT = D1;

constexpr uint8_t ADDR_SHT40 = 0x44;
constexpr uint8_t ADDR_BH1750 = 0x23;
constexpr uint8_t ADDR_PCF8563 = 0x51;

// ---------------------------------------------------------------- power / bus
void begin();
void setSensorPower(bool on);
bool sensorPower();
uint8_t scanI2C(uint8_t *found, uint8_t maxFound);

// ---------------------------------------------------------------- SHT40
bool shtRead(float &tempC, float &humRH);
bool shtSerial(uint32_t &serial);
// Pulse the on-chip heater (200 mW, 1 s) to burn off condensation.
bool shtHeater(float &tempC, float &humRH);

// ---------------------------------------------------------------- BH1750
bool bhStart();  // power on + continuous high-res mode
bool bhRead(float &lux);

// ---------------------------------------------------------------- battery
// Returns battery voltage in volts. Divider is only powered while D10 is HIGH.
float readBattery();

// ---------------------------------------------------------------- PCF8563
struct DateTime {
  uint16_t year;
  uint8_t month, day, weekday, hour, minute, second;
};

bool rtcPresent();
// valid=false when the VL flag is set (oscillator stopped, time unreliable).
bool rtcRead(DateTime &dt, bool &valid);
bool rtcWrite(const DateTime &dt);
bool rtcSetFromEpoch(uint32_t epoch);  // UTC/local seconds since 1970
uint8_t rtcControl2();                 // raw control/status 2 register
// Start the countdown timer. seconds <= 255 uses the 1 Hz source,
// longer values use the 1/60 Hz source (rounded up to whole minutes).
bool rtcStartTimer(uint32_t seconds);
bool rtcStopTimer();       // disable timer + clear TF/TIE, releases INT
bool rtcAckTimer();        // clear TF only, timer keeps running (periodic INT)
bool rtcTimerRemaining(uint8_t &value, bool &minutes, bool &enabled);
bool rtcIntAsserted();     // INT pin is active low
String formatDateTime(const DateTime &dt);
uint8_t dayOfWeek(uint16_t y, uint8_t m, uint8_t d);  // 0 = Sunday

}  // namespace xlog
