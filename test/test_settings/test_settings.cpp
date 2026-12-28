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
      "very_high=13,9\n"
      "# optional: overrides the time zone taken from the Dexcom readings\n"
      "timezone=CET-1CEST,M3.5.0,M10.5.0/3\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(!r.settings.timeZoneText.empty());
  TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", r.settings.timeZoneText.c_str());
  TEST_ASSERT_EQUAL(1, static_cast<int>(r.settings.wifiNetworks.size()));
  TEST_ASSERT_EQUAL_STRING("HomeNet", r.settings.wifiNetworks[0].ssid.c_str());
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
  TEST_ASSERT_TRUE(r.settings.rotation == Settings::Rotation::Auto);
  TEST_ASSERT_TRUE(r.settings.skin == Settings::Skin::None);
  TEST_ASSERT_EQUAL(54, r.settings.thresholds.urgentLow);
  TEST_ASSERT_EQUAL(70, r.settings.thresholds.low);
  TEST_ASSERT_EQUAL(180, r.settings.thresholds.high);
  TEST_ASSERT_EQUAL(250, r.settings.thresholds.veryHigh);
  TEST_ASSERT_FALSE(!r.settings.timeZoneText.empty());
  TEST_ASSERT_EQUAL(22 * 60, r.settings.nightStartMinute);
  TEST_ASSERT_EQUAL(7 * 60, r.settings.nightEndMinute);
  TEST_ASSERT_EQUAL(6, r.settings.idleOffHours);
}

void test_night_hours_and_idle_timeout() {
  const SettingsResult r =
      Settings::parse(REQUIRED + "night_start=23:30\nnight_end=6:45\nidle_off_hours=0\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(23 * 60 + 30, r.settings.nightStartMinute);
  TEST_ASSERT_EQUAL(6 * 60 + 45, r.settings.nightEndMinute);
  TEST_ASSERT_EQUAL(0, r.settings.idleOffHours);

  const SettingsResult edges = Settings::parse(REQUIRED + "night_start=00:00\nnight_end=23:59\nidle_off_hours=99\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(edges.status));
  TEST_ASSERT_EQUAL(0, edges.settings.nightStartMinute);
  TEST_ASSERT_EQUAL(23 * 60 + 59, edges.settings.nightEndMinute);
  TEST_ASSERT_EQUAL(99, edges.settings.idleOffHours);
}

void test_invalid_night_hours_and_idle_timeout() {
  for (const char *bad : {"24:00", "7:60", "7", "07:5", "007:00", "7.00", "-1:00", ""}) {
    const SettingsResult r = Settings::parse(REQUIRED + "night_start=" + bad + "\n");
    TEST_ASSERT_TRUE_MESSAGE(hasProblem(r, "night_start", "must be a time from 00:00 to 23:59, such as 22:00"), bad);
  }
  for (const char *bad : {"100", "-1", "1.5", "six", ""}) {
    const SettingsResult r = Settings::parse(REQUIRED + "idle_off_hours=" + bad + "\n");
    TEST_ASSERT_TRUE_MESSAGE(hasProblem(r, "idle_off_hours", "must be a whole number of hours from 0 to 99"), bad);
  }
  // Night must have a length: equal times, also when one of them is the default.
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(REQUIRED + "night_start=6:00\nnight_end=06:00\n"), "night_end",
                              "must differ from the other night time"));
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(REQUIRED + "night_start=07:00\n"), "night_start",
                              "must differ from the other night time"));
}

void test_reminder_limits() {
  const SettingsResult defaults = Settings::parse(REQUIRED);
  TEST_ASSERT_EQUAL(120, defaults.settings.highReminderMinutes);
  TEST_ASSERT_EQUAL(30, defaults.settings.lowReminderMinutes);
  const SettingsResult r = Settings::parse(REQUIRED + "high_reminder_minutes=300\nlow_reminder_minutes=0\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(300, r.settings.highReminderMinutes);
  TEST_ASSERT_EQUAL(0, r.settings.lowReminderMinutes);
  for (const char *key : {"high_reminder_minutes", "low_reminder_minutes"}) {
    for (const char *bad : {"301", "1000", "-1", "1.5", "2h", ""}) {
      const SettingsResult invalid = Settings::parse(REQUIRED + key + "=" + bad + "\n");
      TEST_ASSERT_TRUE_MESSAGE(hasProblem(invalid, key, "must be a whole number of minutes from 0 to 300"), bad);
    }
  }
}

void test_timezone_key() {
  const SettingsResult ok = Settings::parse(REQUIRED + "timezone = <+03>-3\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(ok.status));
  TEST_ASSERT_TRUE(!ok.settings.timeZoneText.empty());
  TEST_ASSERT_EQUAL_STRING("<+03>-3", ok.settings.timeZoneText.c_str());
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "timezone=auto\n").status == SettingsStatus::Ok);
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(REQUIRED + "timezone=<" + std::string(70, 'x') + ">0\n"), "timezone"));

  for (const char *bad : {"Europe/Vienna", "CET-1CEST", ""}) {
    const SettingsResult r = Settings::parse(REQUIRED + "timezone=" + bad + "\n");
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(SettingsStatus::Invalid), static_cast<int>(r.status), bad);
    TEST_ASSERT_TRUE_MESSAGE(hasProblem(r, "timezone", "must be a POSIX TZ string such as CET-1CEST,M3.5.0,M10.5.0/3"),
                             bad);
    TEST_ASSERT_FALSE(!r.settings.timeZoneText.empty());
  }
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
  TEST_ASSERT_EQUAL_STRING("Home Net", r.settings.wifiNetworks[0].ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("pa#ss=word#1", r.settings.wifiNetworks[0].password.c_str());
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
  TEST_ASSERT_EQUAL(2, r.problems.size());
  TEST_ASSERT_TRUE(hasProblem(r, "dexcom_username", "missing"));
  TEST_ASSERT_TRUE(hasProblem(r, "dexcom_password", "missing"));
}

