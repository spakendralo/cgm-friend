// Host tests for the display logic: pio test -e native
#include <unity.h>

#include <algorithm>
#include <cstdlib>
#include <initializer_list>

#include "../../src/display/display.h"

namespace {

constexpr int NO_OFFSET = 9999;  // a reading whose `DT` had no offset

const Settings::Thresholds MGDL = Settings::defaultThresholds(GlucoseUnit::MgDl);   // 54, 70, 180, 250
const Settings::Thresholds MMOL = Settings::defaultThresholds(GlucoseUnit::MmolL);  // 3,0 3,9 10,0 13,9

void assertBand(GlucoseBand expected, int16_t value, const Settings::Thresholds &t) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(display::bandFor(value, t)));
}

GlucoseReading reading(uint16_t mgdl) {
  GlucoseReading r;
  r.mgdl = mgdl;
  return r;
}

}  // namespace

void setUp() {}
void tearDown() {}

// Scenario: low value
void test_low_value_is_in_the_low_band() {
  assertBand(GlucoseBand::Low, 62, MGDL);
}

void test_bands_and_thresholds_fall_toward_in_range() {
  assertBand(GlucoseBand::UrgentLow, 53, MGDL);
  assertBand(GlucoseBand::Low, 54, MGDL);
  assertBand(GlucoseBand::Low, 69, MGDL);
  assertBand(GlucoseBand::InRange, 70, MGDL);
  assertBand(GlucoseBand::InRange, 180, MGDL);
  assertBand(GlucoseBand::High, 181, MGDL);
  assertBand(GlucoseBand::High, 250, MGDL);
  assertBand(GlucoseBand::VeryHigh, 251, MGDL);
}

void test_mmol_band_uses_the_value_as_drawn() {
  // 70 mg/dL is 3,889 mmol/L, drawn as 3,9: equal to the low threshold, so in range.
  const int16_t drawn = display::valueInUnit(reading(70), GlucoseUnit::MmolL);
  TEST_ASSERT_EQUAL(39, drawn);
  assertBand(GlucoseBand::InRange, drawn, MMOL);
  // 69 mg/dL is drawn as 3,8: low.
  assertBand(GlucoseBand::Low, display::valueInUnit(reading(69), GlucoseUnit::MmolL), MMOL);
  TEST_ASSERT_EQUAL(123, display::valueInUnit(reading(123), GlucoseUnit::MgDl));
}

void test_value_format() {
  TEST_ASSERT_EQUAL_STRING("6,8", display::formatValue(68, GlucoseUnit::MmolL).c_str());
  TEST_ASSERT_EQUAL_STRING("10,0", display::formatValue(100, GlucoseUnit::MmolL).c_str());
  TEST_ASSERT_EQUAL_STRING("2,2", display::formatValue(22, GlucoseUnit::MmolL).c_str());
  TEST_ASSERT_EQUAL_STRING("123", display::formatValue(123, GlucoseUnit::MgDl).c_str());
  TEST_ASSERT_EQUAL_STRING("40", display::formatValue(40, GlucoseUnit::MgDl).c_str());
}

void test_age_text() {
  TEST_ASSERT_EQUAL_STRING("just now", display::formatAge(0).c_str());
  TEST_ASSERT_EQUAL_STRING("just now", display::formatAge(59999).c_str());
  TEST_ASSERT_EQUAL_STRING("just now", display::formatAge(-5000).c_str());
  TEST_ASSERT_EQUAL_STRING("1 min ago", display::formatAge(60000).c_str());
  TEST_ASSERT_EQUAL_STRING("3 min ago", display::formatAge(3 * 60000 + 30000).c_str());
  TEST_ASSERT_EQUAL_STRING("59 min ago", display::formatAge(59 * 60000).c_str());
  TEST_ASSERT_EQUAL_STRING("2 h 5 min ago", display::formatAge(125 * 60000LL).c_str());
  TEST_ASSERT_EQUAL_STRING("more than a day ago", display::formatAge(24 * 60 * 60000LL).c_str());
}

// Scenario: stale reading
void test_stale_after_15_minutes() {
  TEST_ASSERT_FALSE(display::isStale(15 * 60000LL));
  TEST_ASSERT_TRUE(display::isStale(15 * 60000LL + 1));
  TEST_ASSERT_TRUE(display::isStale(16 * 60000LL));
  TEST_ASSERT_EQUAL_STRING("16 min ago", display::formatAge(16 * 60000LL).c_str());
}

void test_brightness_cycle() {
  TEST_ASSERT_EQUAL(255, display::BRIGHTNESS_LEVELS[display::brightnessStart(Settings::Brightness::High)]);
  TEST_ASSERT_EQUAL(128, display::BRIGHTNESS_LEVELS[display::brightnessStart(Settings::Brightness::Medium)]);
  TEST_ASSERT_EQUAL(32, display::BRIGHTNESS_LEVELS[display::brightnessStart(Settings::Brightness::Low)]);
  // From high: medium, low, off, then high again.
  size_t i = display::brightnessStart(Settings::Brightness::High);
  const uint8_t expected[] = {128, 32, 0, 255};
  for (uint8_t level : expected) {
    i = display::nextBrightness(i);
    TEST_ASSERT_EQUAL(level, display::BRIGHTNESS_LEVELS[i]);
  }
}

namespace {

constexpr int64_t NOW = 1700000000000LL;
constexpr int64_t MINUTE = 60000;
constexpr int64_t THREE_HOURS = 180 * MINUTE;

GlucoseReading readingAt(uint16_t mgdl, int64_t minutesAgo) {
  GlucoseReading r;
  r.mgdl = mgdl;
  r.timestampMs = NOW - minutesAgo * MINUTE;
  return r;
}

}  // namespace

// Scenario: graph scale is fixed
void test_graph_scale_runs_from_dexcom_minimum_to_very_high() {
  const display::GraphScale mgdl = display::graphScale(GlucoseUnit::MgDl, MGDL);
  TEST_ASSERT_EQUAL_INT16(40, mgdl.bottom);
  TEST_ASSERT_EQUAL_INT16(250, mgdl.top);

  // mmol/L works in tenths: 2,2 to 13,9.
  const display::GraphScale mmol = display::graphScale(GlucoseUnit::MmolL, MMOL);
  TEST_ASSERT_EQUAL_INT16(22, mmol.bottom);
  TEST_ASSERT_EQUAL_INT16(139, mmol.top);
}

// Scenario: graph scale does not resize for extreme readings
void test_graph_places_extreme_readings_at_the_edges() {
  const display::GraphScale scale = display::graphScale(GlucoseUnit::MgDl, MGDL);
  const int16_t height = 100;
  TEST_ASSERT_EQUAL_INT16(height - 1, display::graphY(40, scale, height));
  TEST_ASSERT_EQUAL_INT16(0, display::graphY(250, scale, height));
  TEST_ASSERT_EQUAL_INT16(0, display::graphY(400, scale, height));  // above very high: at the top edge
  const int16_t yHigh = display::graphY(180, scale, height);
  const int16_t yLow = display::graphY(70, scale, height);
  TEST_ASSERT_TRUE(yHigh > 0 && yLow > yHigh && yLow < height - 1);
}

// Scenario: graph with a missing reading
void test_graph_places_dots_by_their_own_time() {
  const int16_t width = 361;  // 30 s per pixel over 3 hours
  GlucoseHistory h;
  for (int m = 0; m <= 60; m += 5) {
    if (m != 20) {
      h.add(readingAt(120, m));
    }
  }
  TEST_ASSERT_EQUAL(12, h.count);
  int16_t previous = -1;
  int16_t widestGap = 0;
  for (size_t i = 0; i < h.count; ++i) {
    int16_t x;
    TEST_ASSERT_TRUE(display::graphX(h.readings[i].timestampMs, NOW, THREE_HOURS, width, x));
    if (previous >= 0 && x - previous > widestGap) {
      widestGap = x - previous;
    }
    previous = x;
  }
  TEST_ASSERT_EQUAL(width - 1, previous);  // the newest reading is at now, the right edge
  TEST_ASSERT_EQUAL(20, widestGap);        // two 5-minute steps where the reading is missing
}

