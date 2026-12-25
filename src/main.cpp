#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <Wire.h>

#include <ctime>
#include <string>

#include "settings/settings.h"
#include "dexcom/dexcom.h"
#include "wifi/wifi.h"

// Waveshare ESP32-S3-Touch-AMOLED-1.8 V2 (CO5300 display, QSPI)
constexpr int8_t PIN_LCD_CS = 12;
constexpr int8_t PIN_LCD_SCLK = 11;
constexpr int8_t PIN_LCD_SDIO0 = 4;
constexpr int8_t PIN_LCD_SDIO1 = 5;
constexpr int8_t PIN_LCD_SDIO2 = 6;
constexpr int8_t PIN_LCD_SDIO3 = 7;
constexpr int PIN_I2C_SDA = 15;
constexpr int PIN_I2C_SCL = 14;

constexpr int16_t LCD_WIDTH = 368;
constexpr int16_t LCD_HEIGHT = 448;
constexpr uint8_t LCD_COL_OFFSET = 16;

// XCA9554 / TCA9554 IO expander
constexpr uint8_t EXPANDER_ADDR = 0x20;
constexpr uint8_t EXPANDER_REG_OUTPUT = 0x01;
constexpr uint8_t EXPANDER_REG_CONFIG = 0x03;  // bit = 0 means output
constexpr uint8_t EXPANDER_STARTUP_PINS = 0b00000111;
constexpr uint8_t EXPANDER_SD_PIN = 0b10000000;
constexpr uint32_t SD_POWER_WAIT_MS = 3000;

constexpr uint8_t BRIGHTNESS_HIGH = 255;
constexpr uint8_t BRIGHTNESS_MEDIUM = 128;
constexpr uint8_t BRIGHTNESS_LOW = 32;

constexpr int16_t MARGIN = 16;
constexpr uint8_t CHAR_WIDTH = 6;   // built-in font, per text size step
constexpr uint8_t CHAR_HEIGHT = 8;
constexpr uint32_t STATUS_INTERVAL_MS = 1000;

Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    PIN_LCD_CS, PIN_LCD_SCLK,
    PIN_LCD_SDIO0, PIN_LCD_SDIO1, PIN_LCD_SDIO2, PIN_LCD_SDIO3);

Arduino_CO5300 *gfx = new Arduino_CO5300(
    bus, GFX_NOT_DEFINED, 0, LCD_WIDTH, LCD_HEIGHT, LCD_COL_OFFSET, 0, 0, 0);

bool displayReady = false;
bool settingsOk = false;
WifiConnection wifi;
DexcomShareClient dexcomClient;
Settings dexcomSettings;  // kept until the clock is set and the client starts
bool dexcomStarted = false;
int16_t statusY = 0;  // top of the live status lines on the settings-loaded screen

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

// Waveshare V2 startup: pins 0-2 LOW, 20 ms, HIGH, and pin 7 HIGH for the microSD card.
// Must run before gfx->begin(): pulsing pins 0-2 blanks a display that is already running.
bool runExpanderStartup() {
  const int config = expanderRead(EXPANDER_REG_CONFIG);
  const int output = expanderRead(EXPANDER_REG_OUTPUT);
  if (config < 0 || output < 0) {
    return false;
  }
  uint8_t out = static_cast<uint8_t>(output) & ~EXPANDER_STARTUP_PINS;
  bool ok = expanderWrite(EXPANDER_REG_OUTPUT, out) &&
            expanderWrite(EXPANDER_REG_CONFIG,
                          static_cast<uint8_t>(config) & ~(EXPANDER_STARTUP_PINS | EXPANDER_SD_PIN));
  delay(20);
  out |= EXPANDER_STARTUP_PINS | EXPANDER_SD_PIN;
  return ok && expanderWrite(EXPANDER_REG_OUTPUT, out);
}

uint8_t brightnessLevel(Settings::Brightness brightness) {
  switch (brightness) {
    case Settings::Brightness::High: return BRIGHTNESS_HIGH;
    case Settings::Brightness::Medium: return BRIGHTNESS_MEDIUM;
    case Settings::Brightness::Low: return BRIGHTNESS_LOW;
  }
  return BRIGHTNESS_LOW;
}

// Draws text word-wrapped to the screen width and returns the y below it.
int16_t drawWrapped(const std::string &text, int16_t y, uint8_t size, uint16_t color) {
  const size_t maxChars = (LCD_WIDTH - 2 * MARGIN) / (CHAR_WIDTH * size);
  const int16_t lineHeight = CHAR_HEIGHT * size + 4;
  gfx->setTextSize(size);
  gfx->setTextColor(color);
  size_t pos = 0;
  while (pos < text.size()) {
    size_t len = text.size() - pos;
    if (len > maxChars) {
      len = maxChars;
      const size_t space = text.rfind(' ', pos + maxChars);
      if (space != std::string::npos && space > pos) {
        len = space - pos;
      }
    }
    gfx->setCursor(MARGIN, y);
    gfx->print(text.substr(pos, len).c_str());
    y += lineHeight;
    pos += len;
    while (pos < text.size() && text[pos] == ' ') {
      ++pos;
    }
  }
  return y;
}

