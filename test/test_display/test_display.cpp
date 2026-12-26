// Host tests for the display logic: pio test -e native
#include <unity.h>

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
  return UNITY_END();
}
