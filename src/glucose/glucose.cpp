#include "glucose.h"

#include <cmath>

int16_t GlucoseReading::mmolTenths() const {
  return static_cast<int16_t>(std::lround(mgdl / 18.0 * 10.0));
}

int64_t GlucoseReading::ageMs(int64_t nowMs) const {
  return nowMs - timestampMs;
}
