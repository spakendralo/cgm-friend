// Hardware check for the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2.
// Build and upload: pio run -e hwcheck -t upload && pio device monitor -e hwcheck
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <FS.h>
#include <SD_MMC.h>
#include <TouchDrvCST.hpp>
#include <sensor/imu/qmi8658/SensorQMI8658.hpp>
#include <Wire.h>

// Pins (Waveshare pin_config.h)
constexpr int8_t PIN_LCD_CS = 12;
constexpr int8_t PIN_LCD_SCLK = 11;
constexpr int8_t PIN_LCD_SDIO0 = 4;
constexpr int8_t PIN_LCD_SDIO1 = 5;
constexpr int8_t PIN_LCD_SDIO2 = 6;
constexpr int8_t PIN_LCD_SDIO3 = 7;
constexpr int PIN_I2C_SDA = 15;
constexpr int PIN_I2C_SCL = 14;
constexpr int PIN_TOUCH_INT = 21;
constexpr int PIN_SD_CLK = 2;
constexpr int PIN_SD_CMD = 1;
constexpr int PIN_SD_D0 = 3;

constexpr int16_t LCD_WIDTH = 368;
constexpr int16_t LCD_HEIGHT = 448;
constexpr uint8_t LCD_COL_OFFSET = 16;

// XCA9554 / TCA9554 IO expander
constexpr uint8_t EXPANDER_ADDR = 0x20;
constexpr uint8_t EXPANDER_REG_OUTPUT = 0x01;
constexpr uint8_t EXPANDER_REG_CONFIG = 0x03;  // bit = 0 means output

constexpr char SETTINGS_PATH[] = "/dexcom-friend.cfg";
constexpr uint8_t BRIGHTNESS_LEVELS[] = {255, 128, 32, 0};
constexpr size_t BRIGHTNESS_COUNT = sizeof(BRIGHTNESS_LEVELS);

constexpr int16_t TEXT_X = 24;
constexpr int16_t LINE_HEIGHT = 20;
constexpr int16_t REPORT_GAP = 2;
constexpr int16_t TOUCH_AREA_Y = 330;    // below the seven reports
constexpr int16_t TOUCH_AREA_END = 400;  // the accelerometer line is below it
constexpr int16_t ACCEL_Y = 410;
constexpr uint32_t ACCEL_INTERVAL_MS = 200;
constexpr float GRAVITY = 9.80665f;

Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    PIN_LCD_CS, PIN_LCD_SCLK,
    PIN_LCD_SDIO0, PIN_LCD_SDIO1, PIN_LCD_SDIO2, PIN_LCD_SDIO3);
Arduino_CO5300 *gfx = new Arduino_CO5300(
    bus, GFX_NOT_DEFINED, 0, LCD_WIDTH, LCD_HEIGHT, LCD_COL_OFFSET, 0, 0, 0);
TouchDrvCSTXXX touch;
SensorQMI8658 imu;

bool displayReady = false;
bool touchReady = false;
bool imuReady = false;
uint32_t lastAccelMs = 0;
size_t brightnessIndex = 0;
bool wasPressed = false;
volatile uint32_t touchIntPulses = 0;

void IRAM_ATTR onTouchInt() {
  touchIntPulses = touchIntPulses + 1;
}
int16_t nextLineY = 40;

// Prints one line to serial and, when the display works, to the screen.
void report(bool ok, const char *name, const char *detail) {
  Serial.printf("[%s] %s: %s\n", ok ? "PASS" : "FAIL", name, detail);
  if (!displayReady) {
    return;
  }
  gfx->setTextSize(2);
  gfx->setCursor(TEXT_X, nextLineY);
  gfx->setTextColor(ok ? RGB565_GREEN : RGB565_RED);
  gfx->print(ok ? "OK   " : "FAIL ");
  gfx->setTextColor(RGB565_WHITE);
  gfx->print(name);
  nextLineY += LINE_HEIGHT;
  gfx->setTextColor(RGB565_LIGHTGREY);
  gfx->setCursor(TEXT_X + 12, nextLineY);
  gfx->print(detail);
  nextLineY += LINE_HEIGHT + REPORT_GAP;
}