void test_graph_x_window_edges() {
  for (size_t w = 0; w < display::GRAPH_WINDOW_COUNT; ++w) {
    const int64_t windowMs = display::graphWindowMs(w);
    int16_t x;
    TEST_ASSERT_TRUE(display::graphX(NOW - windowMs, NOW, windowMs, 100, x));
    TEST_ASSERT_EQUAL(0, x);
    TEST_ASSERT_TRUE(display::graphX(NOW - windowMs / 2, NOW, windowMs, 101, x));
    TEST_ASSERT_EQUAL(50, x);
    TEST_ASSERT_FALSE(display::graphX(NOW - windowMs - 1, NOW, windowMs, 100, x));
    TEST_ASSERT_TRUE(display::graphX(NOW + MINUTE, NOW, windowMs, 100, x));  // small clock difference: placed at now
    TEST_ASSERT_EQUAL(99, x);
    TEST_ASSERT_FALSE(display::graphX(NOW + 60 * MINUTE, NOW, windowMs, 100, x));
  }
}

void test_graph_windows() {
  TEST_ASSERT_EQUAL(3, display::GRAPH_WINDOW_COUNT);
  TEST_ASSERT_EQUAL_STRING("3H", display::graphWindowLabel(display::GRAPH_WINDOW_START).c_str());
  TEST_ASSERT_EQUAL_STRING("1H", display::graphWindowLabel(0).c_str());
  TEST_ASSERT_EQUAL_STRING("6H", display::graphWindowLabel(2).c_str());
  TEST_ASSERT_EQUAL_INT64(60 * MINUTE, display::graphWindowMs(0));
  TEST_ASSERT_EQUAL_INT64(180 * MINUTE, display::graphWindowMs(1));
  TEST_ASSERT_EQUAL_INT64(360 * MINUTE, display::graphWindowMs(2));
  TEST_ASSERT_EQUAL_INT16(4, display::graphDotRadius(0));
  TEST_ASSERT_EQUAL_INT16(3, display::graphDotRadius(1));
  TEST_ASSERT_EQUAL_INT16(2, display::graphDotRadius(2));
  // A full history covers the 6-hour window.
  TEST_ASSERT_EQUAL(72, GlucoseHistory::CAPACITY);
}

// Scenario: window limits which readings are drawn
void test_window_limits_which_readings_are_drawn() {
  const int64_t ages[] = {30, 120, 300};
  const size_t expected[] = {1, 2, 3};  // readings drawn at 1, 3 and 6 hours
  for (size_t w = 0; w < display::GRAPH_WINDOW_COUNT; ++w) {
    size_t drawn = 0;
    for (int64_t minutesAgo : ages) {
      int16_t x;
      if (display::graphX(readingAt(120, minutesAgo).timestampMs, NOW, display::graphWindowMs(w), 300, x)) {
        ++drawn;
      }
    }
    TEST_ASSERT_EQUAL(expected[w], drawn);
  }
}

// Scenario: graph with a missing reading, in the 1-hour and 6-hour windows
void test_dot_positions_in_each_window() {
  // In a graph 721 px wide, 5 minutes is 60 px at 1 hour, 20 px at 3 hours and 10 px at 6 hours.
  const int16_t width = 721;
  const int16_t step[] = {60, 20, 10};
  for (size_t w = 0; w < display::GRAPH_WINDOW_COUNT; ++w) {
    const int64_t windowMs = display::graphWindowMs(w);
    int16_t newest, previous, missingGapStart, missingGapEnd;
    TEST_ASSERT_TRUE(display::graphX(readingAt(120, 0).timestampMs, NOW, windowMs, width, newest));
    TEST_ASSERT_EQUAL(width - 1, newest);
    TEST_ASSERT_TRUE(display::graphX(readingAt(120, 5).timestampMs, NOW, windowMs, width, previous));
    TEST_ASSERT_EQUAL(step[w], newest - previous);
    // The readings 15 and 25 minutes ago, either side of a missing one, are two steps apart.
    TEST_ASSERT_TRUE(display::graphX(readingAt(120, 25).timestampMs, NOW, windowMs, width, missingGapStart));
    TEST_ASSERT_TRUE(display::graphX(readingAt(120, 15).timestampMs, NOW, windowMs, width, missingGapEnd));
    TEST_ASSERT_EQUAL(2 * step[w], missingGapEnd - missingGapStart);
  }
}

// Swipes and taps
void test_classify_touch() {
  // Scenario: swipe to a longer window
  TEST_ASSERT_EQUAL(static_cast<int>(display::Touch::SwipeLeft),
                    static_cast<int>(display::classifyTouch(200, 100, 120, 110)));
  TEST_ASSERT_EQUAL(static_cast<int>(display::Touch::SwipeRight),
                    static_cast<int>(display::classifyTouch(100, 100, 160, 100)));
  // Scenario: short movement is a tap
  TEST_ASSERT_EQUAL(static_cast<int>(display::Touch::Tap), static_cast<int>(display::classifyTouch(200, 100, 170, 100)));
  TEST_ASSERT_EQUAL(static_cast<int>(display::Touch::Tap), static_cast<int>(display::classifyTouch(200, 100, 141, 100)));
  TEST_ASSERT_EQUAL(static_cast<int>(display::Touch::Tap), static_cast<int>(display::classifyTouch(50, 50, 50, 50)));
  // Mostly vertical: a tap, even when long.
  TEST_ASSERT_EQUAL(static_cast<int>(display::Touch::Tap), static_cast<int>(display::classifyTouch(100, 100, 30, 200)));
  TEST_ASSERT_EQUAL(static_cast<int>(display::Touch::Tap), static_cast<int>(display::classifyTouch(100, 100, 30, 170)));
}

void test_turn_touch() {
  display::Point p = display::turnTouch(10, 20, false);
  TEST_ASSERT_EQUAL(10, p.x);
  TEST_ASSERT_EQUAL(20, p.y);
  p = display::turnTouch(10, 20, true);
  TEST_ASSERT_EQUAL(357, p.x);
  TEST_ASSERT_EQUAL(427, p.y);
  p = display::turnTouch(0, 0, true);
  TEST_ASSERT_EQUAL(367, p.x);
  TEST_ASSERT_EQUAL(447, p.y);
  p = display::turnTouch(367, 447, true);
  TEST_ASSERT_EQUAL(0, p.x);
  TEST_ASSERT_EQUAL(0, p.y);
}

// The viewer of an upside-down picture swipes to their left: on the panel the finger moves to the right.
void test_swipe_while_upside_down() {
  const display::Point start = display::turnTouch(100, 200, true);
  const display::Point end = display::turnTouch(190, 210, true);
  const display::Touch t = display::classifyTouch(start.x, start.y, end.x, end.y);
  TEST_ASSERT_TRUE(t == display::Touch::SwipeLeft);
  const display::TouchOutcome outcome = display::applyTouch(t, 0, display::GRAPH_WINDOW_START);
  TEST_ASSERT_EQUAL(6, display::GRAPH_HOURS[outcome.window]);
  TEST_ASSERT_EQUAL(0, outcome.brightness);
}

void test_swipes_step_the_window_and_stop_at_the_ends() {
  const size_t high = 0;
  size_t w = display::GRAPH_WINDOW_START;
  // Scenario: swipe to a longer window
  display::TouchOutcome o = display::applyTouch(display::Touch::SwipeLeft, high, w);
  TEST_ASSERT_EQUAL(2, o.window);
  TEST_ASSERT_EQUAL(high, o.brightness);
  // Scenario: swipe beyond the longest window
  o = display::applyTouch(display::Touch::SwipeLeft, high, o.window);
  TEST_ASSERT_EQUAL(2, o.window);
  o = display::applyTouch(display::Touch::SwipeRight, high, o.window);
  TEST_ASSERT_EQUAL(1, o.window);
  o = display::applyTouch(display::Touch::SwipeRight, high, o.window);
  TEST_ASSERT_EQUAL(0, o.window);
  o = display::applyTouch(display::Touch::SwipeRight, high, o.window);
  TEST_ASSERT_EQUAL(0, o.window);
  TEST_ASSERT_EQUAL(high, o.brightness);
}

void test_taps_step_the_brightness_only() {
  // Scenario: short movement is a tap
  const display::TouchOutcome o = display::applyTouch(display::Touch::Tap, 0, display::GRAPH_WINDOW_START);
  TEST_ASSERT_EQUAL(128, display::BRIGHTNESS_LEVELS[o.brightness]);
  TEST_ASSERT_EQUAL(display::GRAPH_WINDOW_START, o.window);
}