void test_wifi_keys_are_optional() {
  const SettingsResult r = Settings::parse("dexcom_username=jane_doe\ndexcom_password=dex-secret\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(r.settings.wifiNetworks.empty());
  const SettingsResult half = Settings::parse("dexcom_username=j\ndexcom_password=d\nwifi_password=lonely-secret\n");
  TEST_ASSERT_TRUE(hasProblem(half, "wifi_ssid", "missing"));
}

// Scenario: network in the file and added on the device
void test_joined_networks() {
  const std::vector<Settings::WifiNetwork> file = {{"Home", "old-secret"}, {"Office", "office-secret"}};
  const auto added = Settings::withNetwork({{"Home", "new-secret"}}, {"Hotel", ""});
  const auto joined = Settings::joinedNetworks(file, added);
  TEST_ASSERT_EQUAL(3, joined.size());
  TEST_ASSERT_EQUAL_STRING("Home", joined[0].ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("new-secret", joined[0].password.c_str());
  TEST_ASSERT_EQUAL_STRING("Office", joined[1].ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("Hotel", joined[2].ssid.c_str());
  const auto left = Settings::joinedNetworks(file, Settings::withoutNetwork(added, "Home"));
  TEST_ASSERT_EQUAL_STRING("old-secret", left[0].password.c_str());
}

void test_adding_a_name_again_replaces_its_password() {
  const auto added = Settings::withNetwork({{"Hotel", "first-secret"}, {"Phone", ""}}, {"Hotel", "second-secret"});
  TEST_ASSERT_EQUAL(2, added.size());
  TEST_ASSERT_EQUAL_STRING("second-secret", added[0].password.c_str());
}

void test_added_networks_record() {
  std::vector<Settings::WifiNetwork> read;
  TEST_ASSERT_TRUE(Settings::decodeNetworks(Settings::encodeNetworks({}), read));
  TEST_ASSERT_TRUE(read.empty());
  const std::vector<Settings::WifiNetwork> added = {
      {std::string(32, 'x'), std::string(64, 'a')}, {"Caf\xC3\xA9 = #1", ""}, {"3", "12345678"}, {"4", ""}, {"5", ""}};
  const auto record = Settings::encodeNetworks(added);
  TEST_ASSERT_TRUE(Settings::decodeNetworks(record, read));
  TEST_ASSERT_EQUAL(5, read.size());
  for (size_t i = 0; i < added.size(); ++i) {
    TEST_ASSERT_EQUAL_STRING(added[i].ssid.c_str(), read[i].ssid.c_str());
    TEST_ASSERT_EQUAL_STRING(added[i].password.c_str(), read[i].password.c_str());
  }
  // Every shortened record, and one with a byte too many, is damaged.
  for (size_t length = 0; length < record.size(); ++length) {
    TEST_ASSERT_FALSE(Settings::decodeNetworks({record.begin(), record.begin() + length}, read));
    TEST_ASSERT_TRUE(read.empty());
  }
  auto other = record;
  other.push_back(0);
  TEST_ASSERT_FALSE(Settings::decodeNetworks(other, read));
  other = record;
  other[0] = 2;  // another version
  TEST_ASSERT_FALSE(Settings::decodeNetworks(other, read));
  TEST_ASSERT_FALSE(Settings::decodeNetworks(Settings::encodeNetworks({{"Hotel", "short"}}), read));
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

void test_skin() {
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "skin=none\n").settings.skin == Settings::Skin::None);
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "skin=christmas\n").settings.skin == Settings::Skin::Christmas);
  for (const char *bad : {"", "off", "Christmas", "xmas"}) {
    TEST_ASSERT_TRUE_MESSAGE(
        hasProblem(Settings::parse(REQUIRED + "skin=" + bad + "\n"), "skin", "must be none or christmas"), bad);
  }
}

