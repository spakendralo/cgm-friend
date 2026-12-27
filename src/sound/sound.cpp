#include "sound.h"

#include <Arduino.h>
#include <ESP_I2S.h>
#include <Wire.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr int8_t PIN_I2S_MCLK = 16;
constexpr int8_t PIN_I2S_BCLK = 9;
constexpr int8_t PIN_I2S_WS = 45;
constexpr int8_t PIN_I2S_DOUT = 8;
constexpr int PIN_AMPLIFIER = 46;

constexpr uint8_t ES8311_ADDR = 0x18;
constexpr uint8_t ES8311_REG_VOLUME = 0x32;
constexpr uint8_t ES8311_VOLUME_QUIET = 0xA7;   // -12 dB
constexpr uint8_t ES8311_VOLUME_NORMAL = 0xBF;  // 0 dB
constexpr uint8_t ES8311_VOLUME_LOUD = 0xD8;    // about +12 dB, which clips the tones

constexpr uint32_t SAMPLE_RATE = 16000;
constexpr float AMPLITUDE = 30000.0f;  // just below full scale
constexpr float LOW_HZ = 600.0f;
constexpr float HIGH_HZ = 2000.0f;
constexpr uint32_t TONE_MS = 400;
constexpr uint32_t PAUSE_MS = TONE_MS * 66 / 100;  // 264 ms
constexpr int TONES_PER_BEEP = 3;
constexpr uint32_t FADE_MS = 10;            // avoids clicks at both ends of a tone
constexpr uint32_t AMPLIFIER_WAKE_MS = 220;
constexpr uint32_t DRAIN_MS = 120;          // longer than the I2S buffers, so the beep ends before the amplifier does

constexpr uint32_t TASK_STACK = 4096;
constexpr UBaseType_t TASK_PRIORITY = 2;    // above the main loop, so a redraw does not interrupt a beep

I2SClass i2s;

bool writeRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

int readRegister(uint8_t reg) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(ES8311_ADDR, static_cast<uint8_t>(1)) != 1) {
    return -1;
  }
  return Wire.read();
}

// 16 kHz, 16-bit I2S playback with the codec as slave and MCLK at 256 times the sample rate, as in Waveshare's
// V2_15_ES8311 example and the hardware check sketch.
bool startCodec() {
  if (!writeRegister(0x00, 0x1F) ||  // reset
      !writeRegister(0x00, 0x00) ||
      !writeRegister(0x00, 0x80) ||  // power on, slave mode
      !writeRegister(0x01, 0x3F)) {  // all clocks from the MCLK pin
    return false;
  }
  const int reg02 = readRegister(0x02);
  const int reg06 = readRegister(0x06);
  const int reg07 = readRegister(0x07);
  if (reg02 < 0 || reg06 < 0 || reg07 < 0) {
    return false;
  }
  const uint8_t setup[][2] = {
      // Clock dividers
      {0x02, static_cast<uint8_t>(reg02 & 0x07)},
      {0x03, 0x10},
      {0x04, 0x10},
      {0x05, 0x00},
      {0x06, static_cast<uint8_t>((reg06 & 0xC0) | 0x03)},
      {0x07, static_cast<uint8_t>(reg07 & 0xC0)},
      {0x08, 0xFF},
      {0x09, 0x0C},  // 16-bit I2S in
      {0x0A, 0x0C},  // 16-bit I2S out
      {0x0D, 0x01},  // analog circuitry on
      {0x0E, 0x02},
      {0x12, 0x00},  // DAC on
      {0x13, 0x10},  // output driver on
      {0x1C, 0x6A},  // equalizers bypassed
      {0x37, 0x08},
      {0x31, 0x00},  // not muted
      {ES8311_REG_VOLUME, ES8311_VOLUME_NORMAL},
  };
  for (const auto &entry : setup) {
    if (!writeRegister(entry[0], entry[1])) {
      return false;
    }
  }
  return true;
}

// Plays a tone, or silence for a frequency of 0. Waits while the I2S buffers are full.
void play(float hz, uint32_t durationMs) {
  constexpr uint32_t CHUNK = 128;
  constexpr uint32_t FADE_FRAMES = SAMPLE_RATE * FADE_MS / 1000;
  const uint32_t total = SAMPLE_RATE * durationMs / 1000;
  const float step = 2.0f * static_cast<float>(M_PI) * hz / SAMPLE_RATE;
  int16_t samples[2 * CHUNK];  // stereo
  for (uint32_t done = 0; done < total;) {
    const uint32_t frames = std::min(CHUNK, total - done);
    for (uint32_t i = 0; i < frames; ++i) {
      const uint32_t n = done + i;
      const uint32_t fromEdge = std::min({n, total - n, FADE_FRAMES});
      const float envelope = static_cast<float>(fromEdge) / FADE_FRAMES;
      samples[2 * i] = samples[2 * i + 1] = static_cast<int16_t>(std::sin(step * n) * envelope * AMPLITUDE);
    }
    i2s.write(samples, frames * 2 * sizeof(int16_t));
    done += frames;
  }
}

void soundTask(void *) {
  for (;;) {
    uint32_t requested = 0;
    xTaskNotifyWait(0, UINT32_MAX, &requested, portMAX_DELAY);
    digitalWrite(PIN_AMPLIFIER, HIGH);
    play(0, AMPLIFIER_WAKE_MS);
    const float hz = requested == static_cast<uint32_t>(Sound::Beep::High) ? HIGH_HZ : LOW_HZ;
    for (int tone = 0; tone < TONES_PER_BEEP; ++tone) {
      if (tone > 0) {
        play(0, PAUSE_MS);
      }
      play(hz, TONE_MS);
    }
    play(0, DRAIN_MS);
    digitalWrite(PIN_AMPLIFIER, LOW);
  }
}

}  // namespace

void Sound::begin() {
  pinMode(PIN_AMPLIFIER, OUTPUT);
  digitalWrite(PIN_AMPLIFIER, LOW);
  // The codec needs the I2S master clock before it is set up.
  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT, -1, PIN_I2S_MCLK);
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
    Serial.println("Sound: I2S did not start, no beeps");
    return;
  }
  if (!startCodec()) {
    i2s.end();
    Serial.println("Sound: ES8311 codec did not answer, no beeps");
    return;
  }
  TaskHandle_t task = nullptr;
  if (xTaskCreate(soundTask, "sound", TASK_STACK, nullptr, TASK_PRIORITY, &task) != pdPASS) {
    i2s.end();
    Serial.println("Sound: task did not start, no beeps");
    return;
  }
  task_ = task;
}

void Sound::beep(Beep beep) {
  if (task_ != nullptr) {
    xTaskNotify(static_cast<TaskHandle_t>(task_), static_cast<uint32_t>(beep), eSetValueWithOverwrite);
  }
}

void Sound::setVolume(Volume volume) {
  if (task_ == nullptr) {
    return;
  }
  uint8_t level = ES8311_VOLUME_NORMAL;
  switch (volume) {
    case Volume::Loud: level = ES8311_VOLUME_LOUD; break;
    case Volume::Normal: break;
    case Volume::Quiet: level = ES8311_VOLUME_QUIET; break;
  }
  if (!writeRegister(ES8311_REG_VOLUME, level)) {
    Serial.println("Sound: ES8311 codec did not take the volume");
  }
}