// Scenario: swipe while the display is off
void test_any_touch_turns_the_display_on_at_high() {
  const size_t off = display::BRIGHTNESS_COUNT - 1;
  TEST_ASSERT_EQUAL(0, display::BRIGHTNESS_LEVELS[off]);
  const display::Touch touches[] = {display::Touch::Tap, display::Touch::SwipeLeft, display::Touch::SwipeRight};
  for (display::Touch t : touches) {
    const display::TouchOutcome o = display::applyTouch(t, off, display::GRAPH_WINDOW_START);
    TEST_ASSERT_EQUAL(255, display::BRIGHTNESS_LEVELS[o.brightness]);
    TEST_ASSERT_EQUAL(display::GRAPH_WINDOW_START, o.window);
  }
}

void test_graph_y_maps_top_to_zero_and_clamps() {
  const display::GraphScale scale{60, 260};
  TEST_ASSERT_EQUAL(0, display::graphY(260, scale, 101));
  TEST_ASSERT_EQUAL(100, display::graphY(60, scale, 101));
  TEST_ASSERT_EQUAL(50, display::graphY(160, scale, 101));
  TEST_ASSERT_EQUAL(0, display::graphY(400, scale, 101));
  TEST_ASSERT_EQUAL(100, display::graphY(20, scale, 101));
}

// Scenario: halves swap every hour
void test_halves_swap_every_hour() {
  TEST_ASSERT_FALSE(display::graphOnTop(0));
  TEST_ASSERT_FALSE(display::graphOnTop(59));
  TEST_ASSERT_TRUE(display::graphOnTop(60));
  TEST_ASSERT_TRUE(display::graphOnTop(119));
  TEST_ASSERT_FALSE(display::graphOnTop(120));
}

// Scenario: drift path
void test_drift_path() {
  const display::Offset start = display::driftOffset(0);
  TEST_ASSERT_EQUAL(0, start.dx);
  TEST_ASSERT_EQUAL(0, start.dy);
  bool seen[9][9] = {};
  display::Offset previous = start;
  for (uint32_t minute = 0; minute <= 1000; ++minute) {
    const display::Offset o = display::driftOffset(minute);
    TEST_ASSERT_TRUE(o.dx >= -display::DRIFT_MAX && o.dx <= display::DRIFT_MAX);
    TEST_ASSERT_TRUE(o.dy >= -display::DRIFT_MAX && o.dy <= display::DRIFT_MAX);
    if (minute > 0) {
      const int step = abs(o.dx - previous.dx) + abs(o.dy - previous.dy);
      TEST_ASSERT_EQUAL(1, step);  // one axis, 1 px
    }
    if (minute < 160) {
      seen[o.dy + 4][o.dx + 4] = true;
    }
    previous = o;
  }
  for (const auto &row : seen) {
    for (bool s : row) {
      TEST_ASSERT_TRUE(s);
    }
  }
}

// 2026-12-26 06:05 UTC and 2026-07-01 12:30 UTC, in Unix epoch milliseconds.
constexpr int64_t DEC_26_0605_UTC_MS = 1798265100000LL;
constexpr int64_t JUL_1_1230_UTC_MS = 1782909000000LL;

GlucoseHistory historyWithOffsets(std::initializer_list<int> offsets) {
  GlucoseHistory h;
  int64_t t = 1000000;
  for (int offset : offsets) {
    GlucoseReading r = reading(120);
    r.timestampMs = t;
    t += 300000;
    if (offset != NO_OFFSET) {
      r.hasUtcOffset = true;
      r.utcOffsetMinutes = static_cast<int16_t>(offset);
    }
    h.add(r);
  }
  return h;
}

void test_clock_format() {
  TEST_ASSERT_EQUAL_STRING("06:05", display::formatClock(DEC_26_0605_UTC_MS, 0).c_str());
  TEST_ASSERT_EQUAL_STRING("07:05", display::formatClock(DEC_26_0605_UTC_MS, 60).c_str());
  TEST_ASSERT_EQUAL_STRING("11:35", display::formatClock(DEC_26_0605_UTC_MS, 330).c_str());
  // Offsets that cross midnight in both directions.
  TEST_ASSERT_EQUAL_STRING("23:05", display::formatClock(DEC_26_0605_UTC_MS, -420).c_str());
  TEST_ASSERT_EQUAL_STRING("00:00", display::formatClock(DEC_26_0605_UTC_MS + (17 * 60 + 55) * 60000LL, 0).c_str());
  // Seconds do not round up.
  TEST_ASSERT_EQUAL_STRING("06:05", display::formatClock(DEC_26_0605_UTC_MS + 59999, 0).c_str());
  TEST_ASSERT_EQUAL_STRING("06:06", display::formatClock(DEC_26_0605_UTC_MS + 60000, 0).c_str());
}

// Scenario: clock from the reading's offset
void test_clock_from_the_readings_offset() {
  const GlucoseHistory h = historyWithOffsets({-300, 60});
  TEST_ASSERT_EQUAL_STRING("07:05", display::clockText(true, DEC_26_0605_UTC_MS, nullptr, h).c_str());
}

void test_clock_uses_the_newest_reading_with_an_offset() {
  const GlucoseHistory h = historyWithOffsets({-300, 60, NO_OFFSET});
  TEST_ASSERT_EQUAL_STRING("07:05", display::clockText(true, DEC_26_0605_UTC_MS, nullptr, h).c_str());
}

// Scenario: time zone setting overrides the reading
void test_time_zone_setting_overrides_the_reading() {
  TimeZone zone;
  TEST_ASSERT_TRUE(TimeZone::parse("CET-1CEST,M3.5.0,M10.5.0/3", zone));
  const GlucoseHistory h = historyWithOffsets({-300});
  TEST_ASSERT_EQUAL_STRING("14:30", display::clockText(true, JUL_1_1230_UTC_MS, &zone, h).c_str());
  TEST_ASSERT_EQUAL_STRING("07:05", display::clockText(true, DEC_26_0605_UTC_MS, &zone, GlucoseHistory()).c_str());
}

// Scenario: clock before the time is known
void test_clock_before_the_time_is_known() {
  TimeZone zone;
  TEST_ASSERT_TRUE(TimeZone::parse("UTC0", zone));
  const GlucoseHistory h = historyWithOffsets({60});
  TEST_ASSERT_EQUAL_STRING("--:--", display::clockText(false, 0, nullptr, h).c_str());
  TEST_ASSERT_EQUAL_STRING("--:--", display::clockText(false, 0, &zone, h).c_str());
}

// Scenario: clock without a local offset
void test_clock_without_a_local_offset() {
  TEST_ASSERT_EQUAL_STRING("--:--", display::clockText(true, DEC_26_0605_UTC_MS, nullptr, GlucoseHistory()).c_str());
  const GlucoseHistory h = historyWithOffsets({NO_OFFSET, NO_OFFSET});
  TEST_ASSERT_EQUAL_STRING("--:--", display::clockText(true, DEC_26_0605_UTC_MS, nullptr, h).c_str());
}

// Scenario: clock keeps moving without new readings
void test_clock_keeps_moving_without_new_readings() {
  const GlucoseHistory h = historyWithOffsets({60});
  TEST_ASSERT_EQUAL_STRING("07:05", display::clockText(true, DEC_26_0605_UTC_MS + 59000, nullptr, h).c_str());
  TEST_ASSERT_EQUAL_STRING("07:06", display::clockText(true, DEC_26_0605_UTC_MS + 60000, nullptr, h).c_str());
}

namespace {

constexpr uint16_t NIGHT_START = 22 * 60;
constexpr uint16_t NIGHT_END = 7 * 60;
constexpr size_t MEDIUM = 1;
constexpr uint32_t MINUTE_MS = 60000;
const int64_t DEC_26_MIDNIGHT_UTC_MS = DEC_26_0605_UTC_MS - (6 * 60 + 5) * 60000LL;

// Day or night at a local time `minutes` after midnight on Dec 26, with the clock set and the time zone UTC.
display::DayPart partAt(int64_t minutes) {
  TimeZone utc;
  TimeZone::parse("UTC0", utc);
  return display::dayPart(true, DEC_26_MIDNIGHT_UTC_MS + minutes * MINUTE_MS, &utc, GlucoseHistory(), NIGHT_START,
                          NIGHT_END);
}

// Runs the timer one minute at a time from local minute `from` up to and including `to`, as the screen would with
// its brightness. `millis()` starts at `startMillis`. Returns the minute the display turned off, or -1.
int64_t runMinutes(display::IdleTimer &idle, size_t &brightness, int64_t from, int64_t to, uint32_t startMillis) {
  int64_t offAt = -1;
  for (int64_t m = from + 1; m <= to; ++m) {
    const uint32_t now = startMillis + static_cast<uint32_t>((m - from) * MINUTE_MS);
    brightness = idle.update(now, partAt(m), brightness);
    if (offAt < 0 && brightness == display::BRIGHTNESS_OFF) {
      offAt = m;
    }
  }
  return offAt;
}

}  // namespace