void test_rotation() {
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "rotation=auto\n").settings.rotation == Settings::Rotation::Auto);
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "rotation=0\n").settings.rotation == Settings::Rotation::Upright);
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "rotation=180\n").settings.rotation ==
                   Settings::Rotation::UpsideDown);
  for (const char *bad : {"90", "270", "Auto", "", "180deg"}) {
    const SettingsResult r = Settings::parse(REQUIRED + "rotation=" + bad + "\n");
    TEST_ASSERT_TRUE_MESSAGE(hasProblem(r, "rotation", "must be auto, 0 or 180"), bad);
  }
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

void test_numbered_wifi_networks_in_number_order() {
  const SettingsResult r = Settings::parse(
      "wifi_ssid_4=Office\n"
      "wifi_password_4=office-secret\n" + REQUIRED +
      "wifi_ssid_2=PhoneHotspot\n"
      "wifi_password_2=\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(3, static_cast<int>(r.settings.wifiNetworks.size()));
  TEST_ASSERT_EQUAL_STRING("HomeNet", r.settings.wifiNetworks[0].ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("PhoneHotspot", r.settings.wifiNetworks[1].ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("", r.settings.wifiNetworks[1].password.c_str());
  TEST_ASSERT_EQUAL_STRING("Office", r.settings.wifiNetworks[2].ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("office-secret", r.settings.wifiNetworks[2].password.c_str());
}

void test_five_wifi_networks() {
  std::string text = REQUIRED;
  for (int n = 2; n <= 5; ++n) {
    text += "wifi_ssid_" + std::to_string(n) + "=Net" + std::to_string(n) + "\n";
    text += "wifi_password_" + std::to_string(n) + "=password" + std::to_string(n) + "\n";
  }
  const SettingsResult r = Settings::parse(text);
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(5, static_cast<int>(r.settings.wifiNetworks.size()));
  TEST_ASSERT_EQUAL_STRING("Net5", r.settings.wifiNetworks[4].ssid.c_str());
}

void test_incomplete_wifi_pair_reported_by_missing_key() {
  const SettingsResult r = Settings::parse(REQUIRED +
                                           "wifi_ssid_2=PhoneHotspot\n"
                                           "wifi_password_3=lonely-secret\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Invalid), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_password_2", "missing"));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_ssid_3", "missing"));
  TEST_ASSERT_FALSE(hasProblem(r, "wifi_ssid_2"));
  TEST_ASSERT_FALSE(hasProblem(r, "wifi_password_3"));
  assertNoSecretsInProblems(r, "lonely-secret");
}

void test_invalid_numbered_wifi_values() {
  const SettingsResult r = Settings::parse(REQUIRED +
                                           "wifi_ssid_2=\n"
                                           "wifi_password_2=short\n"
                                           "wifi_ssid_3=ThisSsidIsWayTooLongForWifiNetworks\n"
                                           "wifi_password_3=fine-secret\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Invalid), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_ssid_2", "must be 1 to 32 characters"));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_password_2", "must be empty or 8 to 64 characters"));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_ssid_3", "must be 1 to 32 characters"));
  TEST_ASSERT_FALSE(hasProblem(r, "wifi_password_3"));
  assertNoSecretsInProblems(r, "short");
  assertNoSecretsInProblems(r, "fine-secret");
}

void test_wifi_numbers_outside_2_to_5_are_unknown() {
  const char *reason = "unknown key, Wi-Fi networks are numbered 2 to 5";
  const SettingsResult r = Settings::parse(REQUIRED +
                                           "wifi_ssid_6=Net6\n"
                                           "wifi_password_6=password6\n"
                                           "wifi_ssid_1=Net1\n"
                                           "wifi_ssid_02=Net2\n");
  TEST_ASSERT_EQUAL(static_cast<int>(SettingsStatus::Invalid), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_ssid_6", reason));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_password_6", reason));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_ssid_1", reason));
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_ssid_02", reason));
  assertNoSecretsInProblems(r, "password6");
}

void test_numbered_wifi_key_set_twice() {
  const SettingsResult r = Settings::parse(REQUIRED +
                                           "wifi_ssid_2=PhoneHotspot\n"
                                           "wifi_password_2=first-secret\n"
                                           "wifi_password_2=second-secret\n");
  TEST_ASSERT_TRUE(hasProblem(r, "wifi_password_2", "set more than once"));
  assertNoSecretsInProblems(r, "first-secret");
  assertNoSecretsInProblems(r, "second-secret");
}

