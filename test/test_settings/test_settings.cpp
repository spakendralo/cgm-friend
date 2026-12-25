// Host tests for the settings parser: pio test -e native
#include <unity.h>

#include <string>

#include "../../src/settings/settings.h"

namespace {

const std::string REQUIRED =
    "wifi_ssid=HomeNet\n"
    "wifi_password=wifi-secret\n"
    "dexcom_username=jane_doe\n"
    "dexcom_password=dex-secret\n";

bool hasProblem(const SettingsResult &r, const std::string &where, const std::string &reason = "") {
  for (const auto &p : r.problems) {
    if (p.where == where && (reason.empty() || p.reason == reason)) {
      return true;
    }
  }
  return false;
}

// No problem text may contain a password value.
void assertNoSecretsInProblems(const SettingsResult &r, const std::string &secret) {
  for (const auto &p : r.problems) {
    TEST_ASSERT_TRUE(p.where.find(secret) == std::string::npos);
    TEST_ASSERT_TRUE(p.reason.find(secret) == std::string::npos);
  }
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_spec_example_file() {
  const SettingsResult r = Settings::parse(
      "# dexcom-friend settings\n"
      "wifi_ssid=HomeNet\n"
      "wifi_password=secret12\n"
      "dexcom_username=jane_doe\n"
      "dexcom_password=secret\n"
      "# us, ous or jp\n"
      "dexcom_region=ous\n"
      "# mgdl or mmol\n"
      "unit=mmol\n"
      "# thresholds in the unit above\n"
      "urgent_low=3,0\n"
      "low=3,9\n"
      "high=10,0\n"
      "very_high=13,9\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL_STRING("HomeNet", r.settings.wifiSsid.c_str());
  TEST_ASSERT_EQUAL_STRING("jane_doe", r.settings.dexcomUsername.c_str());
  TEST_ASSERT_TRUE(r.settings.dexcomRegion == Settings::Region::OUS);
  TEST_ASSERT_TRUE(r.settings.unit == GlucoseUnit::MmolL);
  TEST_ASSERT_EQUAL(30, r.settings.thresholds.urgentLow);
  TEST_ASSERT_EQUAL(39, r.settings.thresholds.low);
  TEST_ASSERT_EQUAL(100, r.settings.thresholds.high);
  TEST_ASSERT_EQUAL(139, r.settings.thresholds.veryHigh);
}

void test_defaults() {
  const SettingsResult r = Settings::parse(REQUIRED);
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(r.settings.unit == GlucoseUnit::MgDl);
  TEST_ASSERT_TRUE(r.settings.dexcomRegion == Settings::Region::OUS);
  TEST_ASSERT_TRUE(r.settings.brightness == Settings::Brightness::Low);
  TEST_ASSERT_EQUAL(54, r.settings.thresholds.urgentLow);
  TEST_ASSERT_EQUAL(70, r.settings.thresholds.low);
  TEST_ASSERT_EQUAL(180, r.settings.thresholds.high);
  TEST_ASSERT_EQUAL(250, r.settings.thresholds.veryHigh);
}

void test_mmol_defaults() {
  const SettingsResult r = Settings::parse(REQUIRED + "unit=mmol\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(30, r.settings.thresholds.urgentLow);
  TEST_ASSERT_EQUAL(139, r.settings.thresholds.veryHigh);
}

void test_unit_after_thresholds() {
  const SettingsResult r = Settings::parse("low=4.0\n" + REQUIRED + "unit=mmol\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(40, r.settings.thresholds.low);
}

void test_value_is_trimmed_and_keeps_hash_and_equals() {
  const SettingsResult r = Settings::parse(
      "wifi_ssid =  Home Net  \n"
      "wifi_password=  pa#ss=word#1 \n"
      "dexcom_username=jane_doe\n"
      "dexcom_password=#not-a-comment\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL_STRING("Home Net", r.settings.wifiSsid.c_str());
  TEST_ASSERT_EQUAL_STRING("pa#ss=word#1", r.settings.wifiPassword.c_str());
  TEST_ASSERT_EQUAL_STRING("#not-a-comment", r.settings.dexcomPassword.c_str());
}

void test_comments_blank_lines_crlf_and_bom() {
  const SettingsResult r = Settings::parse(
      "\xEF\xBB\xBF# comment\r\n"
      "\r\n"
      "   # indented comment\r\n"
      "wifi_ssid=HomeNet\r\n"
      "wifi_password=wifi-secret\r\n"
      "dexcom_username=jane_doe\r\n"
      "dexcom_password=dex-secret\r\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL_STRING("dex-secret", r.settings.dexcomPassword.c_str());
}

void test_missing_required_keys() {
  const SettingsResult r = Settings::parse("wifi_ssid=HomeNet\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Invalid), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_password", "missing"));
  TEST_ASSERT_TRUE(hasProblem(r, "dexcom_username", "missing"));
  TEST_ASSERT_TRUE(hasProblem(r, "dexcom_password", "missing"));
  TEST_ASSERT_FALSE(hasProblem(r, "wifi_ssid"));
}

void test_empty_file_reports_required_keys() {
  const SettingsResult r = Settings::parse("");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Invalid), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(4, r.problems.size());
}

void test_unknown_key() {
  const SettingsResult r = Settings::parse(REQUIRED + "colour=blue\n");
  TEST_ASSERT_TRUE(hasProblem(r, "colour", "unknown key"));
}

void test_duplicate_key() {
  const SettingsResult r = Settings::parse(REQUIRED + "unit=mgdl\nunit=mmol\n");
  TEST_ASSERT_TRUE(hasProblem(r, "unit", "set more than once"));
}

void test_line_without_equals_is_reported_by_number_without_text() {
  const SettingsResult r = Settings::parse(REQUIRED + "\nmy-secret-password\n");
  TEST_ASSERT_TRUE(hasProblem(r, "line 6"));
  assertNoSecretsInProblems(r, "my-secret-password");
}

void test_passwords_never_in_problems() {
  const SettingsResult r = Settings::parse(
      "wifi_ssid=HomeNet\n"
      "wifi_password=short\n"
      "dexcom_username=jane_doe\n"
      "dexcom_password=dex-secret\n"
      "unit=dex-secret\n");
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_password"));
  assertNoSecretsInProblems(r, "short");
  assertNoSecretsInProblems(r, "dex-secret");
}

void test_invalid_enums() {
  const SettingsResult r = Settings::parse(REQUIRED + "dexcom_region=eu\nunit=mg\nbrightness=off\n");
  TEST_ASSERT_TRUE(hasProblem(r, "dexcom_region"));
  TEST_ASSERT_TRUE(hasProblem(r, "unit"));
  TEST_ASSERT_TRUE(hasProblem(r, "brightness"));
}

void test_brightness_levels() {
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "brightness=high\n").settings.brightness ==
                   Settings::Brightness::High);
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "brightness=medium\n").settings.brightness ==
                   Settings::Brightness::Medium);
}

void test_mgdl_threshold_rules() {
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(REQUIRED + "low=70.5\n"), "low"));
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(REQUIRED + "urgent_low=39\n"), "urgent_low"));
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(REQUIRED + "very_high=401\n"), "very_high"));
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(REQUIRED + "high=-1\n"), "high"));
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok),
                    static_cast<int>(Settings::parse(REQUIRED + "urgent_low=40\nvery_high=400\n").status));
}