bool expanderWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(EXPANDER_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

int expanderRead(uint8_t reg) {
  Wire.beginTransmission(EXPANDER_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(EXPANDER_ADDR, static_cast<uint8_t>(1)) != 1) {
    return -1;
  }
  return Wire.read();
}

// Waveshare V2 startup: pins 0-2 LOW, 20 ms, HIGH. Then pin 7 HIGH and 3 s before the SD card is mounted.
// It runs before the display starts: the pulse on pins 0-2 blanks a display that is already running.
// The result goes into `detail` and is reported once the display is up.
bool runExpanderStartup(char *detail, size_t detailSize) {
  const int config = expanderRead(EXPANDER_REG_CONFIG);
  const int output = expanderRead(EXPANDER_REG_OUTPUT);
  if (config < 0 || output < 0) {
    snprintf(detail, detailSize, "no answer on I2C");
    return false;
  }
  constexpr uint8_t STARTUP_PINS = 0b00000111;
  constexpr uint8_t SD_PIN = 0b10000000;
  const uint8_t usedPins = STARTUP_PINS | SD_PIN;

  uint8_t out = static_cast<uint8_t>(output) & ~STARTUP_PINS;
  bool ok = expanderWrite(EXPANDER_REG_OUTPUT, out) &&
            expanderWrite(EXPANDER_REG_CONFIG, static_cast<uint8_t>(config) & ~usedPins);
  delay(20);
  out |= STARTUP_PINS | SD_PIN;
  ok = ok && expanderWrite(EXPANDER_REG_OUTPUT, out);

  if (ok) {
    snprintf(detail, detailSize, "cfg 0x%02X out 0x%02X -> 0x%02X", config, output,
             expanderRead(EXPANDER_REG_OUTPUT));
  } else {
    snprintf(detail, detailSize, "write failed");
  }
  return ok;
}

void checkSdCard(bool expanderOk) {
  if (expanderOk) {
    delay(3000);  // Waveshare waits 3 s after pin 7 goes HIGH.
  }
  if (!SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0)) {
    report(false, "microSD", "setPins failed");
    return;
  }
  if (!SD_MMC.begin("/sdcard", true)) {
    report(false, "microSD", "mount failed (no card or not FAT?)");
    return;
  }
  const char *type = "unknown";
  switch (SD_MMC.cardType()) {
    case CARD_MMC: type = "MMC"; break;
    case CARD_SD: type = "SDSC"; break;
    case CARD_SDHC: type = "SDHC/SDXC"; break;
    default: break;
  }
  char detail[48];
  snprintf(detail, sizeof(detail), "%s, %llu MB", type, SD_MMC.cardSize() / (1024ULL * 1024ULL));
  report(true, "microSD", detail);

  // Only the size is read: the file holds passwords.
  File cfg = SD_MMC.open(SETTINGS_PATH, FILE_READ);
  if (cfg && !cfg.isDirectory()) {
    snprintf(detail, sizeof(detail), "%s, %u bytes", SETTINGS_PATH, static_cast<unsigned>(cfg.size()));
    report(true, "settings file", detail);
  } else {
    snprintf(detail, sizeof(detail), "%s not found", SETTINGS_PATH);
    report(false, "settings file", detail);
  }
  if (cfg) {
    cfg.close();
  }
}

void checkTouch() {
  Wire.beginTransmission(CST816_SLAVE_ADDRESS);
  if (Wire.endTransmission() != 0) {
    report(false, "touch 0x15", "no answer on I2C");
    return;
  }
  // No INT pin given to the driver: it would read the pin level, but the chip only pulses it.
  // Taps are polled over I2C and the INT pulses are counted separately to check GPIO 21.
  touch.setPins(-1, -1);
  touch.setTouchDrvModel(TouchDrv_CST8XX);  // Skip auto-detection, which probes the CST226 first.
  if (!touch.begin(Wire, CST816_SLAVE_ADDRESS)) {  // Wire is already running on SDA 15 / SCL 14.
    report(false, "touch 0x15", "driver init failed");
    return;
  }
  touchReady = true;
  touch.disableAutoSleep();
  pinMode(PIN_TOUCH_INT, INPUT_PULLUP);
  attachInterrupt(PIN_TOUCH_INT, onTouchInt, FALLING);
  char detail[48];
  snprintf(detail, sizeof(detail), "%s, id 0x%lX", touch.getModelName(),
           static_cast<unsigned long>(touch.getChipID()));
  report(true, "touch 0x15", detail);
}

void checkImu() {
  Wire.beginTransmission(QMI8658_L_SLAVE_ADDRESS);
  if (Wire.endTransmission() != 0) {
    report(false, "motion 0x6B", "no answer on I2C");
    return;
  }
  if (!imu.begin(Wire, QMI8658_L_SLAVE_ADDRESS)) {  // Wire is already running on SDA 15 / SCL 14.
    report(false, "motion 0x6B", "driver init failed");
    return;
  }
  const uint8_t id = imu.getChipID();
  if (!imu.configAccel(AccelFullScaleRange::FS_2G, 31.25f) || !imu.enableAccel()) {
    report(false, "motion 0x6B", "accelerometer setup failed");
    return;
  }
  imuReady = true;
  char detail[48];
  snprintf(detail, sizeof(detail), "QMI8658, id 0x%02X", id);
  report(true, "motion 0x6B", detail);
}