void test_night_hours() {
  TEST_ASSERT_TRUE(display::isNight(22 * 60, NIGHT_START, NIGHT_END));
  TEST_ASSERT_TRUE(display::isNight(0, NIGHT_START, NIGHT_END));
  TEST_ASSERT_TRUE(display::isNight(7 * 60 - 1, NIGHT_START, NIGHT_END));
  TEST_ASSERT_FALSE(display::isNight(7 * 60, NIGHT_START, NIGHT_END));
  TEST_ASSERT_FALSE(display::isNight(22 * 60 - 1, NIGHT_START, NIGHT_END));
  // Night that does not cross midnight, for someone who sleeps in the day.
  TEST_ASSERT_TRUE(display::isNight(9 * 60, 8 * 60, 15 * 60));
  TEST_ASSERT_FALSE(display::isNight(15 * 60, 8 * 60, 15 * 60));
  TEST_ASSERT_FALSE(display::isNight(7 * 60, 8 * 60, 15 * 60));
}

void test_day_part_uses_the_clocks_local_time() {
  // 06:05 UTC is 07:05 with the reading's +0100 offset: day, though it is still night in UTC.
  const GlucoseHistory h = historyWithOffsets({60});
  TEST_ASSERT_EQUAL(static_cast<int>(display::DayPart::Day),
                    static_cast<int>(display::dayPart(true, DEC_26_0605_UTC_MS, nullptr, h, NIGHT_START, NIGHT_END)));
  TEST_ASSERT_EQUAL(static_cast<int>(display::DayPart::Night),
                    static_cast<int>(display::dayPart(true, DEC_26_0605_UTC_MS, nullptr, historyWithOffsets({0}),
                                                      NIGHT_START, NIGHT_END)));
  // Unknown until the clock is set and while no local offset is known.
  TEST_ASSERT_EQUAL(static_cast<int>(display::DayPart::Unknown),
                    static_cast<int>(display::dayPart(false, 0, nullptr, h, NIGHT_START, NIGHT_END)));
  TEST_ASSERT_EQUAL(static_cast<int>(display::DayPart::Unknown),
                    static_cast<int>(display::dayPart(true, DEC_26_0605_UTC_MS, nullptr, GlucoseHistory(),
                                                      NIGHT_START, NIGHT_END)));
}

// Scenario: display turns off after daytime without a touch
void test_display_turns_off_after_daytime_without_a_touch() {
  display::IdleTimer idle;
  idle.begin(6, 1000);
  size_t brightness = MEDIUM;
  TEST_ASSERT_EQUAL(15 * 60, runMinutes(idle, brightness, 9 * 60, 16 * 60, 1000));
  TEST_ASSERT_TRUE(idle.isOff());
}

// Scenario: night pauses the idle count
void test_night_pauses_the_idle_count() {
  display::IdleTimer idle;
  idle.begin(6, 0);
  size_t brightness = MEDIUM;
  TEST_ASSERT_EQUAL(-1, runMinutes(idle, brightness, 20 * 60, 24 * 60 + 10 * 60 + 59, 0));
  TEST_ASSERT_EQUAL(MEDIUM, brightness);
  idle.begin(6, 0);
  TEST_ASSERT_EQUAL(24 * 60 + 11 * 60, runMinutes(idle, brightness, 20 * 60, 24 * 60 + 12 * 60, 0));
}

// Scenario: night turns the display back on
void test_night_turns_the_display_back_on() {
  display::IdleTimer idle;
  idle.begin(1, 0);
  size_t brightness = MEDIUM;
  TEST_ASSERT_EQUAL(21 * 60, runMinutes(idle, brightness, 20 * 60, 21 * 60 + 59, 0));
  TEST_ASSERT_EQUAL(display::BRIGHTNESS_OFF, brightness);
  brightness = idle.update(22 * 60 * MINUTE_MS, partAt(22 * 60), brightness);
  TEST_ASSERT_EQUAL(MEDIUM, brightness);
  TEST_ASSERT_FALSE(idle.isOff());
  // The count started again from zero: the next morning it takes another full hour of daytime. The minute that ends
  // at 07:00 is the first one counted.
  TEST_ASSERT_EQUAL(24 * 60 + 7 * 60 + 59, runMinutes(idle, brightness, 22 * 60, 24 * 60 + 9 * 60, 22 * 60 * MINUTE_MS));
}

// Scenario: touch after the idle timeout
void test_touch_after_the_idle_timeout_restores_the_level() {
  display::IdleTimer idle;
  idle.begin(1, 0);
  size_t brightness = MEDIUM;
  runMinutes(idle, brightness, 9 * 60, 10 * 60, 0);
  TEST_ASSERT_EQUAL(display::BRIGHTNESS_OFF, brightness);
  size_t restored = 99;
  TEST_ASSERT_TRUE(idle.touched(60 * MINUTE_MS, restored));
  TEST_ASSERT_EQUAL(MEDIUM, restored);
  TEST_ASSERT_FALSE(idle.isOff());
  // The next touch is an ordinary one.
  TEST_ASSERT_FALSE(idle.touched(61 * MINUTE_MS, restored));
}

void test_a_touch_starts_the_count_again() {
  display::IdleTimer idle;
  idle.begin(1, 0);
  size_t brightness = MEDIUM;
  runMinutes(idle, brightness, 9 * 60, 9 * 60 + 50, 0);
  size_t restored;
  TEST_ASSERT_FALSE(idle.touched(50 * MINUTE_MS, restored));
  TEST_ASSERT_EQUAL(10 * 60 + 50, runMinutes(idle, brightness, 9 * 60 + 50, 11 * 60, 50 * MINUTE_MS));
}

// Scenario: display turned off by tap stays off at night
void test_display_turned_off_by_tap_is_left_alone() {
  display::IdleTimer idle;
  idle.begin(1, 0);
  size_t brightness = display::BRIGHTNESS_OFF;
  runMinutes(idle, brightness, 20 * 60, 23 * 60, 0);
  TEST_ASSERT_EQUAL(display::BRIGHTNESS_OFF, brightness);
  TEST_ASSERT_FALSE(idle.isOff());
  size_t restored;
  TEST_ASSERT_FALSE(idle.touched(180 * MINUTE_MS, restored));
  TEST_ASSERT_EQUAL(0u, display::applyTouch(display::Touch::Tap, brightness, display::GRAPH_WINDOW_START).brightness);
}

// Scenario: no idle timeout while the local time is unknown
void test_no_idle_timeout_while_the_local_time_is_unknown() {
  display::IdleTimer idle;
  idle.begin(6, 0);
  size_t brightness = MEDIUM;
  for (uint32_t m = 1; m <= 7 * 60; ++m) {
    brightness = idle.update(m * MINUTE_MS, display::DayPart::Unknown, brightness);
  }
  TEST_ASSERT_EQUAL(MEDIUM, brightness);
}

void test_idle_timeout_of_zero_never_turns_off() {
  display::IdleTimer idle;
  idle.begin(0, 0);
  size_t brightness = MEDIUM;
  TEST_ASSERT_EQUAL(-1, runMinutes(idle, brightness, 7 * 60, 21 * 60, 0));
}

void test_idle_count_survives_a_millis_wrap() {
  display::IdleTimer idle;
  const uint32_t start = 0xFFFFFFFFu - 30 * MINUTE_MS;  // wraps half an hour in
  idle.begin(1, start);
  size_t brightness = MEDIUM;
  TEST_ASSERT_EQUAL(10 * 60, runMinutes(idle, brightness, 9 * 60, 11 * 60, start));
}

// A current in-range reading 6 minutes old, after an attempt that brought it.
GlucoseScreenState currentState() {
  GlucoseScreenState state;
  state.clockSet = true;
  state.nowMs = 1000LL * MINUTE_MS;
  state.hasReading = true;
  state.reading = reading(120);
  state.reading.timestampMs = state.nowMs - 6LL * MINUTE_MS;
  return state;
}

// Scenario: attempt without a new reading
void test_no_entry_sign_after_an_attempt_without_a_new_reading() {
  GlucoseScreenState state = currentState();
  // The age alone does not show the sign.
  TEST_ASSERT_FALSE(display::showsNoEntry(state));
  state.attemptFailed = true;
  TEST_ASSERT_TRUE(display::showsNoEntry(state));
  state.attemptFailed = false;
  state.noNewerReading = true;
  TEST_ASSERT_TRUE(display::showsNoEntry(state));
}