void test_mmol_threshold_rules() {
  const std::string mmol = REQUIRED + "unit=mmol\n";
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(mmol + "low=3,95\n"), "low"));
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(mmol + "urgent_low=2,1\n"), "urgent_low"));
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(mmol + "very_high=22,3\n"), "very_high"));
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(mmol + "low=3,\n"), "low"));
  const SettingsResult ok = Settings::parse(mmol + "urgent_low=2,2\nhigh=10\nvery_high=22.2\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(ok.status));
  TEST_ASSERT_EQUAL(22, ok.settings.thresholds.urgentLow);
  TEST_ASSERT_EQUAL(100, ok.settings.thresholds.high);
  TEST_ASSERT_EQUAL(222, ok.settings.thresholds.veryHigh);
}

void test_threshold_in_wrong_unit() {
  const SettingsResult r = Settings::parse(REQUIRED + "unit=mmol\nlow=70\n");
  TEST_ASSERT_TRUE(hasProblem(r, "low"));
}

void test_thresholds_must_increase() {
  const SettingsResult r = Settings::parse(REQUIRED + "low=54\n");
  TEST_ASSERT_TRUE(hasProblem(r, "low", "must be above urgent_low"));
  const SettingsResult r2 = Settings::parse(REQUIRED + "high=260\n");
  TEST_ASSERT_TRUE(hasProblem(r2, "very_high", "must be above high"));
}

void test_empty_required_values() {
  const SettingsResult r = Settings::parse(
      "wifi_ssid=\nwifi_password=\ndexcom_username=\ndexcom_password=\n");
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_ssid"));
  TEST_ASSERT_FALSE(hasProblem(r, "wifi_password"));  // an open network has no password
  TEST_ASSERT_TRUE(hasProblem(r, "dexcom_username"));
  TEST_ASSERT_TRUE(hasProblem(r, "dexcom_password"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_spec_example_file);
  RUN_TEST(test_defaults);
  RUN_TEST(test_mmol_defaults);
  RUN_TEST(test_unit_after_thresholds);
  RUN_TEST(test_value_is_trimmed_and_keeps_hash_and_equals);
  RUN_TEST(test_comments_blank_lines_crlf_and_bom);
  RUN_TEST(test_missing_required_keys);
  RUN_TEST(test_empty_file_reports_required_keys);
  RUN_TEST(test_unknown_key);
  RUN_TEST(test_duplicate_key);
  RUN_TEST(test_line_without_equals_is_reported_by_number_without_text);
  RUN_TEST(test_passwords_never_in_problems);
  RUN_TEST(test_invalid_enums);
  RUN_TEST(test_brightness_levels);
  RUN_TEST(test_mgdl_threshold_rules);
  RUN_TEST(test_mmol_threshold_rules);
  RUN_TEST(test_threshold_in_wrong_unit);
  RUN_TEST(test_thresholds_must_increase);
  RUN_TEST(test_empty_required_values);
  return UNITY_END();
}
