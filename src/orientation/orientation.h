#pragma once

#include <cstdint>

#include "../settings/settings.h"

// Chooses between the upright and the upside-down picture from gravity. Builds on the host, without sensor code.
class OrientationTracker {
 public:
  // Gravity along the picture's vertical axis must be at least this, about 30° from lying flat, to count.
  static constexpr float MIN_VERTICAL_G = 0.5f;
  // A new rotation must be seen this long without a break before it is taken.
  static constexpr uint32_t HOLD_MS = 1500;

  // One sample: gravity in g along the picture's vertical axis, positive when the picture is upright, and along its
  // horizontal axis. Returns true when the rotation changed.
  bool update(uint32_t nowMillis, float verticalG, float horizontalG);

  // A sample could not be read: the rotation stays and the hold time starts again.
  void readFailed() { pending_ = false; }

  // Starts over at this rotation, which stays until the first position is seen.
  void restart(bool upsideDown) {
    *this = OrientationTracker();
    upsideDown_ = upsideDown;
  }

  bool upsideDown() const { return upsideDown_; }

 private:
  bool seen_ = false;  // a position has been seen since startup
  bool upsideDown_ = false;
  bool pending_ = false;  // the other rotation has been seen without a break since pendingSince_
  uint32_t pendingSince_ = 0;
};

#ifdef ARDUINO

// Reads the QMI8658 motion sensor and keeps the rotation that shows the picture upright, or the fixed rotation from
// the settings.
class Orientation {
 public:
  // Wire must already run on the I2C pins. With a fixed `rotation` setting the sensor is not started.
  void begin(Settings::Rotation rotation) { setRotation(rotation); }

  // Changes the setting while running, at once. A change to `auto` starts the sensor if needed and keeps the rotation
  // shown until the first position is seen.
  void setRotation(Settings::Rotation rotation);

  // Call from the main loop. Returns true when the rotation changed.
  bool poll();

  bool upsideDown() const { return fixed_ ? fixedUpsideDown_ : tracker_.upsideDown(); }

 private:
  bool startSensor();

  bool fixed_ = false;
  bool fixedUpsideDown_ = false;
  bool sensorReady_ = false;
  uint32_t lastReadMs_ = 0;
  OrientationTracker tracker_;
};

#endif
