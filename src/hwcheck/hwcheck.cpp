// Hardware check for the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2.
// Build and upload: pio run -e hwcheck -t upload && pio device monitor -e hwcheck
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <ESP_I2S.h>
#include <FS.h>
#include <SD_MMC.h>
#include <TouchDrvCST.hpp>
#include <sensor/imu/qmi8658/SensorQMI8658.hpp>
#include <Wire.h>
#include <cmath>
#include <cstring>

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
constexpr int8_t PIN_I2S_MCLK = 16;
constexpr int8_t PIN_I2S_BCLK = 9;
constexpr int8_t PIN_I2S_WS = 45;
constexpr int8_t PIN_I2S_DOUT = 8;
constexpr int PIN_AUDIO_PA = 46;

constexpr int16_t LCD_WIDTH = 368;
constexpr int16_t LCD_HEIGHT = 448;
constexpr uint8_t LCD_COL_OFFSET = 16;

// XCA9554 / TCA9554 IO expander
constexpr uint8_t EXPANDER_ADDR = 0x20;
constexpr uint8_t EXPANDER_REG_OUTPUT = 0x01;
constexpr uint8_t EXPANDER_REG_CONFIG = 0x03;  // bit = 0 means output

// ES8311 audio codec
constexpr uint8_t ES8311_ADDR = 0x18;
constexpr uint32_t AUDIO_SAMPLE_RATE = 16000;
constexpr uint8_t AUDIO_STARTUP_VOLUME = 0xBF;  // 0 dB
constexpr int16_t AUDIO_AMPLITUDE = 30000;      // ~-0.8 dBFS
constexpr float TWO_PI_F = 6.2831853f;

struct VolumeStep {
  uint8_t reg;
  const char *label;
};

constexpr VolumeStep VOLUME_STEPS[] = {
    {0xA7, "-12 dB"},
    {0xB7, "-4 dB"},
    {0xBF, "0 dB"},
    {0xD8, "+12 dB"},
    {0xEF, "+24 dB"},
};
constexpr size_t VOLUME_STEP_COUNT = sizeof(VOLUME_STEPS) / sizeof(VOLUME_STEPS[0]);

constexpr char SETTINGS_PATH[] = "/dexcom-friend.cfg";
constexpr uint8_t BRIGHTNESS_LEVELS[] = {255, 128, 32, 0};
constexpr size_t BRIGHTNESS_COUNT = sizeof(BRIGHTNESS_LEVELS);

constexpr int16_t TEXT_X = 24;
constexpr int16_t LINE_HEIGHT = 18;
constexpr int16_t REPORT_GAP = 2;
constexpr int16_t TOUCH_AREA_Y = 342;    // below the eight reports
constexpr int16_t TOUCH_AREA_END = 418;  // the accelerometer line is below it
constexpr int16_t ACCEL_Y = 422;
constexpr uint32_t ACCEL_INTERVAL_MS = 200;
constexpr float GRAVITY = 9.80665f;

Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    PIN_LCD_CS, PIN_LCD_SCLK,
    PIN_LCD_SDIO0, PIN_LCD_SDIO1, PIN_LCD_SDIO2, PIN_LCD_SDIO3);
Arduino_CO5300 *gfx = new Arduino_CO5300(
    bus, GFX_NOT_DEFINED, 0, LCD_WIDTH, LCD_HEIGHT, LCD_COL_OFFSET, 0, 0, 0);
TouchDrvCSTXXX touch;
SensorQMI8658 imu;
I2SClass i2s;

bool displayReady = false;
bool touchReady = false;
bool imuReady = false;
bool audioReady = false;
uint32_t lastAccelMs = 0;
size_t brightnessIndex = 0;
size_t volumeIndex = VOLUME_STEP_COUNT - 1;  // first tap steps to index 0 (-12 dB)
bool wasPressed = false;
volatile uint32_t touchIntPulses = 0;
char serialLine[32];
size_t serialLineLen = 0;

void IRAM_ATTR onTouchInt() {
  touchIntPulses = touchIntPulses + 1;
}
int16_t nextLineY = 34;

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

bool es8311Write(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

int es8311Read(uint8_t reg) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(ES8311_ADDR, static_cast<uint8_t>(1)) != 1) {
    return -1;
  }
  return Wire.read();
}