namespace {

using Group = Settings::Group;

Settings::Adjustable withThresholds(const Settings::Thresholds &thresholds) {
  Settings s;
  s.thresholds = thresholds;
  return s.adjustable();
}

const Settings::Adjustable FILE_VALUES = Settings().adjustable();  // the defaults, in mg/dL

// Every setting differs from the file's.
Settings::Adjustable savedValues() {
  return {{55, 72, 200, 260}, false, 95, 0, Settings::ReminderVolume::Quiet, Settings::Brightness::High,
          Settings::Rotation::UpsideDown, Settings::Skin::Christmas, 0, 1439, 99, GlucoseUnit::MgDl, "JST-9"};
}

std::vector<uint8_t> encode(Group group, const Settings::Adjustable &values) {
  return Settings::encodeStored(group, values, FILE_VALUES);
}

void assertRejected(Group group, const std::vector<uint8_t> &record,
                    const Settings::Adjustable &file = FILE_VALUES) {
  Settings::Adjustable values = file;
  TEST_ASSERT_FALSE(Settings::decodeStored(group, record, file, values));
  for (Group g : Settings::GROUPS) {
    TEST_ASSERT_TRUE(Settings::sameGroup(g, file, values));  // untouched
  }
}

}  // namespace

// Scenario: stored thresholds override the file
void test_a_stored_group_overrides_the_same_file_and_only_itself() {
  for (Group group : Settings::GROUPS) {
    Settings::Adjustable values = FILE_VALUES;
    // As at startup: the result replaces the file's values in place.
    TEST_ASSERT_TRUE(
        Settings::decodeStored(group, encode(group, savedValues()), values, values));
    for (Group g : Settings::GROUPS) {
      TEST_ASSERT_TRUE(Settings::sameGroup(g, g == group ? savedValues() : FILE_VALUES, values));
    }
  }
}

// Records stored by the firmware that only knew thresholds.
void test_the_threshold_record_keeps_its_format() {
  const std::vector<uint8_t> expected = {1, 0, 55, 0, 72, 0, 200, 0, 4, 1, 54, 0, 70, 0, 180, 0, 250, 0};
  TEST_ASSERT_TRUE(expected == encode(Group::Thresholds, savedValues()));
}

// Scenario: reminders stored before there was a volume
void test_reminders_stored_without_a_volume_get_that_of_the_file() {
  const std::vector<uint8_t> old = {1, 0, 0, 0, 95, 0, 0, 0, 1, 0, 120, 0, 30, 0};
  for (auto volume : {Settings::ReminderVolume::Loud, Settings::ReminderVolume::Normal,
                      Settings::ReminderVolume::Quiet}) {
    Settings::Adjustable file = FILE_VALUES;
    file.reminderVolume = volume;
    Settings::Adjustable values = file;
    TEST_ASSERT_TRUE(Settings::decodeStored(Group::Reminders, old, values, values));
    TEST_ASSERT_FALSE(values.remindersOn);
    TEST_ASSERT_EQUAL(95, values.highReminderMinutes);
    TEST_ASSERT_EQUAL(0, values.lowReminderMinutes);
    TEST_ASSERT_TRUE(values.reminderVolume == volume);
  }
  Settings::Adjustable edited = FILE_VALUES;
  edited.lowReminderMinutes = 25;
  assertRejected(Group::Reminders, old, edited);
}

// Scenario: display settings stored before there was a skin
void test_display_settings_stored_without_a_skin_get_that_of_the_file() {
  const std::vector<uint8_t> old = {1, 0, 0, 0, 2, 0, 2, 0, 0, 0};  // high and 180, over low and auto
  for (auto skin : {Settings::Skin::None, Settings::Skin::Christmas}) {
    Settings::Adjustable file = FILE_VALUES;
    file.skin = skin;
    Settings::Adjustable values = file;
    TEST_ASSERT_TRUE(Settings::decodeStored(Group::Display, old, values, values));
    TEST_ASSERT_TRUE(values.brightness == Settings::Brightness::High);
    TEST_ASSERT_TRUE(values.rotation == Settings::Rotation::UpsideDown);
    TEST_ASSERT_TRUE(values.skin == skin);
  }
  Settings::Adjustable edited = FILE_VALUES;
  edited.brightness = Settings::Brightness::Medium;
  assertRejected(Group::Display, old, edited);
}

void test_an_edited_skin_in_the_file_wins() {
  Settings::Adjustable file = FILE_VALUES;
  file.skin = Settings::Skin::Christmas;
  assertRejected(Group::Display, encode(Group::Display, savedValues()), file);
}

void test_an_edited_volume_in_the_file_wins() {
  Settings::Adjustable file = FILE_VALUES;
  file.reminderVolume = Settings::ReminderVolume::Loud;
  assertRejected(Group::Reminders, encode(Group::Reminders, savedValues()), file);
}

