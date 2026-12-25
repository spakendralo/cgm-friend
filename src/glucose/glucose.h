#pragma once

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

  // The value in tenths of mmol/L: `mgdl / 18.0`, rounded to one decimal place. `68` means 6,8 mmol/L.
  int16_t mmolTenths() const;

  // Age of the reading at `nowMs` (Unix epoch milliseconds), from its own timestamp. Negative if the clocks disagree.
  int64_t ageMs(int64_t nowMs) const;
};
