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
};