// Scenario: newer file edit wins
void test_a_file_with_any_other_threshold_wins() {
  const auto record = encode(Group::Thresholds, savedValues());
  assertRejected(Group::Thresholds, record, withThresholds({53, 70, 180, 250}));
  assertRejected(Group::Thresholds, record, withThresholds({54, 71, 180, 250}));
  assertRejected(Group::Thresholds, record, withThresholds({54, 70, 170, 250}));
  assertRejected(Group::Thresholds, record, withThresholds({54, 70, 180, 251}));
}

// Scenario: newer file edit wins for its group only, and unrelated file edit
void test_a_file_edit_drops_only_its_own_group() {
  Settings::Adjustable file = FILE_VALUES;
  file.nightStartMinute = 21 * 60;
  assertRejected(Group::NightIdle, encode(Group::NightIdle, savedValues()), file);
  for (Group group : {Group::Thresholds, Group::Reminders, Group::Display}) {
    Settings::Adjustable values = file;
    TEST_ASSERT_TRUE(Settings::decodeStored(group, encode(group, savedValues()), file, values));
  }
}

// Scenario: unit changed
void test_a_changed_unit_drops_only_thresholds() {
  Settings mmol;
  mmol.unit = GlucoseUnit::MmolL;
  mmol.thresholds = Settings::defaultThresholds(GlucoseUnit::MmolL);
  const auto record = encode(Group::Thresholds, savedValues());
  assertRejected(Group::Thresholds, record, mmol.adjustable());
  Settings::Adjustable equalNumbers = FILE_VALUES;
  equalNumbers.unit = GlucoseUnit::MmolL;
  assertRejected(Group::Thresholds, record, equalNumbers);
  for (Group group : {Group::Reminders, Group::Display, Group::NightIdle, Group::Time}) {
    Settings::Adjustable values = mmol.adjustable();
    TEST_ASSERT_TRUE(
        Settings::decodeStored(group, encode(group, savedValues()), values, values));
  }
}

void test_damaged_records_are_rejected() {
  for (Group group : Settings::GROUPS) {
    const auto good = encode(group, savedValues());
    assertRejected(group, {});
    auto record = good;
    record.pop_back();
    assertRejected(group, record);
    record = good;
    record.push_back(0);
    assertRejected(group, record);
    record = good;
    ++record[0];  // another format version
    assertRejected(group, record);
    record = good;
    record[3] = 0xFF;  // a negative first value
    assertRejected(group, record);
  }
}

void test_invalid_stored_values_are_rejected() {
  assertRejected(Group::Thresholds, encode(Group::Thresholds, withThresholds({55, 200, 72, 260})));
  assertRejected(Group::Thresholds, encode(Group::Thresholds, withThresholds({39, 72, 200, 260})));
  assertRejected(Group::Thresholds, encode(Group::Thresholds, withThresholds({55, 72, 200, 401})));
  Settings::Adjustable v = savedValues();
  v.highReminderMinutes = 301;
  assertRejected(Group::Reminders, encode(Group::Reminders, v));
  v = savedValues();
  v.nightEndMinute = v.nightStartMinute;
  assertRejected(Group::NightIdle, encode(Group::NightIdle, v));
  v = savedValues();
  v.nightEndMinute = 1440;
  assertRejected(Group::NightIdle, encode(Group::NightIdle, v));
  v = savedValues();
  v.idleOffHours = 100;
  assertRejected(Group::NightIdle, encode(Group::NightIdle, v));
  auto record = encode(Group::Display, savedValues());
  record[2] = 3;  // no such brightness
  assertRejected(Group::Display, record);
  record = encode(Group::Reminders, savedValues());
  record[8] = 3;  // no such volume
  assertRejected(Group::Reminders, record);
  record = encode(Group::Display, savedValues());
  record[4] = 3;  // no such rotation
  assertRejected(Group::Display, record);
  record = encode(Group::Display, savedValues());
  record[6] = 2;  // no such skin
  assertRejected(Group::Display, record);
}

void test_adjust_sets_every_adjustable_setting() {
  Settings s;
  TEST_ASSERT_TRUE(s.remindersOn);
  s.adjust(savedValues());
  for (Group group : Settings::GROUPS) {
    TEST_ASSERT_TRUE(Settings::sameGroup(group, savedValues(), s.adjustable()));
    TEST_ASSERT_FALSE(Settings::sameGroup(group, FILE_VALUES, s.adjustable()));
  }
}

