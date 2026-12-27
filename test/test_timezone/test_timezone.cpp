// Host tests for POSIX TZ strings: pio test -e native
#include <unity.h>

#include "../../src/timezone/timezone.h"

namespace {

// Seconds since the epoch of a UTC date and time.
int64_t utc(int year, int month, int day, int hour, int minute) {
  // Days from civil, as in the code under test but written out independently.
  int y = year - (month <= 2 ? 1 : 0);
  const int era = y / 400;
  const int yoe = y - era * 400;
  const int mp = (month + 9) % 12;
  const int doy = (153 * mp + 2) / 5 + day - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int64_t days = static_cast<int64_t>(era) * 146097 + doe - 719468;
  return days * 86400 + hour * 3600 + minute * 60;
}

TimeZone zone(const char *text) {
  TimeZone z;
  TEST_ASSERT_TRUE_MESSAGE(TimeZone::parse(text, z), text);
  return z;
}

const char *const CET = "CET-1CEST,M3.5.0,M10.5.0/3";

}  // namespace

void setUp() {}
void tearDown() {}

// Scenario: Central European daylight saving time
void test_central_european_changeovers() {
  const TimeZone z = zone(CET);
  TEST_ASSERT_EQUAL(60, z.offsetMinutesAt(utc(2026, 3, 29, 0, 59)));
  TEST_ASSERT_EQUAL(120, z.offsetMinutesAt(utc(2026, 3, 29, 1, 0)));
  TEST_ASSERT_EQUAL(120, z.offsetMinutesAt(utc(2026, 10, 25, 0, 59)));
  TEST_ASSERT_EQUAL(60, z.offsetMinutesAt(utc(2026, 10, 25, 1, 0)));
  TEST_ASSERT_EQUAL(60, z.offsetMinutesAt(utc(2026, 1, 1, 0, 0)));
  TEST_ASSERT_EQUAL(60, z.offsetMinutesAt(utc(2026, 12, 31, 23, 59)));
  TEST_ASSERT_EQUAL(120, z.offsetMinutesAt(utc(2026, 7, 1, 12, 30)));
}

void test_last_week_in_a_month_with_five_sundays() {
  // March 2026 has five Sundays, the last on the 29th; March 2027 has four, the last on the 28th.
  const TimeZone z = zone(CET);
  TEST_ASSERT_EQUAL(60, z.offsetMinutesAt(utc(2027, 3, 28, 0, 59)));
  TEST_ASSERT_EQUAL(120, z.offsetMinutesAt(utc(2027, 3, 28, 1, 0)));
}

// Scenario: southern hemisphere
void test_southern_hemisphere() {
  const TimeZone z = zone("AEST-10AEDT,M10.1.0,M4.1.0/3");
  TEST_ASSERT_EQUAL(660, z.offsetMinutesAt(utc(2026, 1, 15, 12, 0)));
  TEST_ASSERT_EQUAL(600, z.offsetMinutesAt(utc(2026, 7, 15, 12, 0)));
  TEST_ASSERT_EQUAL(660, z.offsetMinutesAt(utc(2026, 12, 31, 20, 0)));
  // Ends at 03:00 AEDT on the first Sunday of April 2026, the 5th: 16:00 UTC on the 4th.
  TEST_ASSERT_EQUAL(660, z.offsetMinutesAt(utc(2026, 4, 4, 15, 59)));
  TEST_ASSERT_EQUAL(600, z.offsetMinutesAt(utc(2026, 4, 4, 16, 0)));
}

void test_us_eastern() {
  // Starts at 02:00 EST on the second Sunday of March 2026, the 8th: 07:00 UTC.
  const TimeZone z = zone("EST5EDT,M3.2.0,M11.1.0");
  TEST_ASSERT_EQUAL(-300, z.offsetMinutesAt(utc(2026, 3, 8, 6, 59)));
  TEST_ASSERT_EQUAL(-240, z.offsetMinutesAt(utc(2026, 3, 8, 7, 0)));
}

void test_fixed_offsets_and_bracketed_names() {
  TEST_ASSERT_EQUAL(0, zone("UTC0").offsetMinutesAt(utc(2026, 7, 1, 0, 0)));
  TEST_ASSERT_EQUAL(180, zone("<+03>-3").offsetMinutesAt(utc(2026, 7, 1, 0, 0)));
  TEST_ASSERT_EQUAL(330, zone("IST-5:30").offsetMinutesAt(utc(2026, 7, 1, 0, 0)));
  TEST_ASSERT_EQUAL(-570, zone("<-0930>9:30").offsetMinutesAt(utc(2026, 7, 1, 0, 0)));
}

void test_explicit_dst_offset_and_negative_rule_time() {
  // Greenland uses a rule time of -1 hour, given in local standard time.
  const TimeZone z = zone("<-02>2<-01>,M3.5.0/-1,M10.5.0/0");
  TEST_ASSERT_EQUAL(-120, z.offsetMinutesAt(utc(2026, 1, 1, 0, 0)));
  TEST_ASSERT_EQUAL(-60, z.offsetMinutesAt(utc(2026, 7, 1, 0, 0)));
  const TimeZone lord = zone("<+1030>-10:30<+11>-11,M10.1.0,M4.1.0");
  TEST_ASSERT_EQUAL(660, lord.offsetMinutesAt(utc(2026, 1, 1, 0, 0)));
  TEST_ASSERT_EQUAL(630, lord.offsetMinutesAt(utc(2026, 7, 1, 0, 0)));
}

// Scenario: invalid strings
void test_invalid_strings_are_rejected() {
  const char *const invalid[] = {
      "",
      "CET",
      "CET-1CEST",
      "CET-25",
      "CET-1CEST,M13.1.0,M10.5.0",
      "Europe/Vienna",
      "CE-1",
      "CET-1CEST,M3.5.0",
      "CET-1CEST,M3.6.0,M10.5.0",
      "CET-1CEST,M3.5.7,M10.5.0",
      "CET-1CEST,M0.5.0,M10.5.0",
      "CET-1CEST,J60,M10.5.0",
      "CET-1CEST,M3.5.0,M10.5.0/168",
      "CET-1:60",
      "CET-1 ",
      "<+03-3",
      "CET-1CEST,M3.5.0,M10.5.0,",
  };
  for (const char *text : invalid) {
    TimeZone z;
    z.standardOffsetSec = 42;
    TEST_ASSERT_FALSE_MESSAGE(TimeZone::parse(text, z), text);
    TEST_ASSERT_EQUAL_MESSAGE(42, z.standardOffsetSec, text);
  }
}

void test_common_zones_are_valid() {
  for (const TimeZone::Common &common : TimeZone::common()) {
    TimeZone zone;
    TEST_ASSERT_TRUE_MESSAGE(TimeZone::parse(common.text, zone), common.name);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_central_european_changeovers);
  RUN_TEST(test_last_week_in_a_month_with_five_sundays);
  RUN_TEST(test_southern_hemisphere);
  RUN_TEST(test_us_eastern);
  RUN_TEST(test_fixed_offsets_and_bracketed_names);
  RUN_TEST(test_explicit_dst_offset_and_negative_rule_time);
  RUN_TEST(test_invalid_strings_are_rejected);
  RUN_TEST(test_common_zones_are_valid);
  return UNITY_END();
}