// Scenario: new reading after a missed one
void test_no_entry_sign_ends_with_a_new_reading() {
  GlucoseScreenState state = currentState();
  state.noNewerReading = true;
  TEST_ASSERT_TRUE(display::showsNoEntry(state));
  state.noNewerReading = false;
  state.reading.timestampMs = state.nowMs;
  TEST_ASSERT_FALSE(display::showsNoEntry(state));
}

// Scenario: no-entry sign ends with the current value
void test_no_entry_sign_only_with_a_current_value() {
  GlucoseScreenState state = currentState();
  state.attemptFailed = true;
  state.reading.timestampMs = state.nowMs - 15LL * MINUTE_MS;
  TEST_ASSERT_TRUE(display::showsNoEntry(state));
  state.reading.timestampMs -= 1;
  TEST_ASSERT_FALSE(display::showsNoEntry(state));

  state = currentState();
  state.attemptFailed = true;
  state.hasReading = false;
  TEST_ASSERT_FALSE(display::showsNoEntry(state));

  state = currentState();
  state.attemptFailed = true;
  state.clockSet = false;
  TEST_ASSERT_FALSE(display::showsNoEntry(state));
}

void test_blink_is_one_second_shown_and_one_second_hidden() {
  display::Blink blink;
  TEST_ASSERT_FALSE(blink.update(400, false));
  TEST_ASSERT_TRUE(blink.update(500, true));
  TEST_ASSERT_TRUE(blink.update(1499, true));
  TEST_ASSERT_FALSE(blink.update(1500, true));
  TEST_ASSERT_FALSE(blink.update(2499, true));
  // A late call does not shift the phases after it.
  TEST_ASSERT_TRUE(blink.update(2900, true));
  TEST_ASSERT_FALSE(blink.update(3500, true));
  // It ends at once, and starts visible the next time.
  TEST_ASSERT_FALSE(blink.update(3600, false));
  TEST_ASSERT_TRUE(blink.update(3700, true));
  TEST_ASSERT_TRUE(blink.update(4699, true));
  TEST_ASSERT_FALSE(blink.update(4700, true));
}

void test_blink_survives_a_millis_wrap() {
  display::Blink blink;
  const uint32_t start = 0xFFFFFFFFu - 499;  // wraps half a second in
  TEST_ASSERT_TRUE(blink.update(start, true));
  TEST_ASSERT_TRUE(blink.update(start + 999, true));
  TEST_ASSERT_FALSE(blink.update(start + 1000, true));
  TEST_ASSERT_TRUE(blink.update(start + 2000, true));
}

namespace {

constexpr int64_t REMINDER_MIN_MS = 60000;
constexpr int64_t T0 = 1766700000000LL;  // minute 0 of the reminder tests

// Adds readings of `mgdl` every 5 minutes from minute `from` to minute `to`, both included.
void addRun(GlucoseHistory &h, int from, int to, uint16_t mgdl, GlucoseTrend trend = GlucoseTrend::Flat) {
  for (int m = from; m <= to; m += 5) {
    GlucoseReading r = reading(mgdl);
    r.timestampMs = T0 + m * REMINDER_MIN_MS;
    r.trend = trend;
    h.add(r);
  }
}

std::string remind(display::Reminder &reminder, const GlucoseHistory &h, int minute) {
  return reminder.update(true, T0 + minute * REMINDER_MIN_MS, h);
}

display::Reminder newReminder(const Settings &settings = Settings()) {
  display::Reminder reminder;
  reminder.begin(settings);
  return reminder;
}

void assertText(const char *expected, const std::string &actual) {
  TEST_ASSERT_EQUAL_STRING(expected, actual.c_str());
}

}  // namespace

void test_duration_text() {
  assertText("35 min", display::formatDuration(35 * REMINDER_MIN_MS + 59999));
  assertText("1 h", display::formatDuration(60 * REMINDER_MIN_MS));
  assertText("2 h 5 min", display::formatDuration(125 * REMINDER_MIN_MS));
}

// Scenario: high for a long time
void test_reminder_after_the_high_limit() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, -5, -5, 180);  // equal to `high` is in range
  addRun(h, 0, 115, 181);
  assertText("", remind(reminder, h, 119));
  TEST_ASSERT_FALSE(reminder.isShown());
  addRun(h, 120, 120, 300);  // very high counts as high
  assertText("High for 2 h", remind(reminder, h, 121));
  TEST_ASSERT_TRUE(reminder.isShown());
}

void test_reminder_after_the_low_limit() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 25, 65);
  assertText("", remind(reminder, h, 26));
  addRun(h, 30, 35, 50);  // urgent low counts as low
  assertText("Low for 35 min", remind(reminder, h, 36));
}

void test_reminder_uses_the_value_as_drawn() {
  Settings settings;
  settings.unit = GlucoseUnit::MmolL;
  settings.thresholds = MMOL;
  display::Reminder reminder = newReminder(settings);
  GlucoseHistory h;
  addRun(h, 0, 120, 180);  // 10,0 is in range
  assertText("", remind(reminder, h, 120));
  h.clear();
  addRun(h, 0, 120, 181);  // 10,1 mmol/L
  assertText("High for 2 h", remind(reminder, h, 120));
}

void test_reminder_limit_of_zero_is_off() {
  Settings settings;
  settings.highReminderMinutes = 0;
  display::Reminder reminder = newReminder(settings);
  GlucoseHistory h;
  addRun(h, 0, 300, 250);
  assertText("", remind(reminder, h, 300));
}

// Scenario: already heading back
void test_reminder_hidden_while_heading_back() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 120, 220);
  assertText("High for 2 h", remind(reminder, h, 120));
  for (GlucoseTrend trend : {GlucoseTrend::FortyFiveDown, GlucoseTrend::SingleDown, GlucoseTrend::DoubleDown}) {
    addRun(h, 125, 125, 210, trend);
    assertText("", remind(reminder, h, 125));
  }
  addRun(h, 130, 130, 210);
  assertText("High for 2 h 10 min", remind(reminder, h, 130));
  addRun(h, 135, 135, 215, GlucoseTrend::FortyFiveUp);
  assertText("High for 2 h 15 min", remind(reminder, h, 135));

  GlucoseHistory low;
  addRun(low, 0, 30, 60, GlucoseTrend::FortyFiveUp);
  assertText("", remind(reminder, low, 30));
  addRun(low, 35, 35, 60, GlucoseTrend::FortyFiveDown);
  assertText("Low for 35 min", remind(reminder, low, 35));
}

// Scenario: gap in the readings
void test_a_gap_or_a_reading_in_range_ends_the_run() {
  display::Reminder reminder = newReminder();
  GlucoseHistory gap;
  addRun(gap, 0, 120, 220);
  addRun(gap, 140, 180, 220);
  assertText("", remind(reminder, gap, 180));
  // A gap of exactly 15 minutes is still covered by current readings.
  reminder = newReminder();
  GlucoseHistory small;
  addRun(small, 0, 60, 220);
  addRun(small, 75, 120, 220);
  assertText("High for 2 h", remind(reminder, small, 120));

  reminder = newReminder();
  GlucoseHistory dip;
  addRun(dip, 0, 180, 220);
  addRun(dip, 100, 100, 175);
  assertText("", remind(reminder, dip, 180));
}

void test_no_reminder_without_a_current_reading() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  assertText("", remind(reminder, h, 0));
  addRun(h, 0, 120, 220);
  assertText("", reminder.update(false, T0 + 120 * REMINDER_MIN_MS, h));
  assertText("High for 2 h", remind(reminder, h, 135));  // 15 min old: still current
  assertText("", remind(reminder, h, 136));
  TEST_ASSERT_FALSE(reminder.isShown());
  // The next fetch fills the outage.
  addRun(h, 125, 145, 220);
  assertText("High for 2 h 25 min", remind(reminder, h, 146));
}

void test_run_longer_than_the_history_keeps_its_start() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  for (int m = 0; m <= 480; m += 5) {
    addRun(h, m, m, 220);
    remind(reminder, h, m);
  }
  TEST_ASSERT_TRUE(h.readings[0].timestampMs > T0);
  assertText("High for 8 h", remind(reminder, h, 480));
  // After a restart only the history is known.
  display::Reminder restarted = newReminder();
  assertText("High for 5 h 55 min", remind(restarted, h, 480));
}