int16_t drawNotice(int16_t y) {
  return drawWrapped("Not a medical device. Do not use it for treatment decisions.", y + 8, 2, RGB565_ORANGE);
}

void drawMessage(const char *title, const char *line) {
  gfx->fillScreen(RGB565_BLACK);
  int16_t y = drawWrapped(title, 40, 3, RGB565_WHITE);
  drawWrapped(line, y + 8, 2, RGB565_LIGHTGREY);
}

void drawInstructions(const char *reason) {
  gfx->fillScreen(RGB565_BLACK);
  int16_t y = drawWrapped(reason, 24, 3, RGB565_YELLOW);
  y = drawWrapped("Create dexcom-friend.cfg in the root of a FAT microSD card, one key=value per line:", y + 6, 2,
                  RGB565_WHITE);
  y = drawWrapped("wifi_ssid, wifi_password, dexcom_username, dexcom_password", y + 4, 2, RGB565_CYAN);
  y = drawWrapped("Optional: dexcom_region (us/ous/jp), unit (mgdl/mmol), urgent_low, low, high, very_high, "
                  "brightness (high/medium/low)",
                  y + 4, 2, RGB565_LIGHTGREY);
  y = drawWrapped("Then insert the card and restart.", y + 4, 2, RGB565_WHITE);
  drawNotice(y);
}

void drawProblems(const SettingsResult &result) {
  gfx->fillScreen(RGB565_BLACK);
  int16_t y = drawWrapped("Settings file problems", 24, 3, RGB565_RED);
  const int16_t lastProblemY = LCD_HEIGHT - 120;
  size_t shown = 0;
  for (const auto &problem : result.problems) {
    if (y > lastProblemY) {
      break;
    }
    y = drawWrapped(problem.where + ": " + problem.reason, y + 4, 2, RGB565_WHITE);
    ++shown;
  }
  if (shown < result.problems.size()) {
    y = drawWrapped("... and " + std::to_string(result.problems.size() - shown) + " more", y + 4, 2,
                    RGB565_LIGHTGREY);
  }
  y = drawWrapped("Edit dexcom-friend.cfg and restart.", y + 8, 2, RGB565_CYAN);
  drawNotice(y);
}

void drawSettingsLoaded(const Settings &settings) {
  gfx->fillScreen(RGB565_BLACK);
  int16_t y = drawWrapped("Settings loaded", 40, 3, RGB565_GREEN);
  statusY = drawWrapped("Network: " + settings.wifiSsid, y + 8, 2, RGB565_WHITE) + 8;
}

std::string wifiStatusText() {
  if (wifi.isConnected()) {
    return "Wi-Fi: connected";
  }
  const std::string reason = wifi.reason();
  return reason.empty() ? "Wi-Fi: connecting..." : "Wi-Fi: " + reason + ", retrying";
}

std::string clockStatusText() {
  if (!wifi.isTimeSet()) {
    return "Clock: waiting for the time";
  }
  const time_t now = time(nullptr);
  struct tm utc;
  gmtime_r(&now, &utc);
  char text[40];
  strftime(text, sizeof(text), "Clock: %Y-%m-%d %H:%M:%S UTC", &utc);
  return text;
}

const char *trendName(GlucoseTrend trend) {
  switch (trend) {
    case GlucoseTrend::None: return "no trend";
    case GlucoseTrend::DoubleUp: return "rising fast";
    case GlucoseTrend::SingleUp: return "rising";
    case GlucoseTrend::FortyFiveUp: return "rising slowly";
    case GlucoseTrend::Flat: return "steady";
    case GlucoseTrend::FortyFiveDown: return "falling slowly";
    case GlucoseTrend::SingleDown: return "falling";
    case GlucoseTrend::DoubleDown: return "falling fast";
    case GlucoseTrend::NotComputable: return "trend unknown";
    case GlucoseTrend::RateOutOfRange: return "rate out of range";
  }
  return "";
}

