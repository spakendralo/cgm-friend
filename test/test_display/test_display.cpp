// Host tests for the display logic: pio test -e native
#include <unity.h>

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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_low_value_is_in_the_low_band);
  RUN_TEST(test_bands_and_thresholds_fall_toward_in_range);
  RUN_TEST(test_mmol_band_uses_the_value_as_drawn);
  RUN_TEST(test_value_format);
  RUN_TEST(test_age_text);
  RUN_TEST(test_stale_after_15_minutes);
  RUN_TEST(test_brightness_cycle);
  return UNITY_END();
}
