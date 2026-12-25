// Host tests for the glucose reading model: pio test -e native
#include <unity.h>

#include "../../src/glucose/glucose.h"

namespace {

GlucoseReading reading(uint16_t mgdl, int64_t timestampMs = 0) {
  GlucoseReading r;
  r.mgdl = mgdl;
  r.timestampMs = timestampMs;
  return r;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_mmol_conversion_divides_by_18_and_rounds_to_one_decimal() {
  TEST_ASSERT_EQUAL(68, reading(123).mmolTenths());   // 6,833 -> 6,8
  TEST_ASSERT_EQUAL(39, reading(70).mmolTenths());    // 3,889 -> 3,9
  TEST_ASSERT_EQUAL(30, reading(54).mmolTenths());    // 3,0
  TEST_ASSERT_EQUAL(100, reading(180).mmolTenths());  // 10,0
  TEST_ASSERT_EQUAL(22, reading(40).mmolTenths());    // 2,222 -> 2,2
  TEST_ASSERT_EQUAL(222, reading(400).mmolTenths());  // 22,222 -> 22,2
  TEST_ASSERT_EQUAL(36, reading(65).mmolTenths());    // 3,611 -> 3,6
  TEST_ASSERT_EQUAL(37, reading(66).mmolTenths());    // 3,667 -> 3,7
}

void test_age_is_measured_from_the_reading_timestamp() {
  const GlucoseReading r = reading(100, 1700000000000LL);
  TEST_ASSERT_TRUE(r.ageMs(1700000180000LL) == 180000);
  TEST_ASSERT_TRUE(r.ageMs(1699999990000LL) == -10000);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_mmol_conversion_divides_by_18_and_rounds_to_one_decimal);
  RUN_TEST(test_age_is_measured_from_the_reading_timestamp);
  return UNITY_END();
}