// Configures ES8311 for 16 kHz / 16-bit I2S slave playback with MCLK = 256 * 16 kHz (Waveshare V2_15_ES8311).
bool es8311InitPlayback() {
  bool ok = es8311Write(0x00, 0x1F) &&  // reset
            es8311Write(0x00, 0x00) &&
            es8311Write(0x00, 0x80) &&  // power on, slave mode
            es8311Write(0x01, 0x3F);    // enable all clocks from MCLK pin
  if (!ok) {
    return false;
  }

  const int reg02 = es8311Read(0x02);
  const int reg06 = es8311Read(0x06);
  const int reg07 = es8311Read(0x07);
  if (reg02 < 0 || reg06 < 0 || reg07 < 0) {
    return false;
  }

  // Clock dividers for 4,096,000 Hz MCLK -> 16 kHz sample rate (pre_div=1, mult=1x, osr=0x10, bclk_div=4, lrck=0x00FF).
  return es8311Write(0x02, static_cast<uint8_t>(reg02 & 0x07)) &&
         es8311Write(0x03, 0x10) &&
         es8311Write(0x04, 0x10) &&
         es8311Write(0x05, 0x00) &&
         es8311Write(0x06, static_cast<uint8_t>((reg06 & 0xC0) | 0x03)) &&
         es8311Write(0x07, static_cast<uint8_t>(reg07 & 0xC0)) &&
         es8311Write(0x08, 0xFF) &&
         es8311Write(0x09, 0x0C) &&  // SDP in: 16-bit I2S
         es8311Write(0x0A, 0x0C) &&  // SDP out: 16-bit I2S
         es8311Write(0x0D, 0x01) &&  // power up analog circuitry
         es8311Write(0x0E, 0x02) &&  // enable analog PGA / modulator
         es8311Write(0x12, 0x00) &&  // power up DAC
         es8311Write(0x13, 0x10) &&  // enable output driver
         es8311Write(0x1C, 0x6A) &&  // ADC EQ bypass
         es8311Write(0x37, 0x08) &&  // DAC EQ bypass
         es8311Write(0x31, 0x00) &&  // unmute DAC
         es8311Write(0x32, AUDIO_STARTUP_VOLUME);
}

void writeSilenceMs(uint32_t durationMs) {
  int16_t silence[256] = {};
  const size_t totalFrames = (AUDIO_SAMPLE_RATE * durationMs) / 1000;
  size_t remaining = totalFrames;
  while (remaining > 0) {
    const size_t frames = remaining < 128 ? remaining : 128;
    i2s.write(silence, frames * 2 * sizeof(int16_t));
    remaining -= frames;
  }
}

void playSineTone(float freqHz, uint32_t durationMs) {
  int16_t buf[256];  // 128 stereo frames
  const size_t totalFrames = (AUDIO_SAMPLE_RATE * durationMs) / 1000;
  const size_t fadeFrames = (AUDIO_SAMPLE_RATE * 10) / 1000;  // 10 ms fade-in/out to avoid clicks
  const float phaseStep = (TWO_PI_F * freqHz) / static_cast<float>(AUDIO_SAMPLE_RATE);
  float phase = 0.0f;

  size_t written = 0;
  while (written < totalFrames) {
    const size_t frames = (totalFrames - written) < 128 ? (totalFrames - written) : 128;
    for (size_t i = 0; i < frames; ++i) {
      const size_t idx = written + i;
      float env = 1.0f;
      if (idx < fadeFrames) {
        env = static_cast<float>(idx) / static_cast<float>(fadeFrames);
      } else if (idx + fadeFrames > totalFrames) {
        env = static_cast<float>(totalFrames - idx) / static_cast<float>(fadeFrames);
      }
      const int16_t sample = static_cast<int16_t>(sinf(phase) * env * AUDIO_AMPLITUDE);
      buf[2 * i] = sample;
      buf[2 * i + 1] = sample;
      phase += phaseStep;
      if (phase >= TWO_PI_F) {
        phase -= TWO_PI_F;
      }
    }
    i2s.write(buf, frames * 2 * sizeof(int16_t));
    written += frames;
  }
}

void playChime() {
  if (!audioReady) {
    return;
  }
  playSineTone(1000.0f, 140);
  writeSilenceMs(50);
  playSineTone(2000.0f, 180);
  writeSilenceMs(120);
}

void playTapVolumeStep() {
  if (!audioReady) {
    return;
  }
  const VolumeStep &step = VOLUME_STEPS[volumeIndex];
  es8311Write(0x32, step.reg);
  playChime();
}

