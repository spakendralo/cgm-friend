#pragma once

#include <cstdint>
#include <string>
#include <vector>

// A POSIX TZ string, such as `CET-1CEST,M3.5.0,M10.5.0/3`, evaluated without the C library's time zone state.
struct TimeZone {
  // A changeover date `Mm.w.d` with the local time of day it happens at.
  struct Rule {
    uint8_t month = 1;    // 1 to 12
    uint8_t week = 1;     // 1 to 5, where 5 is the last week of the month
    uint8_t weekday = 0;  // 0 is Sunday
    int32_t timeSec = 2 * 3600;
  };

  // Offsets east of UTC, the opposite sign of the TZ string: `CET-1` gives +3600.
  int32_t standardOffsetSec = 0;
  bool hasDst = false;
  int32_t dstOffsetSec = 0;
  Rule dstStart;  // in local standard time
  Rule dstEnd;    // in local daylight saving time

  // Parses a whole TZ string. Returns false, leaving `zone` unchanged, when any part of it is invalid.
  static bool parse(const std::string &text, TimeZone &zone);

  // A time zone to choose by name.
  struct Common {
    const char *name;
    const char *text;  // its TZ string
  };
  static const std::vector<Common> &common();

  // The offset from UTC in minutes at a UTC time, in seconds since the Unix epoch.
  int16_t offsetMinutesAt(int64_t epochSec) const;
};
