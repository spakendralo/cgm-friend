#pragma once

#include <cstdint>

// Plays beeps on the board's speaker through the ES8311 codec.
class Sound {
 public:
  enum class Beep : uint32_t { Low = 1, High = 2 };
  enum class Volume { Loud, Normal, Quiet };

  // Wire must already run on the I2C pins. Without a working codec, beeps do nothing.
  void begin();

  // Starts a beep, which is three tones, and returns at once; it plays in its own task.
  void beep(Beep beep);

  // Sets how loud the beeps are, which is Normal after begin(). Uses the I2C bus, so call it from the main loop.
  void setVolume(Volume volume);

 private:
  void *task_ = nullptr;  // the FreeRTOS task that plays, once the codec works
};