// Temporary Dexcom line until the display module draws the glucose screen.
std::string dexcomStatusText() {
  const DexcomStatus &status = dexcomClient.latest();
  if (status.loginStopped) {
    return "Dexcom: " + status.error.reason + ". Fix the settings file and restart.";
  }
  std::string text = "Dexcom: ";
  if (status.hasReading) {
    text += std::to_string(status.reading.mgdl) + " mg/dL, " + trendName(status.reading.trend);
    if (wifi.isTimeSet()) {
      const int64_t ageMs = static_cast<int64_t>(time(nullptr)) * 1000 - status.reading.timestampMs;
      text += ", " + std::to_string(ageMs / 60000) + " min ago";
    }
    if (status.error.kind != DexcomError::Kind::None) {
      text += " (" + status.error.reason + ")";
    } else if (status.noNewerReading) {
      text += " (no newer reading yet)";
    }
    return text;
  }
  if (status.error.kind != DexcomError::Kind::None) {
    return text + status.error.reason;
  }
  return text + (wifi.isTimeSet() ? "logging in..." : "waiting for the clock");
}

uint16_t dexcomStatusColor() {
  const DexcomStatus &status = dexcomClient.latest();
  if (status.loginStopped) {
    return RGB565_RED;
  }
  return status.hasReading && status.error.kind == DexcomError::Kind::None ? RGB565_GREEN : RGB565_YELLOW;
}

// Redraws the Wi-Fi, clock and Dexcom lines, and logs Wi-Fi changes to serial.
void updateStatus() {
  static std::string lastWifi;
  const std::string wifiText = wifiStatusText();
  if (wifiText != lastWifi) {
    lastWifi = wifiText;
    Serial.println(wifiText.c_str());
  }
  if (!displayReady) {
    return;
  }
  gfx->fillRect(0, statusY, LCD_WIDTH, LCD_HEIGHT - statusY, RGB565_BLACK);
  int16_t y = drawWrapped(wifiText, statusY, 2, wifi.isConnected() ? RGB565_GREEN : RGB565_YELLOW);
  y = drawWrapped(clockStatusText(), y + 4, 2, wifi.isTimeSet() ? RGB565_GREEN : RGB565_YELLOW);
  drawWrapped(dexcomStatusText(), y + 4, 2, dexcomStatusColor());
}

// Serial output never includes setting values, only status and problem key names.
void logSettingsResult(const SettingsResult &result) {
  switch (result.status) {
    case SettingsStatus::Ok: Serial.println("Settings: loaded"); break;
    case SettingsStatus::NoCard: Serial.println("Settings: no microSD card"); break;
    case SettingsStatus::NoFile: Serial.println("Settings: no settings file"); break;
    case SettingsStatus::ReadError: Serial.println("Settings: settings file could not be read"); break;
    case SettingsStatus::Invalid: Serial.println("Settings: invalid"); break;
  }
  for (const auto &problem : result.problems) {
    Serial.printf("  %s: %s\n", problem.where.c_str(), problem.reason.c_str());
  }
}

void showSettingsResult(const SettingsResult &result) {
  switch (result.status) {
    case SettingsStatus::Ok: drawSettingsLoaded(result.settings); break;
    case SettingsStatus::NoCard: drawInstructions("No microSD card"); break;
    case SettingsStatus::NoFile: drawInstructions("No settings file"); break;
    case SettingsStatus::ReadError: drawInstructions("Settings file unreadable"); break;
    case SettingsStatus::Invalid: drawProblems(result); break;
  }
}

void setup() {
  Serial.begin(115200);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  const bool expanderOk = runExpanderStartup();
  const uint32_t sdPowerOnMs = millis();
  if (!expanderOk) {
    Serial.println("IO expander did not answer");
  }

  displayReady = gfx->begin();
  if (!displayReady) {
    Serial.println("Display init failed");
  } else {
    gfx->setBrightness(BRIGHTNESS_LOW);
    drawMessage("dexcom-friend", "Reading settings...");
  }

  // Waveshare's SD example waits 3 s after setting expander pin 7 HIGH before mounting the card.
  while (millis() - sdPowerOnMs < SD_POWER_WAIT_MS) {
    delay(10);
  }
  const SettingsResult result = Settings::load();
  logSettingsResult(result);

  if (displayReady) {
    if (result.status == SettingsStatus::Ok) {
      gfx->setBrightness(brightnessLevel(result.settings.brightness));
    }
    showSettingsResult(result);
  }

  settingsOk = result.status == SettingsStatus::Ok;
  if (settingsOk) {
    wifi.begin(result.settings);
    dexcomSettings = result.settings;
  }
}

void loop() {
  static uint32_t lastStatusMs = 0;
  if (settingsOk) {
    wifi.poll();
    // Certificate checks need the date, so the client starts after the first NTP sync of this startup.
    if (!dexcomStarted && wifi.isTimeSet()) {
      dexcomStarted = true;
      dexcomClient.begin(dexcomSettings);
      dexcomSettings = Settings();
    }
    dexcomClient.poll();
    const uint32_t now = millis();
    if (now - lastStatusMs >= STATUS_INTERVAL_MS) {
      lastStatusMs = now;
      updateStatus();
    }
  }
  delay(10);
}