// Shows the acceleration in g and the axis with the largest value, so the owner can see which axis points up.
void showAccel() {
  AccelerometerData accel;
  if (!imu.readAccel(accel)) {
    Serial.println("accel read failed");
    return;
  }
  const float g[3] = {accel.mps2.x / GRAVITY, accel.mps2.y / GRAVITY, accel.mps2.z / GRAVITY};
  size_t axis = 0;
  for (size_t i = 1; i < 3; ++i) {
    if (fabsf(g[i]) > fabsf(g[axis])) {
      axis = i;
    }
  }
  char line[40];
  snprintf(line, sizeof(line), "x%+.2f y%+.2f z%+.2f %c%c", g[0], g[1], g[2], g[axis] < 0 ? '-' : '+',
           "XYZ"[axis]);
  Serial.printf("accel g %s\n", line);
  if (displayReady) {
    gfx->fillRect(0, ACCEL_Y, LCD_WIDTH, LINE_HEIGHT, RGB565_BLACK);
    gfx->setTextSize(2);
    gfx->setTextColor(RGB565_CYAN);
    gfx->setCursor(TEXT_X, ACCEL_Y);
    gfx->print(line);
  }
}

void setBrightnessLevel(size_t index) {
  brightnessIndex = index;
  gfx->setBrightness(BRIGHTNESS_LEVELS[brightnessIndex]);
}

void showTap(uint16_t x, uint16_t y) {
  const uint8_t level = BRIGHTNESS_LEVELS[brightnessIndex];
  const unsigned long pulses = touchIntPulses;
  Serial.printf("tap x=%u y=%u -> brightness %u (INT pulses so far: %lu)\n", x, y, level, pulses);
  gfx->fillRect(0, TOUCH_AREA_Y, LCD_WIDTH, TOUCH_AREA_END - TOUCH_AREA_Y, RGB565_BLACK);
  gfx->setTextSize(2);
  gfx->setTextColor(RGB565_CYAN);
  gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 10);
  gfx->printf("tap x=%u y=%u", x, y);
  gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 10 + LINE_HEIGHT);
  gfx->printf("brightness %u", level);
  gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 10 + 2 * LINE_HEIGHT);
  gfx->setTextColor(pulses > 0 ? RGB565_GREEN : RGB565_RED);
  gfx->printf("INT pulses %lu", pulses);
  gfx->fillCircle(x, y, 8, RGB565_YELLOW);
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // Give the USB CDC monitor time to attach.
  Serial.println("\n== dexcom-friend hardware check ==");
  enableLoopWDT();

  const bool i2cOk = Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  char expanderDetail[48] = "I2C not started";
  const bool expanderOk = i2cOk && runExpanderStartup(expanderDetail, sizeof(expanderDetail));

  displayReady = gfx->begin();
  if (displayReady) {
    gfx->fillScreen(RGB565_BLACK);
    setBrightnessLevel(0);
    gfx->setTextSize(3);
    gfx->setTextColor(RGB565_WHITE);
    gfx->setCursor(TEXT_X, 8);
    gfx->print("hardware check");
  }
  report(displayReady, "display CO5300", displayReady ? "begin ok" : "begin failed");
  report(i2cOk, "I2C SDA 15 / SCL 14", i2cOk ? "started" : "Wire.begin failed");
  report(expanderOk, "IO expander 0x20", expanderDetail);
  checkSdCard(expanderOk);
  checkTouch();
  checkImu();

  if (displayReady) {
    gfx->setTextSize(2);
    gfx->setTextColor(RGB565_YELLOW);
    gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 10);
    gfx->print(touchReady ? "tap to cycle brightness" : "no touch: no brightness test");
  }
  Serial.println("Checks done. Tap the screen to cycle brightness 255/128/32/off.");
  if (imuReady) {
    Serial.println("Stand the board with the text upright, then upside down, and note the axis that shows about 1 g.");
  }
}

void loop() {
  if (touchReady && displayReady) {
    const TouchPoints &points = touch.getTouchPoints();
    const bool pressed = points.hasPoints();
    if (pressed && !wasPressed) {
      setBrightnessLevel((brightnessIndex + 1) % BRIGHTNESS_COUNT);
      showTap(points.getPoint(0).x, points.getPoint(0).y);
    }
    wasPressed = pressed;
  }
  if (imuReady && millis() - lastAccelMs >= ACCEL_INTERVAL_MS) {
    lastAccelMs = millis();
    showAccel();
  }
  delay(20);
}