void checkAudio() {
  Wire.beginTransmission(ES8311_ADDR);
  if (Wire.endTransmission() != 0) {
    report(false, "audio 0x18", "no answer on I2C");
    return;
  }
  const int id1 = es8311Read(0xFD);
  const int id2 = es8311Read(0xFE);
  if (id1 < 0 || id2 < 0) {
    report(false, "audio 0x18", "chip ID read failed");
    return;
  }

  pinMode(PIN_AUDIO_PA, OUTPUT);
  digitalWrite(PIN_AUDIO_PA, LOW);

  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT, -1, PIN_I2S_MCLK);
  if (!i2s.begin(I2S_MODE_STD, AUDIO_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
    report(false, "audio 0x18", "I2S begin failed");
    return;
  }
  if (!es8311InitPlayback()) {
    i2s.end();
    report(false, "audio 0x18", "ES8311 init failed");
    return;
  }

  // Keep PA enabled and feed silence while ES8311 VMID and the speaker amp wake up.
  digitalWrite(PIN_AUDIO_PA, HIGH);
  writeSilenceMs(220);

  audioReady = true;
  char detail[48];
  snprintf(detail, sizeof(detail), "ES8311, id 0x%02X%02X, chime", id1, id2);
  report(true, "audio 0x18", detail);
  playChime();
}

void pollSerial() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      serialLine[serialLineLen] = '\0';
      if (strcmp(serialLine, "tone") == 0) {
        if (audioReady) {
          Serial.println("Playing chime...");
          playChime();
        } else {
          Serial.println("Audio not ready.");
        }
      }
      serialLineLen = 0;
    } else if (serialLineLen + 1 < sizeof(serialLine)) {
      serialLine[serialLineLen++] = c;
    }
  }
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
  const VolumeStep &vol = VOLUME_STEPS[volumeIndex];
  const unsigned long pulses = touchIntPulses;
  Serial.printf("tap x=%u y=%u -> brightness %u, vol 0x%02X (%s) (INT pulses: %lu)\n",
                x, y, level, vol.reg, vol.label, pulses);
  gfx->fillRect(0, TOUCH_AREA_Y, LCD_WIDTH, TOUCH_AREA_END - TOUCH_AREA_Y, RGB565_BLACK);
  gfx->setTextSize(2);
  gfx->setTextColor(RGB565_CYAN);
  gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 2);
  gfx->printf("tap x=%u y=%u", x, y);
  gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 2 + LINE_HEIGHT);
  gfx->printf("brightness %u", level);
  gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 2 + 2 * LINE_HEIGHT);
  gfx->setTextColor(RGB565_YELLOW);
  gfx->printf("vol 0x%02X (%s)", vol.reg, vol.label);
  gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 2 + 3 * LINE_HEIGHT);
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
    gfx->setCursor(TEXT_X, 6);
    gfx->print("hardware check");
  }
  report(displayReady, "display CO5300", displayReady ? "begin ok" : "begin failed");
  report(i2cOk, "I2C SDA 15 / SCL 14", i2cOk ? "started" : "Wire.begin failed");
  report(expanderOk, "IO expander 0x20", expanderDetail);
  checkSdCard(expanderOk);
  checkTouch();
  checkImu();
  checkAudio();

  if (displayReady) {
    gfx->setTextSize(2);
    gfx->setTextColor(RGB565_YELLOW);
    gfx->setCursor(TEXT_X, TOUCH_AREA_Y + 4);
    gfx->print(touchReady ? "tap to cycle brightness" : "no touch: no brightness test");
  }
  Serial.println("Checks done. Tap the screen to cycle brightness 255/128/32/off.");
  if (audioReady) {
    Serial.println("Type 'tone' on serial to replay the speaker chime.");
  }
  if (imuReady) {
    Serial.println("Stand the board with the text upright, then upside down, and note the axis that shows about 1 g.");
  }
}

void loop() {
  pollSerial();
  if (touchReady && displayReady) {
    const TouchPoints &points = touch.getTouchPoints();
    const bool pressed = points.hasPoints();
    if (pressed && !wasPressed) {
      setBrightnessLevel((brightnessIndex + 1) % BRIGHTNESS_COUNT);
      volumeIndex = (volumeIndex + 1) % VOLUME_STEP_COUNT;
      showTap(points.getPoint(0).x, points.getPoint(0).y);
      playTapVolumeStep();
    }
    wasPressed = pressed;
  }
  if (imuReady && millis() - lastAccelMs >= ACCEL_INTERVAL_MS) {
    lastAccelMs = millis();
    showAccel();
  }
  delay(20);
}
