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

bool ordered(const GlucoseHistory &h) {
  for (size_t i = 1; i < h.count; ++i) {
    if (h.readings[i - 1].timestampMs >= h.readings[i].timestampMs) {
      return false;
    }
  }
  return true;
}

void test_history_keeps_timestamp_order_newest_last() {
  GlucoseHistory h;
  // Dexcom sends the newest first.
  h.add(reading(130, 3000));
  h.add(reading(120, 2000));
  h.add(reading(110, 1000));
  TEST_ASSERT_EQUAL(3, h.count);
  TEST_ASSERT_TRUE(ordered(h));
  TEST_ASSERT_EQUAL(110, h.readings[0].mgdl);
  TEST_ASSERT_EQUAL(130, h.newest().mgdl);
  h.add(reading(125, 2500));
  TEST_ASSERT_EQUAL(4, h.count);
  TEST_ASSERT_TRUE(ordered(h));
  TEST_ASSERT_EQUAL(125, h.readings[2].mgdl);
}

void test_history_replaces_a_reading_with_the_same_timestamp() {
  GlucoseHistory h;
  h.add(reading(120, 2000));
  h.add(reading(121, 2000));
  TEST_ASSERT_EQUAL(1, h.count);
  TEST_ASSERT_EQUAL(121, h.newest().mgdl);
}

void test_history_drops_the_oldest_when_full() {
  GlucoseHistory h;
  for (size_t i = 0; i < GlucoseHistory::CAPACITY; ++i) {
    h.add(reading(100 + i, 1000 * static_cast<int64_t>(i + 1)));
  }
  TEST_ASSERT_EQUAL(GlucoseHistory::CAPACITY, h.count);
  h.add(reading(50, 500));  // older than everything held: ignored
  TEST_ASSERT_EQUAL(100, h.readings[0].mgdl);
  h.add(reading(200, 1000 * 100));  // newest: the oldest goes
  TEST_ASSERT_EQUAL(GlucoseHistory::CAPACITY, h.count);
  TEST_ASSERT_EQUAL(101, h.readings[0].mgdl);
  TEST_ASSERT_EQUAL(200, h.newest().mgdl);
  h.add(reading(99, 2500));  // between the two oldest: the oldest goes
  TEST_ASSERT_EQUAL(99, h.readings[0].mgdl);
  TEST_ASSERT_TRUE(ordered(h));
  h.clear();
  TEST_ASSERT_TRUE(h.empty());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_mmol_conversion_divides_by_18_and_rounds_to_one_decimal);
  RUN_TEST(test_age_is_measured_from_the_reading_timestamp);
  RUN_TEST(test_history_keeps_timestamp_order_newest_last);
  RUN_TEST(test_history_replaces_a_reading_with_the_same_timestamp);
  RUN_TEST(test_history_drops_the_oldest_when_full);
  return UNITY_END();
}