void test_fields_are_read_back_as_written() {
  Settings::Adjustable mmol = savedValues();
  mmol.unit = GlucoseUnit::MmolL;
  mmol.thresholds = {31, 40, 101, 140};
  TEST_ASSERT_EQUAL_STRING("4,0", Settings::fields(Group::Thresholds, mmol)[2].value.c_str());
  TEST_ASSERT_EQUAL_STRING("22:00", Settings::fields(Group::NightIdle, FILE_VALUES)[0].value.c_str());
  TEST_ASSERT_EQUAL_STRING("07:00", Settings::fields(Group::NightIdle, FILE_VALUES)[1].value.c_str());
  for (Group group : Settings::GROUPS) {
    Settings::Adjustable file = FILE_VALUES;
    file.unit = GlucoseUnit::MmolL;
    file.thresholds = Settings::defaultThresholds(file.unit);
    Settings::Adjustable read = file;
    TEST_ASSERT_TRUE(Settings::readFields(group, Settings::fields(group, mmol), read).empty());
    const auto changed = Settings::changedGroups(file, read);
    TEST_ASSERT_EQUAL(1, changed.size());
    TEST_ASSERT_TRUE(changed[0] == group && Settings::sameGroup(group, mmol, read));
  }
}

void test_wrong_fields_change_nothing() {
  using Fields = std::vector<Settings::Field>;
  Settings::Adjustable values = FILE_VALUES;
  auto problems = [&](Group group, const Fields &fields) {
    const auto all = Settings::readFields(group, fields, values);
    TEST_ASSERT_TRUE(Settings::changedGroups(FILE_VALUES, values).empty());
    std::string text;
    for (const SettingsProblem &p : all) {
      text += p.where + " " + p.reason + ";";
    }
    return text;
  };
  TEST_ASSERT_EQUAL_STRING(
      "high must be above low;",
      problems(Group::Thresholds, {{"urgent_low", "54"}, {"low", "180"}, {"high", "170"}, {"very_high", "250"}, {"unit", "mgdl"}}).c_str());
  TEST_ASSERT_EQUAL_STRING("very_high is missing;",
                           problems(Group::Thresholds, {{"urgent_low", "54"}, {"low", "70"}, {"high", "170"}, {"unit", "mgdl"}}).c_str());
  TEST_ASSERT_EQUAL_STRING(
      "reminders must be on or off;low_reminder_minutes must be a whole number of minutes from 0 to 300;"
      "reminder_volume must be loud, normal or quiet;",
      problems(Group::Reminders,
               {{"reminders", ""}, {"high_reminder_minutes", "10"}, {"low_reminder_minutes", "301"},
                {"reminder_volume", "0"}}).c_str());
  TEST_ASSERT_EQUAL_STRING("rotation must be auto, 0 or 180;",
                           problems(Group::Display, {{"brightness", "high"}, {"rotation", "90"}, {"skin", "none"}}).c_str());
  TEST_ASSERT_EQUAL_STRING(
      "night_end must differ from the other night time;",
      problems(Group::NightIdle, {{"night_start", "7:00"}, {"night_end", " 07:00 "}, {"idle_off_hours", "1"}}).c_str());
}

void test_the_reminder_switch_in_the_file() {
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED).settings.remindersOn);
  const SettingsResult off = Settings::parse(REQUIRED + "reminders=off\nhigh_reminder_minutes=60\n");
  TEST_ASSERT_TRUE(off.status == SettingsStatus::Ok);
  TEST_ASSERT_FALSE(off.settings.remindersOn);
  TEST_ASSERT_EQUAL(60, off.settings.highReminderMinutes);
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED + "reminders=on\n").settings.remindersOn);
  TEST_ASSERT_TRUE(hasProblem(Settings::parse(REQUIRED + "reminders=0\n"), "reminders", "must be on or off"));
}

void test_the_reminder_volume_in_the_file() {
  using Volume = Settings::ReminderVolume;
  TEST_ASSERT_TRUE(Settings::parse(REQUIRED).settings.reminderVolume == Volume::Normal);
  const std::pair<const char *, Volume> all[] = {
      {"loud", Volume::Loud}, {"normal", Volume::Normal}, {"quiet", Volume::Quiet}};
  for (const auto &v : all) {
    const SettingsResult r = Settings::parse(REQUIRED + "reminder_volume=" + v.first + "\n");
    TEST_ASSERT_TRUE(r.status == SettingsStatus::Ok);
    TEST_ASSERT_TRUE(r.settings.reminderVolume == v.second);
  }
  for (const char *bad : {"", "Loud", "off", "0"}) {
    TEST_ASSERT_TRUE_MESSAGE(hasProblem(Settings::parse(REQUIRED + "reminder_volume=" + bad + "\n"), "reminder_volume",
                                        "must be loud, normal or quiet"), bad);
  }
}

void assertThresholds(const Settings::Thresholds &expected, const Settings::Thresholds &t) {
  TEST_ASSERT_EQUAL(expected.urgentLow, t.urgentLow);
  TEST_ASSERT_EQUAL(expected.low, t.low);
  TEST_ASSERT_EQUAL(expected.high, t.high);
  TEST_ASSERT_EQUAL(expected.veryHigh, t.veryHigh);
}

