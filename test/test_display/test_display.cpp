// Host tests for the display logic: pio test -e native
#include <unity.h>

#include <cstdlib>

#include "../../src/display/display.h"

namespace {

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
    TEST_ASSERT_TRUE(display::graphX(h.readings[i].timestampMs, NOW, width, x));
    if (previous >= 0 && x - previous > widestGap) {
      widestGap = x - previous;
    }
    previous = x;
  }
  TEST_ASSERT_EQUAL(width - 1, previous);  // the newest reading is at now, the right edge
  TEST_ASSERT_EQUAL(20, widestGap);        // two 5-minute steps where the reading is missing
}

void test_graph_x_window_edges() {
  int16_t x;
  TEST_ASSERT_TRUE(display::graphX(NOW - display::GRAPH_WINDOW_MS, NOW, 100, x));
  TEST_ASSERT_EQUAL(0, x);
  TEST_ASSERT_TRUE(display::graphX(NOW - display::GRAPH_WINDOW_MS / 2, NOW, 101, x));
  TEST_ASSERT_EQUAL(50, x);
  TEST_ASSERT_FALSE(display::graphX(NOW - display::GRAPH_WINDOW_MS - 1, NOW, 100, x));
  TEST_ASSERT_TRUE(display::graphX(NOW + MINUTE, NOW, 100, x));  // small clock difference: placed at now
  TEST_ASSERT_EQUAL(99, x);
  TEST_ASSERT_FALSE(display::graphX(NOW + 60 * MINUTE, NOW, 100, x));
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
  RUN_TEST(test_graph_y_maps_top_to_zero_and_clamps);
  RUN_TEST(test_halves_swap_every_hour);
  RUN_TEST(test_drift_path);
  return UNITY_END();
}
