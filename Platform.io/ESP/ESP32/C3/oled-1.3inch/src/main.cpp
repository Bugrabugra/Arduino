#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// 1.3" 128x64 4-pin I2C OLED, driven as SSD1306 (verified on hardware)
constexpr uint8_t SCREEN_WIDTH = 128;
constexpr uint8_t SCREEN_HEIGHT = 64;
constexpr uint8_t OLED_DEFAULT_ADDRESS = 0x3C;

// XIAO ESP32C3 default I2C pins: D4 = GPIO6 (SDA), D5 = GPIO7 (SCL)
constexpr uint8_t OLED_SDA = 6;
constexpr uint8_t OLED_SCL = 7;

constexpr uint8_t HEADER_HEIGHT = 20;
constexpr uint8_t BALL_RADIUS = 3;
constexpr uint32_t FRAME_DELAY_MS = 20;

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

struct Ball {
  int x, y, dx, dy;
};

Ball ball = {10, 35, 2, 1};
uint32_t frameCount = 0;

// Scan the I2C bus, log every responding device and return the OLED address (0 if none)
uint8_t findOledAddress() {
  Serial.println("I2C scan...");
  uint8_t oledAddress = 0;
  bool anyFound = false;

  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() != 0) continue;

    Serial.printf("  device at 0x%02X\n", addr);
    anyFound = true;
    if (addr == 0x3C || addr == 0x3D) oledAddress = addr;
  }

  if (!anyFound) Serial.println("  no device found - check wiring (VCC, GND, SDA=D4, SCL=D5)");
  return oledAddress;
}

void drawSplash(uint8_t address) {
  display.clearDisplay();
  display.drawRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, SSD1306_WHITE);
  display.setCursor(28, 12);
  display.print("XIAO ESP32C3");
  display.setCursor(16, 28);
  display.print("OLED 1.3\" 128x64");
  display.setCursor(22, 44);
  display.printf("I2C addr: 0x%02X", address);
  display.display();
}

// Fill the whole screen, then draw a grid to spot dead pixels or offset issues
void drawPixelTest() {
  display.fillScreen(SSD1306_WHITE);
  display.display();
  delay(800);

  display.clearDisplay();
  for (int x = 0; x < SCREEN_WIDTH; x += 8) display.drawFastVLine(x, 0, SCREEN_HEIGHT, SSD1306_WHITE);
  for (int y = 0; y < SCREEN_HEIGHT; y += 8) display.drawFastHLine(0, y, SCREEN_WIDTH, SSD1306_WHITE);
  display.display();
  delay(1200);
}

// Move the ball and bounce it off the edges of the area below the header
void updateBall() {
  ball.x += ball.dx;
  ball.y += ball.dy;

  if (ball.x <= BALL_RADIUS || ball.x >= SCREEN_WIDTH - 1 - BALL_RADIUS) ball.dx = -ball.dx;
  if (ball.y <= HEADER_HEIGHT + BALL_RADIUS || ball.y >= SCREEN_HEIGHT - 1 - BALL_RADIUS) ball.dy = -ball.dy;
}

void drawFrame() {
  display.clearDisplay();
  display.setCursor(0, 0);
  display.printf("Uptime: %lus", millis() / 1000);
  display.setCursor(0, 10);
  display.printf("Frame: %lu", frameCount);
  display.drawFastHLine(0, HEADER_HEIGHT - 1, SCREEN_WIDTH, SSD1306_WHITE);
  display.fillCircle(ball.x, ball.y, BALL_RADIUS, SSD1306_WHITE);
  display.display();
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // give USB CDC time to enumerate

  Wire.begin(OLED_SDA, OLED_SCL);

  uint8_t address = findOledAddress();
  if (address == 0) address = OLED_DEFAULT_ADDRESS;

  if (!display.begin(SSD1306_SWITCHCAPVCC, address)) {
    Serial.println("OLED init failed");
    for (;;);
  }
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  drawSplash(address);
  delay(2000);
  drawPixelTest();
}

void loop() {
  updateBall();
  drawFrame();
  frameCount++;
  delay(FRAME_DELAY_MS);
}