// Scenarios: unit changed on the device, and thresholds too close for the other unit
void test_a_changed_unit_converts_the_thresholds() {
  const Settings::Adjustable mmol = Settings::withUnit(FILE_VALUES, GlucoseUnit::MmolL);
  TEST_ASSERT_TRUE(mmol.unit == GlucoseUnit::MmolL);
  assertThresholds({30, 39, 100, 139}, mmol.thresholds);
  assertThresholds({54, 70, 180, 250}, Settings::withUnit(mmol, GlucoseUnit::MgDl).thresholds);
  assertThresholds({30, 39, 40, 139},
                   Settings::withUnit(withThresholds({54, 70, 71, 250}), GlucoseUnit::MmolL).thresholds);
  assertThresholds({22, 23, 24, 25}, Settings::withUnit(withThresholds({40, 41, 42, 43}), GlucoseUnit::MmolL).thresholds);
  assertThresholds({219, 220, 221, 222},
                   Settings::withUnit(withThresholds({397, 398, 399, 400}), GlucoseUnit::MmolL).thresholds);
}

void test_every_conversion_of_valid_thresholds_is_valid() {
  for (GlucoseUnit unit : {GlucoseUnit::MgDl, GlucoseUnit::MmolL}) {
    const GlucoseUnit other = unit == GlucoseUnit::MgDl ? GlucoseUnit::MmolL : GlucoseUnit::MgDl;
    for (int i = 0; i <= 400; ++i) {
      for (int gap : {1, 2, 7}) {
        Settings::Adjustable a = FILE_VALUES;
        a.unit = unit;
        a.thresholds = {static_cast<int16_t>(i), static_cast<int16_t>(i + gap), static_cast<int16_t>(i + 2 * gap),
                        static_cast<int16_t>(i + 3 * gap)};
        if (Settings::validThresholds(a.thresholds, unit)) {
          TEST_ASSERT_TRUE(Settings::validThresholds(Settings::withUnit(a, other).thresholds, other));
        }
      }
    }
  }
}

void test_a_unit_changed_on_the_device_survives_a_restart() {
  const Settings::Adjustable mmol = Settings::withUnit(savedValues(), GlucoseUnit::MmolL);
  const auto record = encode(Group::Thresholds, mmol);
  TEST_ASSERT_EQUAL(2, record[0]);
  Settings::Adjustable values = FILE_VALUES;
  TEST_ASSERT_TRUE(Settings::decodeStored(Group::Thresholds, record, values, values));
  TEST_ASSERT_TRUE(Settings::sameGroup(Group::Thresholds, mmol, values));
  assertRejected(Group::Thresholds, record, mmol);  // the file now has that unit itself
}

void test_a_unit_read_with_thresholds_converts_them() {
  Settings::Adjustable values = FILE_VALUES;
  std::vector<Settings::Field> fields = {
      {"urgent_low", "54"}, {"low", "70"}, {"high", "200"}, {"very_high", "250"}, {"unit", "mmol"}};
  TEST_ASSERT_TRUE(Settings::readFields(Group::Thresholds, fields, values).empty());
  assertThresholds({30, 39, 111, 139}, values.thresholds);
  fields.back().value = "mg";
  values = FILE_VALUES;
  TEST_ASSERT_EQUAL(1, Settings::readFields(Group::Thresholds, fields, values).size());
  TEST_ASSERT_TRUE(Settings::sameGroup(Group::Thresholds, FILE_VALUES, values));
}

// Scenario: time zone stored together with a region
void test_a_time_zone_stored_with_a_region_is_kept_without_it() {
  // Region jp with `JST-9`, stored when the file gave ous and `UTC0`.
  const std::vector<uint8_t> old = {1, 0, 2, 0, 5, 0, 'J', 0, 'S', 0, 'T', 0, '-', 0, '9', 0,
                                    1, 0, 4, 0, 'U', 0, 'T', 0, 'C', 0, '0', 0};
  const SettingsResult file = Settings::parse(REQUIRED + "dexcom_region=us\ntimezone=UTC0\n");
  Settings settings = file.settings;
  Settings::Adjustable values = settings.adjustable();
  TEST_ASSERT_TRUE(Settings::decodeStored(Group::Time, old, values, values));
  settings.adjust(values);
  TEST_ASSERT_EQUAL_STRING("JST-9", settings.timeZoneText.c_str());
  TEST_ASSERT_TRUE(settings.dexcomRegion == Settings::Region::US);
  assertRejected(Group::Time, old);  // the file has another time zone now
  for (size_t size = 0; size < old.size(); ++size) {
    assertRejected(Group::Time, std::vector<uint8_t>(old.begin(), old.begin() + size), file.settings.adjustable());
  }
}