void assertSound(display::ReminderSound expected, display::Reminder &reminder) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(reminder.takeSound()));
}

// Scenario: snooze
void test_snooze_is_10_minutes_when_low_and_30_when_high() {
  display::Reminder reminder = newReminder();
  GlucoseHistory low;
  addRun(low, 0, 30, 60);
  assertText("Low for 30 min", remind(reminder, low, 30));
  TEST_ASSERT_EQUAL(10, reminder.snoozeMinutes());
  reminder.snooze(T0 + 31 * REMINDER_MIN_MS);
  TEST_ASSERT_FALSE(reminder.isShown());
  addRun(low, 35, 40, 60);
  assertText("", remind(reminder, low, 40));
  assertText("Low for 40 min", remind(reminder, low, 41));

  reminder = newReminder();
  GlucoseHistory high;
  addRun(high, 0, 120, 220);
  assertText("High for 2 h", remind(reminder, high, 120));
  TEST_ASSERT_EQUAL(30, reminder.snoozeMinutes());
  reminder.snooze(T0 + 120 * REMINDER_MIN_MS);
  addRun(high, 125, 150, 220);
  assertText("", remind(reminder, high, 149));
  assertText("High for 2 h 30 min", remind(reminder, high, 150));
}

// Scenario: ignore
void test_ignore_lasts_until_back_in_range() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 120, 220);
  remind(reminder, h, 120);
  reminder.ignore();
  TEST_ASSERT_FALSE(reminder.isShown());
  addRun(h, 125, 300, 220);
  assertText("", remind(reminder, h, 300));
  // An outage does not end it.
  assertText("", remind(reminder, h, 330));
  addRun(h, 340, 480, 220);
  assertText("", remind(reminder, h, 480));
  addRun(h, 485, 485, 150);
  remind(reminder, h, 485);
  addRun(h, 490, 610, 220);
  assertText("High for 2 h", remind(reminder, h, 610));
}

void test_a_reading_in_range_filled_in_later_ends_ignore() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 30, 60);
  remind(reminder, h, 30);
  reminder.ignore();
  addRun(h, 35, 35, 100);
  addRun(h, 40, 70, 60);  // all fetched at once after an outage
  assertText("Low for 30 min", remind(reminder, h, 70));
}

// Scenario: urgent low after ignore
void test_a_drop_to_urgent_low_ends_ignore_and_snooze() {
  using display::ReminderSound;
  for (bool ignore : {true, false}) {
    display::Reminder reminder = newReminder();
    GlucoseHistory h;
    addRun(h, 0, 30, 60);
    remind(reminder, h, 30);
    ignore ? reminder.ignore() : reminder.snooze(T0 + 30 * REMINDER_MIN_MS);
    assertText("", remind(reminder, h, 31));
    assertSound(ReminderSound::None, reminder);
    addRun(h, 35, 35, 53);
    assertText("Low for 35 min", remind(reminder, h, 35));
    assertSound(ReminderSound::Low, reminder);
    // An answer given at urgent low holds while it stays urgent low, but not for another drop.
    reminder.ignore();
    addRun(h, 40, 40, 50);
    assertText("", remind(reminder, h, 40));
    addRun(h, 45, 45, 60);
    assertText("", remind(reminder, h, 45));
    addRun(h, 50, 50, 50);
    assertText("Low for 50 min", remind(reminder, h, 50));
  }
}

// Scenario: reminder without an answer
void test_sound_every_minute_without_an_answer() {
  using display::ReminderSound;
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 115, 220);
  remind(reminder, h, 119);
  assertSound(ReminderSound::None, reminder);
  addRun(h, 120, 120, 220);
  for (int second = 0; second <= 300; ++second) {
    reminder.update(true, T0 + 120 * REMINDER_MIN_MS + second * 1000, h);
    assertSound(second % 60 == 0 ? ReminderSound::High : ReminderSound::None, reminder);
  }
  reminder.ignore();
  remind(reminder, h, 127);
  assertSound(ReminderSound::None, reminder);
}

void test_changing_trend_does_not_sound_within_a_minute() {
  using display::ReminderSound;
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 30, 60);
  remind(reminder, h, 30);
  assertSound(ReminderSound::Low, reminder);
  addRun(h, 30, 30, 60, GlucoseTrend::FortyFiveUp);
  assertText("", remind(reminder, h, 30));
  addRun(h, 30, 30, 60);
  assertText("Low for 30 min", remind(reminder, h, 30));
  assertSound(ReminderSound::None, reminder);
  // Hidden for longer: no sound while hidden, and one when it is back.
  addRun(h, 35, 35, 60, GlucoseTrend::FortyFiveUp);
  remind(reminder, h, 35);
  assertSound(ReminderSound::None, reminder);
  addRun(h, 40, 40, 60);
  remind(reminder, h, 40);
  assertSound(ReminderSound::Low, reminder);
}

void assertButton(display::ReminderButton expected, display::Point start, display::Point end, bool graphOnTop,
                  display::Offset offset = {}) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected),
                    static_cast<int>(display::reminderButtonAt(start, end, graphOnTop, offset)));
}

void test_reminder_buttons_are_large_and_in_the_graph_half() {
  using display::ReminderButton;
  for (bool onTop : {false, true}) {
    const display::Rect snooze = display::reminderButtonRect(ReminderButton::Snooze, onTop);
    const display::Rect ignore = display::reminderButtonRect(ReminderButton::Ignore, onTop);
    const int top = onTop ? 0 : display::PANEL_HEIGHT / 2;
    for (const display::Rect &r : {snooze, ignore}) {
      TEST_ASSERT_TRUE(r.width >= 170 && r.height >= 100);
      TEST_ASSERT_TRUE(r.x >= display::DRIFT_MAX && r.x + r.width <= display::PANEL_WIDTH - display::DRIFT_MAX);
      TEST_ASSERT_TRUE(r.y >= top + display::DRIFT_MAX);
      TEST_ASSERT_TRUE(r.y + r.height <= top + display::PANEL_HEIGHT / 2 - display::DRIFT_MAX);
    }
    TEST_ASSERT_TRUE(snooze.x + snooze.width < ignore.x);
  }
}

void test_a_button_press_starts_and_ends_on_the_button() {
  using display::ReminderButton;
  assertButton(ReminderButton::Snooze, {90, 336}, {100, 340}, false);
  assertButton(ReminderButton::Ignore, {270, 336}, {270, 336}, false);
  assertButton(ReminderButton::Snooze, {90, 112}, {90, 112}, true);
  assertButton(ReminderButton::None, {90, 112}, {90, 112}, false);    // the value half
  assertButton(ReminderButton::None, {170, 336}, {200, 336}, false);  // from one button to the other
  // The buttons move with the drift.
  const display::Rect r = display::reminderButtonRect(ReminderButton::Snooze, false);
  const display::Point corner = {r.x, r.y};
  assertButton(ReminderButton::Snooze, corner, corner, false);
  assertButton(ReminderButton::None, corner, corner, false, {1, 0});
  assertButton(ReminderButton::Snooze, corner, corner, false, {-4, -4});
}

void test_second_finger_registers() {
  // As recorded on the board.
  const uint8_t none[display::SECOND_FINGER_BYTES] = {0xFF, 0xFF, 0xFF, 0xFF};
  const uint8_t second[display::SECOND_FINGER_BYTES] = {0x41, 0x32, 0x11, 0x12};
  TEST_ASSERT_FALSE(display::hasSecondFinger(none));
  TEST_ASSERT_TRUE(display::hasSecondFinger(second));
}

void test_two_fingers_are_neither_tap_nor_swipe() {
  using display::Touch;
  TEST_ASSERT_TRUE(Touch::TwoFingers == display::classifyTouch(100, 100, 100, 100, true));
  TEST_ASSERT_TRUE(Touch::TwoFingers == display::classifyTouch(200, 100, 100, 100, true));
  TEST_ASSERT_TRUE(Touch::Tap == display::classifyTouch(100, 100, 100, 100));
  const auto on = display::applyTouch(Touch::TwoFingers, 1, 1);
  TEST_ASSERT_EQUAL(1, on.brightness);
  TEST_ASSERT_EQUAL(1, on.window);
  // Scenario: two fingers while the display is off
  const auto off = display::applyTouch(Touch::TwoFingers, display::BRIGHTNESS_OFF, 1);
  TEST_ASSERT_EQUAL(0, off.brightness);
  TEST_ASSERT_EQUAL(1, off.window);
}

