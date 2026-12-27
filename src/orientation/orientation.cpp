#include "orientation.h"

#include <cmath>

bool OrientationTracker::update(uint32_t nowMillis, float verticalG, float horizontalG) {
  // Lying flat or on a long edge is no position: the rotation stays as it is.
  if (std::fabs(verticalG) < MIN_VERTICAL_G || std::fabs(verticalG) <= std::fabs(horizontalG)) {
    pending_ = false;
    return false;
  }
  const bool upsideDown = verticalG < 0;
  if (!seen_) {
    seen_ = true;
    const bool changed = upsideDown != upsideDown_;
    upsideDown_ = upsideDown;
    return changed;
  }
  if (upsideDown == upsideDown_) {
    pending_ = false;
    return false;
  }
  if (!pending_) {
    pending_ = true;
    pendingSince_ = nowMillis;
    return false;
  }
  if (nowMillis - pendingSince_ < HOLD_MS) {
    return false;
  }
  upsideDown_ = upsideDown;
  pending_ = false;
  return true;
}

#ifdef ARDUINO

#include <Arduino.h>
#include <Wire.h>
#include <sensor/imu/qmi8658/SensorQMI8658.hpp>

namespace {

constexpr uint32_t READ_INTERVAL_MS = 100;
constexpr float GRAVITY = 9.80665f;

SensorQMI8658 imu;

}  // namespace

void Orientation::setRotation(Settings::Rotation rotation) {
  const bool shown = upsideDown();
  fixed_ = rotation != Settings::Rotation::Auto;
  if (fixed_) {
    fixedUpsideDown_ = rotation == Settings::Rotation::UpsideDown;
    Serial.printf("Orientation: fixed at %s\n", fixedUpsideDown_ ? "180" : "0");
    return;
  }
  sensorReady_ = sensorReady_ || startSensor();
  tracker_.restart(sensorReady_ && shown);
}

bool Orientation::startSensor() {
  Wire.beginTransmission(QMI8658_L_SLAVE_ADDRESS);
  if (Wire.endTransmission() != 0) {
    Serial.println("Orientation: motion sensor not found, keeping 0");
    return false;
  }
  // Wire already runs on the I2C pins, so they are not passed again.
  if (!imu.begin(Wire, QMI8658_L_SLAVE_ADDRESS) || !imu.configAccel(AccelFullScaleRange::FS_2G, 31.25f) ||
      !imu.enableAccel()) {
    Serial.println("Orientation: motion sensor setup failed, keeping 0");
    return false;
  }
  Serial.println("Orientation: following the motion sensor");
  return true;
}

bool Orientation::poll() {
  if (fixed_ || !sensorReady_ || millis() - lastReadMs_ < READ_INTERVAL_MS) {
    return false;
  }
  lastReadMs_ = millis();
  AccelerometerData accel;
  if (!imu.readAccel(accel)) {
    tracker_.readFailed();
    return false;
  }
  // The sensor's x axis runs along the picture's vertical axis, positive when upright; y along the horizontal axis.
  return tracker_.update(lastReadMs_, accel.mps2.x / GRAVITY, accel.mps2.y / GRAVITY);
}

#endif
