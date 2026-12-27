#include "timezone.h"

namespace {

bool isDigit(char c) {
  return c >= '0' && c <= '9';
}

bool isLetter(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

// Reads the text between `p` and the end of the string with a small cursor.
struct Cursor {
  const char *p;
  const char *end;

  bool atEnd() const { return p == end; }
  char peek() const { return p < end ? *p : '\0'; }
  bool take(char c) {
    if (peek() == c) {
      ++p;
      return true;
    }
    return false;
  }
};

// A time zone name: 3 or more letters, or anything but `>` inside angle brackets, such as `<+03>`.
bool parseName(Cursor &c) {
  if (c.take('<')) {
    int length = 0;
    while (!c.atEnd() && c.peek() != '>') {
      ++c.p;
      ++length;
    }
    return c.take('>') && length >= 1;
  }
  int length = 0;
  while (isLetter(c.peek())) {
    ++c.p;
    ++length;
  }
  return length >= 3;
}

// Up to `maxDigits` digits as a number from 0 to `max`.
bool parseNumber(Cursor &c, int maxDigits, int max, int &out) {
  int value = 0;
  int digits = 0;
  while (isDigit(c.peek()) && digits < maxDigits) {
    value = value * 10 + (*c.p - '0');
    ++c.p;
    ++digits;
  }
  if (digits == 0 || isDigit(c.peek()) || value > max) {
    return false;
  }
  out = value;
  return true;
}

// `[+|-]hh[:mm[:ss]]` in seconds, with hours up to `maxHours`. The sign is kept as written.
bool parseTime(Cursor &c, int maxHours, int32_t &seconds) {
  int sign = 1;
  if (c.take('-')) {
    sign = -1;
  } else {
    c.take('+');
  }
  int hours = 0;
  int minutes = 0;
  int secs = 0;
  if (!parseNumber(c, 3, maxHours, hours)) {
    return false;
  }
  if (c.take(':')) {
    if (!parseNumber(c, 2, 59, minutes)) {
      return false;
    }
    if (c.take(':') && !parseNumber(c, 2, 59, secs)) {
      return false;
    }
  }
  seconds = sign * (hours * 3600 + minutes * 60 + secs);
  return true;
}

// `Mm.w.d[/time]`.
bool parseRule(Cursor &c, TimeZone::Rule &rule) {
  int month = 0;
  int week = 0;
  int weekday = 0;
  if (!c.take('M') || !parseNumber(c, 2, 12, month) || month < 1 || !c.take('.') || !parseNumber(c, 1, 5, week) ||
      week < 1 || !c.take('.') || !parseNumber(c, 1, 6, weekday)) {
    return false;
  }
  rule.month = static_cast<uint8_t>(month);
  rule.week = static_cast<uint8_t>(week);
  rule.weekday = static_cast<uint8_t>(weekday);
  rule.timeSec = 2 * 3600;
  if (c.take('/')) {
    return parseTime(c, 167, rule.timeSec);
  }
  return true;
}

// Days since 1970-01-01 of a date in the proleptic Gregorian calendar.
int64_t daysFromCivil(int64_t year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

int64_t yearOfDays(int64_t days) {
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(days - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  return static_cast<int64_t>(yoe) + era * 400 + (mp >= 10 ? 1 : 0);
}

int64_t floorDiv(int64_t a, int64_t b) {
  return a / b - ((a % b != 0) && ((a < 0) != (b < 0)));
}

unsigned daysInMonth(int64_t year, unsigned month) {
  static const unsigned DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  return month == 2 && leap ? 29 : DAYS[month - 1];
}

// Local seconds since the epoch at which `rule` happens in `year`.
int64_t ruleLocalSec(const TimeZone::Rule &rule, int64_t year) {
  const int64_t first = daysFromCivil(year, rule.month, 1);
  const int firstWeekday = static_cast<int>(((first % 7) + 7 + 4) % 7);  // 1970-01-01 was a Thursday
  unsigned day = 1 + static_cast<unsigned>((rule.weekday - firstWeekday + 7) % 7) + (rule.week - 1u) * 7;
  while (day > daysInMonth(year, rule.month)) {
    day -= 7;
  }
  return daysFromCivil(year, rule.month, day) * 86400 + rule.timeSec;
}

}  // namespace

bool TimeZone::parse(const std::string &text, TimeZone &zone) {
  Cursor c{text.data(), text.data() + text.size()};
  TimeZone parsed;
  int32_t offset = 0;
  if (!parseName(c) || !parseTime(c, 24, offset)) {
    return false;
  }
  parsed.standardOffsetSec = -offset;
  if (!c.atEnd()) {
    if (!parseName(c)) {
      return false;
    }
    parsed.hasDst = true;
    parsed.dstOffsetSec = parsed.standardOffsetSec + 3600;
    if (c.peek() != ',') {
      if (!parseTime(c, 24, offset)) {
        return false;
      }
      parsed.dstOffsetSec = -offset;
    }
    // No built-in default rule: a daylight saving time name needs its rule.
    if (!c.take(',') || !parseRule(c, parsed.dstStart) || !c.take(',') || !parseRule(c, parsed.dstEnd)) {
      return false;
    }
  }
  if (!c.atEnd()) {
    return false;
  }
  zone = parsed;
  return true;
}

const std::vector<TimeZone::Common> &TimeZone::common() {
  static const std::vector<Common> ZONES = {
      {"London", "GMT0BST,M3.5.0/1,M10.5.0"},
      {"Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"},
      {"Athens", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
      {"Moscow", "MSK-3"},
      {"Dubai", "<+04>-4"},
      {"Karachi", "PKT-5"},
      {"Delhi", "IST-5:30"},
      {"Bangkok", "<+07>-7"},
      {"Singapore", "<+08>-8"},
      {"Tokyo", "JST-9"},
      {"Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
      {"Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
      {"Sao Paulo", "<-03>3"},
      {"Halifax", "AST4ADT,M3.2.0,M11.1.0"},
      {"New York", "EST5EDT,M3.2.0,M11.1.0"},
      {"Chicago", "CST6CDT,M3.2.0,M11.1.0"},
      {"Denver", "MST7MDT,M3.2.0,M11.1.0"},
      {"Phoenix", "MST7"},
      {"Los Angeles", "PST8PDT,M3.2.0,M11.1.0"},
      {"Anchorage", "AKST9AKDT,M3.2.0,M11.1.0"},
      {"Honolulu", "HST10"},
  };
  return ZONES;
}

int16_t TimeZone::offsetMinutesAt(int64_t epochSec) const {
  if (!hasDst) {
    return static_cast<int16_t>(standardOffsetSec / 60);
  }
  const int64_t year = yearOfDays(floorDiv(epochSec + standardOffsetSec, 86400));
  const int64_t start = ruleLocalSec(dstStart, year) - standardOffsetSec;
  const int64_t end = ruleLocalSec(dstEnd, year) - dstOffsetSec;
  // In the southern hemisphere daylight saving time spans the new year, so the end comes first in the year.
  const bool dst = start < end ? (epochSec >= start && epochSec < end) : (epochSec >= start || epochSec < end);
  return static_cast<int16_t>((dst ? dstOffsetSec : standardOffsetSec) / 60);
}