// Scenario: changed threshold applies at once
void test_changed_thresholds_apply_to_reminders() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 120, 190);
  assertText("High for 2 h", remind(reminder, h, 120));
  reminder.setThresholds({54, 70, 200, 250}, GlucoseUnit::MgDl);
  assertText("", remind(reminder, h, 120));
  reminder.setThresholds({54, 70, 180, 250}, GlucoseUnit::MgDl);
  assertText("High for 2 h", remind(reminder, h, 120));
}

void test_changed_thresholds_drop_a_start_older_than_the_history() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  for (int m = 0; m <= 480; m += 5) {
    addRun(h, m, m, 220);
    remind(reminder, h, m);
  }
  assertText("High for 8 h", remind(reminder, h, 480));
  reminder.setThresholds({54, 70, 190, 250}, GlucoseUnit::MgDl);
  assertText("High for 5 h 55 min", remind(reminder, h, 480));
}

void test_changed_thresholds_keep_an_ignore() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 120, 220);
  assertText("High for 2 h", remind(reminder, h, 120));
  reminder.ignore();
  reminder.setThresholds({54, 70, 190, 250}, GlucoseUnit::MgDl);
  addRun(h, 125, 125, 220);
  assertText("", remind(reminder, h, 125));
}

// Scenario: reminders switched off while one is shown
void test_switching_reminders_off_and_on() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 120, 220);
  assertText("High for 2 h", remind(reminder, h, 120));
  reminder.setLimits(false, 120, 30);
  TEST_ASSERT_FALSE(reminder.isShown());
  TEST_ASSERT_TRUE(reminder.takeSound() == display::ReminderSound::None);
  assertText("", remind(reminder, h, 122));
  TEST_ASSERT_TRUE(reminder.takeSound() == display::ReminderSound::None);
  reminder.setLimits(true, 120, 30);
  assertText("High for 2 h", remind(reminder, h, 123));
  TEST_ASSERT_TRUE(reminder.takeSound() == display::ReminderSound::High);
}

void test_changed_limits_apply_and_keep_an_ignore() {
  display::Reminder reminder = newReminder();
  GlucoseHistory h;
  addRun(h, 0, 120, 220);
  assertText("High for 2 h", remind(reminder, h, 120));
  reminder.setLimits(true, 125, 30);
  assertText("", remind(reminder, h, 120));
  reminder.setLimits(true, 60, 30);
  assertText("High for 2 h", remind(reminder, h, 120));
  reminder.ignore();
  reminder.setLimits(true, 30, 30);
  assertText("", remind(reminder, h, 120));
}

void test_changed_idle_timeout_starts_the_count_again() {
  constexpr uint32_t HOUR = 60 * 60 * 1000;
  display::IdleTimer idle;
  idle.begin(6, 0);
  TEST_ASSERT_EQUAL(1, idle.update(5 * HOUR, display::DayPart::Day, 1));
  idle.setHours(2);
  TEST_ASSERT_EQUAL(1, idle.update(7 * HOUR - 1, display::DayPart::Day, 1));
  TEST_ASSERT_EQUAL(display::BRIGHTNESS_OFF, idle.update(7 * HOUR, display::DayPart::Day, 1));

  idle.begin(1, 0);
  idle.setHours(0);
  TEST_ASSERT_EQUAL(1, idle.update(9 * HOUR, display::DayPart::Day, 1));
}

void test_menu_values() {
  using Item = ConfigMenu::Item;
  auto text = [](Item item, int value, GlucoseUnit unit = GlucoseUnit::MgDl) {
    const display::MenuValue v = display::menuValue(item, static_cast<int16_t>(value), unit);
    return v.value + "|" + v.unit;
  };
  assertText("180|", text(Item::High, 180));
  assertText("10,0|", text(Item::High, 100, GlucoseUnit::MmolL));
  assertText("On|", text(Item::RemindersOn, 1));
  assertText("Off|", text(Item::RemindersOn, 0));
  assertText("120|min", text(Item::HighReminder, 120));
  assertText("Off|", text(Item::LowReminder, 0));
  assertText("Loud|", text(Item::ReminderVolume, static_cast<int>(Settings::ReminderVolume::Loud)));
  assertText("Normal|", text(Item::ReminderVolume, static_cast<int>(Settings::ReminderVolume::Normal)));
  assertText("Quiet|", text(Item::ReminderVolume, static_cast<int>(Settings::ReminderVolume::Quiet)));
  assertText("6|h", text(Item::IdleOff, 6));
  assertText("Off|", text(Item::IdleOff, 0));
  assertText("22:00|", text(Item::NightStart, 22 * 60));
  assertText("07:15|", text(Item::NightEnd, 7 * 60 + 15));
  assertText("Medium|", text(Item::Brightness, static_cast<int>(Settings::Brightness::Medium)));
  assertText("Auto|", text(Item::Rotation, static_cast<int>(Settings::Rotation::Auto)));
  assertText("0|", text(Item::Rotation, static_cast<int>(Settings::Rotation::Upright)));
  assertText("180|", text(Item::Rotation, static_cast<int>(Settings::Rotation::UpsideDown)));
  assertText("None|", text(Item::Skin, static_cast<int>(Settings::Skin::None)));
  assertText("Christmas|", text(Item::Skin, static_cast<int>(Settings::Skin::Christmas)));
  assertText("mmol/L|", text(Item::Unit, static_cast<int>(GlucoseUnit::MmolL)));
  assertText("Auto|", text(Item::TimeZone, 0));
  assertText("London|", text(Item::TimeZone, 1));
  assertText("Custom|", text(Item::TimeZone, ConfigMenu::OTHER_TIME_ZONE));
}

void test_printable_name() {
  TEST_ASSERT_EQUAL_STRING("Home Net #1", display::printableName("Home Net #1").c_str());
  TEST_ASSERT_EQUAL_STRING("Caf? ?", display::printableName("Caf\xC3\xA9 \xF0\x9F\x98\x80").c_str());
}

// Taps measured on the board: the target, and where the touch was reported.
void test_touches_are_corrected_to_their_target() {
  const display::Point taps[][2] = {{{62, 50}, {41, 48}},     {{184, 50}, {193, 53}},   {{62, 224}, {54, 247}},
                                    {{184, 311}, {199, 344}}, {{306, 311}, {348, 369}}, {{62, 398}, {45, 438}},
                                    {{306, 398}, {355, 446}}};
  for (const auto &tap : taps) {
    const display::Point p = display::aimedPoint(tap[1]);
    TEST_ASSERT_INT16_WITHIN(20, tap[0].x, p.x);
    TEST_ASSERT_INT16_WITHIN(20, tap[0].y, p.y);
  }
}

// The lowest and outermost buttons stay in reach, although touches cannot be reported beyond the panel.
void test_corrected_touches_reach_the_menu_buttons() {
  ConfigMenu menu;
  menu.open(0);
  const display::Point corner = display::aimedPoint({display::PANEL_WIDTH - 1, display::PANEL_HEIGHT - 1});
  const ConfigMenu::Button close = menu.buttons().back();
  TEST_ASSERT_TRUE(corner.x >= close.x && corner.x < close.x + close.width);
  TEST_ASSERT_TRUE(corner.y >= close.y + display::DRIFT_MAX && corner.y < close.y + close.height);
}

void test_snowflakes_fall_and_come_back_in_another_column() {
  for (size_t i = 0; i < display::SNOWFLAKE_COUNT; ++i) {
    int rounds = 0;
    int minY = display::PANEL_HEIGHT;
    int maxY = 0;
    display::Snowflake last = display::snowflakeAt(i, 0);
    for (uint32_t step = 1; step < 2000; ++step) {
      const display::Snowflake flake = display::snowflakeAt(i, step);
      TEST_ASSERT_TRUE(flake.radius >= 7 && flake.radius <= display::SNOWFLAKE_RADIUS_MAX);
      TEST_ASSERT_TRUE(flake.x - flake.radius >= 0 && flake.x + flake.radius < display::PANEL_WIDTH);
      if (flake.y < last.y) {
        ++rounds;
        TEST_ASSERT_TRUE(std::abs(flake.x - last.x) > 20);
        // Neither the last nor the first place shows more than its outermost row.
        TEST_ASSERT_TRUE(last.y > display::PANEL_HEIGHT && flake.y < 0);
      } else {
        TEST_ASSERT_TRUE(flake.y - last.y >= 2 && flake.y - last.y <= 4);
        TEST_ASSERT_TRUE(std::abs(flake.x - last.x) <= 2);
      }
      minY = std::min<int>(minY, flake.y);
      maxY = std::max<int>(maxY, flake.y);
      last = flake;
    }
    TEST_ASSERT_TRUE(rounds >= 8 && minY < 0 && maxY > display::PANEL_HEIGHT);
  }
}

