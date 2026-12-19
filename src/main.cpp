#include <Arduino.h>
#include <Arduino_GFX_Library.h>

// Waveshare ESP32-S3-Touch-AMOLED-1.8 V2 (CO5300 display, QSPI)
constexpr int8_t PIN_LCD_CS = 12;
constexpr int8_t PIN_LCD_SCLK = 11;
constexpr int8_t PIN_LCD_SDIO0 = 4;
constexpr int8_t PIN_LCD_SDIO1 = 5;
constexpr int8_t PIN_LCD_SDIO2 = 6;
constexpr int8_t PIN_LCD_SDIO3 = 7;

constexpr int16_t LCD_WIDTH = 368;
constexpr int16_t LCD_HEIGHT = 448;
constexpr uint8_t LCD_COL_OFFSET = 16;

constexpr uint32_t COUNTER_INTERVAL_MS = 1000;

Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    PIN_LCD_CS, PIN_LCD_SCLK,
    PIN_LCD_SDIO0, PIN_LCD_SDIO1, PIN_LCD_SDIO2, PIN_LCD_SDIO3);

Arduino_CO5300 *gfx = new Arduino_CO5300(
    bus, GFX_NOT_DEFINED, 0, LCD_WIDTH, LCD_HEIGHT, LCD_COL_OFFSET, 0, 0, 0);

bool displayReady = false;

void drawStatusScreen() {
  gfx->fillScreen(RGB565_BLACK);

  gfx->setTextSize(4);
  gfx->setTextColor(RGB565_WHITE);
  gfx->setCursor(28, 160);
  gfx->print("dexcom-friend");

  gfx->setTextSize(2);
  gfx->setTextColor(RGB565_CYAN);
  gfx->setCursor(28, 220);
  gfx->print("Built with PlatformIO");
}

void drawUptime(uint32_t seconds) {
  // Drawing with a background colour overwrites the old digits without flicker.
  gfx->setTextSize(3);
  gfx->setTextColor(RGB565_GREEN, RGB565_BLACK);
  gfx->setCursor(28, 280);
  gfx->printf("up %lu s  ", static_cast<unsigned long>(seconds));
}

void setup() {
  Serial.begin(115200);

  displayReady = gfx->begin();
  if (!displayReady) {
    Serial.println("Display init failed");
    return;
  }
  gfx->setBrightness(200);
  drawStatusScreen();
  Serial.println("Display ready");
}

void loop() {
  static uint32_t lastTick = 0;
  static bool firstDraw = true;

  const uint32_t now = millis();
  if (firstDraw || now - lastTick >= COUNTER_INTERVAL_MS) {
    firstDraw = false;
    lastTick = now;
    const uint32_t seconds = now / 1000;
    if (displayReady) {
      drawUptime(seconds);
    }
    Serial.printf("up %lu s, PSRAM %u bytes\n",
                  static_cast<unsigned long>(seconds), ESP.getPsramSize());
  }
  delay(10);
}
