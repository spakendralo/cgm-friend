#include "glucose.h"

#include <cmath>

int16_t GlucoseReading::mmolTenths() const {
  return static_cast<int16_t>(std::lround(mgdl / 18.0 * 10.0));
}

int64_t GlucoseReading::ageMs(int64_t nowMs) const {
  return nowMs - timestampMs;
}

void GlucoseHistory::add(const GlucoseReading &reading) {
  size_t at = count;  // insertion point: after every reading that is not newer
  while (at > 0 && readings[at - 1].timestampMs > reading.timestampMs) {
    --at;
  }
  if (at > 0 && readings[at - 1].timestampMs == reading.timestampMs) {
    readings[at - 1] = reading;
    return;
  }
  if (count == CAPACITY) {
    if (at == 0) {
      return;
    }
    // Drop the oldest and shift the older part down by one.
    for (size_t i = 1; i < at; ++i) {
      readings[i - 1] = readings[i];
    }
    readings[at - 1] = reading;
    return;
  }
  for (size_t i = count; i > at; --i) {
    readings[i] = readings[i - 1];
  }
  readings[at] = reading;
  ++count;
}