void test_snowflake_shape_is_a_star_inside_its_radius() {
  for (int16_t radius = 7; radius <= display::SNOWFLAKE_RADIUS_MAX; ++radius) {
    int covered = 0;
    for (int16_t y = -radius - 1; y <= radius + 1; ++y) {
      for (int16_t x = -radius - 1; x <= radius + 1; ++x) {
        const uint8_t coverage = display::snowflakeCoverage(x, y, radius);
        TEST_ASSERT_EQUAL(coverage, display::snowflakeCoverage(-x, -y, radius));  // the same upside down
        if (std::abs(x) > radius || std::abs(y) > radius) {
          TEST_ASSERT_EQUAL(0, coverage);
        }
        covered += coverage > 0;
      }
    }
    TEST_ASSERT_EQUAL(255, display::snowflakeCoverage(0, 0, radius));
    TEST_ASSERT_TRUE(display::snowflakeCoverage(0, radius - 2, radius) > 200);  // an arm
    TEST_ASSERT_EQUAL(0, display::snowflakeCoverage(radius - 1, 0, radius));    // between two arms
    TEST_ASSERT_TRUE(covered < (2 * radius + 1) * (2 * radius + 1) * 2 / 3);
  }
}

// Scenario: snowflake near the value
void test_snowflakes_fade_out_around_the_value() {
  const display::Rect value{60, 100, 240, 92};
  auto opacity = [&](int x, int y) {
    return display::snowflakeOpacity({static_cast<int16_t>(x), static_cast<int16_t>(y), 8}, value);
  };
  TEST_ASSERT_EQUAL(255, opacity(180, 40));
  TEST_ASSERT_TRUE(opacity(180, 70) > 0 && opacity(180, 70) < 255);
  TEST_ASSERT_EQUAL(0, opacity(180, 100 - 8 - display::SNOW_CLEAR_PX));
  TEST_ASSERT_EQUAL(0, opacity(180, 146));
  TEST_ASSERT_EQUAL(0, opacity(180, 191 + 8 + display::SNOW_CLEAR_PX));
  TEST_ASSERT_EQUAL(255, opacity(180, 240));
  TEST_ASSERT_EQUAL(0, opacity(52, 146));
  TEST_ASSERT_EQUAL(255, opacity(20, 146));
  TEST_ASSERT_EQUAL(255, display::snowflakeOpacity({180, 146, 8}, display::Rect{}));  // no value on the screen
}

void test_blend() {
  TEST_ASSERT_EQUAL_HEX16(0x1234, display::blend(0x1234, 0xFFFF, 0));
  TEST_ASSERT_EQUAL_HEX16(0xABCD, display::blend(0x1234, 0xABCD, 255));
  TEST_ASSERT_EQUAL_HEX16(0x7BEF, display::blend(0x0000, 0xFFFF, 128));
  TEST_ASSERT_EQUAL_HEX16(0x8410, display::blend(0xFFFF, 0x0000, 128));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_low_value_is_in_the_low_band);
  RUN_TEST(test_bands_and_thresholds_fall_toward_in_range);
  RUN_TEST(test_mmol_band_uses_the_value_as_drawn);
  RUN_TEST(test_value_format);
  RUN_TEST(test_age_text);
  RUN_TEST(test_stale_after_15_minutes);
  RUN_TEST(test_brightness_cycle);
  RUN_TEST(test_graph_scale_runs_from_dexcom_minimum_to_very_high);
  RUN_TEST(test_graph_places_extreme_readings_at_the_edges);
  RUN_TEST(test_graph_places_dots_by_their_own_time);
  RUN_TEST(test_graph_x_window_edges);
  RUN_TEST(test_graph_windows);
  RUN_TEST(test_window_limits_which_readings_are_drawn);
  RUN_TEST(test_dot_positions_in_each_window);
  RUN_TEST(test_classify_touch);
  RUN_TEST(test_turn_touch);
  RUN_TEST(test_swipe_while_upside_down);
  RUN_TEST(test_swipes_step_the_window_and_stop_at_the_ends);
  RUN_TEST(test_taps_step_the_brightness_only);
  RUN_TEST(test_any_touch_turns_the_display_on_at_high);
  RUN_TEST(test_graph_y_maps_top_to_zero_and_clamps);
  RUN_TEST(test_halves_swap_every_hour);
  RUN_TEST(test_drift_path);
  RUN_TEST(test_clock_format);
  RUN_TEST(test_clock_from_the_readings_offset);
  RUN_TEST(test_clock_uses_the_newest_reading_with_an_offset);
  RUN_TEST(test_time_zone_setting_overrides_the_reading);
  RUN_TEST(test_clock_before_the_time_is_known);
  RUN_TEST(test_clock_without_a_local_offset);
  RUN_TEST(test_clock_keeps_moving_without_new_readings);
  RUN_TEST(test_night_hours);
  RUN_TEST(test_day_part_uses_the_clocks_local_time);
  RUN_TEST(test_display_turns_off_after_daytime_without_a_touch);
  RUN_TEST(test_night_pauses_the_idle_count);
  RUN_TEST(test_night_turns_the_display_back_on);
  RUN_TEST(test_touch_after_the_idle_timeout_restores_the_level);
  RUN_TEST(test_a_touch_starts_the_count_again);
  RUN_TEST(test_display_turned_off_by_tap_is_left_alone);
  RUN_TEST(test_no_idle_timeout_while_the_local_time_is_unknown);
  RUN_TEST(test_idle_timeout_of_zero_never_turns_off);
  RUN_TEST(test_idle_count_survives_a_millis_wrap);
  RUN_TEST(test_no_entry_sign_after_an_attempt_without_a_new_reading);
  RUN_TEST(test_no_entry_sign_ends_with_a_new_reading);
  RUN_TEST(test_no_entry_sign_only_with_a_current_value);
  RUN_TEST(test_blink_is_one_second_shown_and_one_second_hidden);
  RUN_TEST(test_blink_survives_a_millis_wrap);
  RUN_TEST(test_duration_text);
  RUN_TEST(test_reminder_after_the_high_limit);
  RUN_TEST(test_reminder_after_the_low_limit);
  RUN_TEST(test_reminder_uses_the_value_as_drawn);
  RUN_TEST(test_reminder_limit_of_zero_is_off);
  RUN_TEST(test_reminder_hidden_while_heading_back);
  RUN_TEST(test_a_gap_or_a_reading_in_range_ends_the_run);
  RUN_TEST(test_no_reminder_without_a_current_reading);
  RUN_TEST(test_run_longer_than_the_history_keeps_its_start);
  RUN_TEST(test_snooze_is_10_minutes_when_low_and_30_when_high);
  RUN_TEST(test_ignore_lasts_until_back_in_range);
  RUN_TEST(test_a_reading_in_range_filled_in_later_ends_ignore);
  RUN_TEST(test_a_drop_to_urgent_low_ends_ignore_and_snooze);
  RUN_TEST(test_sound_every_minute_without_an_answer);
  RUN_TEST(test_changing_trend_does_not_sound_within_a_minute);
  RUN_TEST(test_reminder_buttons_are_large_and_in_the_graph_half);
  RUN_TEST(test_a_button_press_starts_and_ends_on_the_button);
  RUN_TEST(test_second_finger_registers);
  RUN_TEST(test_two_fingers_are_neither_tap_nor_swipe);
  RUN_TEST(test_changed_thresholds_apply_to_reminders);
  RUN_TEST(test_changed_thresholds_drop_a_start_older_than_the_history);
  RUN_TEST(test_changed_thresholds_keep_an_ignore);
  RUN_TEST(test_switching_reminders_off_and_on);
  RUN_TEST(test_changed_limits_apply_and_keep_an_ignore);
  RUN_TEST(test_changed_idle_timeout_starts_the_count_again);
  RUN_TEST(test_menu_values);
  RUN_TEST(test_printable_name);
  RUN_TEST(test_touches_are_corrected_to_their_target);
  RUN_TEST(test_corrected_touches_reach_the_menu_buttons);
  RUN_TEST(test_snowflakes_fall_and_come_back_in_another_column);
  RUN_TEST(test_snowflake_shape_is_a_star_inside_its_radius);
  RUN_TEST(test_snowflakes_fade_out_around_the_value);
  RUN_TEST(test_blend);
  return UNITY_END();
}
