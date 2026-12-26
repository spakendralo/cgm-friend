#pragma once

#include <cstddef>
#include <cstdint>

// Unit a glucose value is shown and configured in. Readings themselves are always stored in mg/dL.
enum class GlucoseUnit {
  MgDl,
  MmolL,
};

// Dexcom trend values.
enum class GlucoseTrend {
  None,
  DoubleUp,
  SingleUp,
  FortyFiveUp,
  Flat,
  FortyFiveDown,
  SingleDown,
  DoubleDown,
  NotComputable,
  RateOutOfRange,
};

// One CGM reading as Dexcom reported it.
struct GlucoseReading {
  uint16_t mgdl = 0;
  GlucoseTrend trend = GlucoseTrend::None;
  int64_t timestampMs = 0;  // when the sensor took the reading, Unix epoch milliseconds, UTC
  bool hasUtcOffset = false;     // whether Dexcom reported the UTC offset of the place it was taken
  int16_t utcOffsetMinutes = 0;  // that offset, east of UTC positive: `+0100` is 60

  // The value in tenths of mmol/L: `mgdl / 18.0`, rounded to one decimal place. `68` means 6,8 mmol/L.
  int16_t mmolTenths() const;

  // Age of the reading at `nowMs` (Unix epoch milliseconds), from its own timestamp. Negative if the clocks disagree.
  int64_t ageMs(int64_t nowMs) const;
};

// The newest readings, oldest first and newest last, at most one per timestamp.
struct GlucoseHistory {
  static constexpr size_t CAPACITY = 72;  // 6 hours at one reading every 5 minutes

  GlucoseReading readings[CAPACITY];
  size_t count = 0;

  // Adds a reading in timestamp order, in any order of calls. A reading with a timestamp already held replaces it.
  // When full, the oldest reading is dropped; a reading older than all of them is ignored.
  void add(const GlucoseReading &reading);

  void clear() { count = 0; }
  bool empty() const { return count == 0; }
  const GlucoseReading &newest() const { return readings[count - 1]; }  // valid when not empty
};