void test_an_edited_time_zone_wins_and_auto_is_kept() {
  const auto record = encode(Group::Time, savedValues());
  Settings::Adjustable file = FILE_VALUES;
  file.timeZoneText = "HST10";
  assertRejected(Group::Time, record, file);
  Settings::Adjustable toAuto = file;
  toAuto.timeZoneText.clear();
  Settings::Adjustable values = file;
  TEST_ASSERT_TRUE(Settings::decodeStored(Group::Time, Settings::encodeStored(Group::Time, toAuto, file),
                                          values, values));
  TEST_ASSERT_TRUE(values.timeZoneText.empty());
  Settings::Adjustable invalid = file;
  invalid.timeZoneText = "CET-1CEST";
  assertRejected(Group::Time, Settings::encodeStored(Group::Time, invalid, file), file);
}

void test_known_networks_tell_where_they_come_from() {
  const auto known = Settings::knownNetworks({{"Home", ""}, {"Office", ""}}, {{"Home", ""}, {"Hotel", ""}});
  TEST_ASSERT_EQUAL(3, known.size());
  TEST_ASSERT_FALSE(known[0].fromFile);
  TEST_ASSERT_TRUE(known[1].fromFile);
  TEST_ASSERT_FALSE(known[2].fromFile);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_spec_example_file);
  RUN_TEST(test_defaults);
  RUN_TEST(test_timezone_key);
  RUN_TEST(test_night_hours_and_idle_timeout);
  RUN_TEST(test_invalid_night_hours_and_idle_timeout);
  RUN_TEST(test_reminder_limits);
  RUN_TEST(test_mmol_defaults);
  RUN_TEST(test_unit_after_thresholds);
  RUN_TEST(test_value_is_trimmed_and_keeps_hash_and_equals);
  RUN_TEST(test_comments_blank_lines_crlf_and_bom);
  RUN_TEST(test_missing_required_keys);
  RUN_TEST(test_empty_file_reports_required_keys);
  RUN_TEST(test_wifi_keys_are_optional);
  RUN_TEST(test_joined_networks);
  RUN_TEST(test_adding_a_name_again_replaces_its_password);
  RUN_TEST(test_added_networks_record);
  RUN_TEST(test_unknown_key);
  RUN_TEST(test_duplicate_key);
  RUN_TEST(test_line_without_equals_is_reported_by_number_without_text);
  RUN_TEST(test_passwords_never_in_problems);
  RUN_TEST(test_invalid_enums);
  RUN_TEST(test_brightness_levels);
  RUN_TEST(test_rotation);
  RUN_TEST(test_skin);
  RUN_TEST(test_mgdl_threshold_rules);
  RUN_TEST(test_mmol_threshold_rules);
  RUN_TEST(test_threshold_in_wrong_unit);
  RUN_TEST(test_thresholds_must_increase);
  RUN_TEST(test_empty_required_values);
  RUN_TEST(test_numbered_wifi_networks_in_number_order);
  RUN_TEST(test_five_wifi_networks);
  RUN_TEST(test_incomplete_wifi_pair_reported_by_missing_key);
  RUN_TEST(test_invalid_numbered_wifi_values);
  RUN_TEST(test_wifi_numbers_outside_2_to_5_are_unknown);
  RUN_TEST(test_numbered_wifi_key_set_twice);
  RUN_TEST(test_a_stored_group_overrides_the_same_file_and_only_itself);
  RUN_TEST(test_the_threshold_record_keeps_its_format);
  RUN_TEST(test_reminders_stored_without_a_volume_get_that_of_the_file);
  RUN_TEST(test_an_edited_volume_in_the_file_wins);
  RUN_TEST(test_display_settings_stored_without_a_skin_get_that_of_the_file);
  RUN_TEST(test_an_edited_skin_in_the_file_wins);
  RUN_TEST(test_a_file_with_any_other_threshold_wins);
  RUN_TEST(test_a_file_edit_drops_only_its_own_group);
  RUN_TEST(test_a_changed_unit_drops_only_thresholds);
  RUN_TEST(test_damaged_records_are_rejected);
  RUN_TEST(test_invalid_stored_values_are_rejected);
  RUN_TEST(test_adjust_sets_every_adjustable_setting);
  RUN_TEST(test_fields_are_read_back_as_written);
  RUN_TEST(test_wrong_fields_change_nothing);
  RUN_TEST(test_the_reminder_switch_in_the_file);
  RUN_TEST(test_the_reminder_volume_in_the_file);
  RUN_TEST(test_a_changed_unit_converts_the_thresholds);
  RUN_TEST(test_every_conversion_of_valid_thresholds_is_valid);
  RUN_TEST(test_a_unit_changed_on_the_device_survives_a_restart);
  RUN_TEST(test_a_unit_read_with_thresholds_converts_them);
  RUN_TEST(test_a_time_zone_stored_with_a_region_is_kept_without_it);
  RUN_TEST(test_an_edited_time_zone_wins_and_auto_is_kept);
  RUN_TEST(test_known_networks_tell_where_they_come_from);
  return UNITY_END();
}
