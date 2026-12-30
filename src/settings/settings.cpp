#include "settings.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>

#ifdef ARDUINO
#include <Arduino.h>
#include <FS.h>
#include <Preferences.h>
#include <SD_MMC.h>
#endif

namespace {

constexpr const char *KEY_WIFI_SSID = "wifi_ssid";
constexpr const char *KEY_WIFI_PASSWORD = "wifi_password";
constexpr const char *KEY_DEXCOM_USERNAME = "dexcom_username";
constexpr const char *KEY_DEXCOM_PASSWORD = "dexcom_password";
constexpr const char *KEY_DEXCOM_REGION = "dexcom_region";
constexpr const char *KEY_UNIT = "unit";
constexpr const char *KEY_URGENT_LOW = "urgent_low";
constexpr const char *KEY_LOW = "low";
constexpr const char *KEY_HIGH = "high";
constexpr const char *KEY_VERY_HIGH = "very_high";
constexpr const char *KEY_BRIGHTNESS = "brightness";
constexpr const char *KEY_TIMEZONE = "timezone";
constexpr const char *KEY_NIGHT_START = "night_start";
constexpr const char *KEY_NIGHT_END = "night_end";
constexpr const char *KEY_IDLE_OFF_HOURS = "idle_off_hours";
constexpr const char *KEY_ROTATION = "rotation";
constexpr const char *KEY_SKIN = "skin";
constexpr const char *KEY_HIGH_REMINDER_MINUTES = "high_reminder_minutes";
constexpr const char *KEY_LOW_REMINDER_MINUTES = "low_reminder_minutes";

constexpr const char *KEY_REMINDERS = "reminders";
constexpr const char *KEY_REMINDER_VOLUME = "reminder_volume";

constexpr const char *KNOWN_KEYS[] = {
    KEY_WIFI_SSID, KEY_WIFI_PASSWORD,
    "wifi_ssid_2", "wifi_password_2", "wifi_ssid_3", "wifi_password_3",
    "wifi_ssid_4", "wifi_password_4", "wifi_ssid_5", "wifi_password_5",
    KEY_DEXCOM_USERNAME, KEY_DEXCOM_PASSWORD,
    KEY_DEXCOM_REGION, KEY_UNIT, KEY_URGENT_LOW, KEY_LOW, KEY_HIGH, KEY_VERY_HIGH,
    KEY_BRIGHTNESS, KEY_TIMEZONE, KEY_NIGHT_START, KEY_NIGHT_END, KEY_IDLE_OFF_HOURS,
    KEY_ROTATION, KEY_SKIN, KEY_REMINDERS, KEY_HIGH_REMINDER_MINUTES, KEY_LOW_REMINDER_MINUTES, KEY_REMINDER_VOLUME,
};
constexpr size_t KEY_COUNT = sizeof(KNOWN_KEYS) / sizeof(KNOWN_KEYS[0]);

// Dexcom's reporting range, in whole mg/dL and in tenths of mmol/L.
constexpr int MGDL_MIN = 40;
constexpr int MGDL_MAX = 400;
constexpr int MMOL_TENTHS_MIN = 22;
constexpr int MMOL_TENTHS_MAX = 222;

// A record of a stored group: version, unit of the stored thresholds, then the stored and the file's values as
// little-endian 16-bit numbers. Version 2 depends on the group: for thresholds, the file has the other unit, and for
// reminders, whose version 1 ended with the limits, the values include the volume, and for the display, whose version 1
// ended with the rotation, the skin.
constexpr uint8_t STORED_VERSION = 1;
constexpr uint8_t STORED_VERSION_OTHER_UNIT = 2;
constexpr uint8_t STORED_VERSION_WITH_VOLUME = 2;
constexpr uint8_t STORED_VERSION_WITH_SKIN = 2;
constexpr uint8_t STORED_VERSION_WITHOUT_REGION = 2;
constexpr size_t STORED_HEADER_BYTES = 2;

// The record of added networks: version, count, then for each the name and the password, each after its length.
constexpr uint8_t NETWORKS_VERSION = 1;

constexpr size_t WIFI_PASSWORD_MIN = 8;

constexpr int MINUTES_PER_DAY = 24 * 60;

bool isBlank(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

std::string trim(const std::string &s) {
  size_t begin = 0;
  size_t end = s.size();
  while (begin < end && isBlank(s[begin])) {
    ++begin;
  }
  while (end > begin && isBlank(s[end - 1])) {
    --end;
  }
  return s.substr(begin, end - begin);
}

// Key names of Wi-Fi network `n`, counted from 1. Network 1 has no number suffix.
std::string wifiSsidKey(int n) {
  return n == 1 ? KEY_WIFI_SSID : std::string(KEY_WIFI_SSID) + "_" + std::to_string(n);
}
std::string wifiPasswordKey(int n) {
  return n == 1 ? KEY_WIFI_PASSWORD : std::string(KEY_WIFI_PASSWORD) + "_" + std::to_string(n);
}

bool startsWith(const std::string &s, const std::string &prefix) {
  return s.compare(0, prefix.size(), prefix) == 0;
}

int keyIndex(const std::string &key) {
  for (size_t i = 0; i < KEY_COUNT; ++i) {
    if (key == KNOWN_KEYS[i]) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool isDigit(char c) {
  return c >= '0' && c <= '9';
}

// Whole number of at most 3 digits, for example `70`.
bool parseMgdl(const std::string &s, int16_t &out) {
  if (s.empty() || s.size() > 3) {
    return false;
  }
  int value = 0;
  for (char c : s) {
    if (!isDigit(c)) {
      return false;
    }
    value = value * 10 + (c - '0');
  }
  if (value < MGDL_MIN || value > MGDL_MAX) {
    return false;
  }
  out = static_cast<int16_t>(value);
  return true;
}

// One or two digits, optionally followed by a comma or point and one digit, for example `3,9` or `10`.
bool parseMmolTenths(const std::string &s, int16_t &out) {
  size_t i = 0;
  int whole = 0;
  while (i < s.size() && isDigit(s[i]) && i < 2) {
    whole = whole * 10 + (s[i] - '0');
    ++i;
  }
  if (i == 0) {
    return false;
  }
  int tenths = 0;
  if (i < s.size()) {
    if ((s[i] != ',' && s[i] != '.') || i + 2 != s.size() || !isDigit(s[i + 1])) {
      return false;
    }
    tenths = s[i + 1] - '0';
  }
  const int value = whole * 10 + tenths;
  if (value < MMOL_TENTHS_MIN || value > MMOL_TENTHS_MAX) {
    return false;
  }
  out = static_cast<int16_t>(value);
  return true;
}

// `HH:MM` or `H:MM` in 24-hour format, from `00:00` to `23:59`, as minutes after midnight.
bool parseTimeOfDay(const std::string &s, uint16_t &out) {
  const size_t colon = s.find(':');
  if (colon != 1 && colon != 2) {
    return false;
  }
  if (s.size() != colon + 3) {
    return false;
  }
  int hours = 0;
  for (size_t i = 0; i < colon; ++i) {
    if (!isDigit(s[i])) {
      return false;
    }
    hours = hours * 10 + (s[i] - '0');
  }
  if (!isDigit(s[colon + 1]) || !isDigit(s[colon + 2])) {
    return false;
  }
  const int minutes = (s[colon + 1] - '0') * 10 + (s[colon + 2] - '0');
  if (hours > 23 || minutes > 59) {
    return false;
  }
  out = static_cast<uint16_t>(hours * 60 + minutes);
  return true;
}

// A whole number from 0 to `max`, without more digits than `max` has.
template <typename T>
bool parseCount(const std::string &s, int max, T &out) {
  if (s.empty() || s.size() > std::to_string(max).size()) {
    return false;
  }
  int value = 0;
  for (char c : s) {
    if (!isDigit(c)) {
      return false;
    }
    value = value * 10 + (c - '0');
  }
  if (value > max) {
    return false;
  }
  out = static_cast<T>(value);
  return true;
}

// The values of a group in the order they are stored. The numbers of the enums are part of the stored format.
std::vector<int16_t> groupValues(Settings::Group group, const Settings::Adjustable &a) {
  auto number = [](auto value) { return static_cast<int16_t>(value); };
  switch (group) {
    case Settings::Group::Thresholds:
      return {a.thresholds.urgentLow, a.thresholds.low, a.thresholds.high, a.thresholds.veryHigh};
    case Settings::Group::Reminders:
      return {number(a.remindersOn), number(a.highReminderMinutes), number(a.lowReminderMinutes),
              number(a.reminderVolume)};
    case Settings::Group::Display: return {number(a.brightness), number(a.rotation), number(a.skin)};
    case Settings::Group::NightIdle:
      return {number(a.nightStartMinute), number(a.nightEndMinute), number(a.idleOffHours)};
    case Settings::Group::Time: {
      std::vector<int16_t> values = {number(a.timeZoneText.size())};
      for (char c : a.timeZoneText) {
        values.push_back(static_cast<uint8_t>(c));
      }
      return values;
    }
  }
  return {};
}

// The reverse of groupValues(), from the start of `v`, which may go on after them. Thresholds are in the unit of `a`.
// False when they are not valid settings.
bool setGroupValues(Settings::Group group, const std::vector<int16_t> &v, Settings::Adjustable &a) {
  const size_t least = group == Settings::Group::Thresholds || group == Settings::Group::Reminders ? 4
                       : group == Settings::Group::NightIdle || group == Settings::Group::Display  ? 3
                                                                                                   : 1;
  if (v.size() < least) {
    return false;
  }
  auto within = [&v](size_t i, int max) { return v[i] >= 0 && v[i] <= max; };
  switch (group) {
    case Settings::Group::Thresholds:
      a.thresholds = {v[0], v[1], v[2], v[3]};
      return Settings::validThresholds(a.thresholds, a.unit);
    case Settings::Group::Reminders:
      if (!within(0, 1) || !within(1, Settings::REMINDER_MINUTES_MAX) || !within(2, Settings::REMINDER_MINUTES_MAX) ||
          !within(3, static_cast<int>(Settings::ReminderVolume::Quiet))) {
        return false;
      }
      a.remindersOn = v[0] == 1;
      a.highReminderMinutes = static_cast<uint16_t>(v[1]);
      a.lowReminderMinutes = static_cast<uint16_t>(v[2]);
      a.reminderVolume = static_cast<Settings::ReminderVolume>(v[3]);
      return true;
    case Settings::Group::Display:
      if (!within(0, static_cast<int>(Settings::Brightness::Low)) ||
          !within(1, static_cast<int>(Settings::Rotation::UpsideDown)) ||
          !within(2, static_cast<int>(Settings::Skin::Christmas))) {
        return false;
      }
      a.brightness = static_cast<Settings::Brightness>(v[0]);
      a.rotation = static_cast<Settings::Rotation>(v[1]);
      a.skin = static_cast<Settings::Skin>(v[2]);
      return true;
    case Settings::Group::NightIdle:
      if (!within(0, MINUTES_PER_DAY - 1) || !within(1, MINUTES_PER_DAY - 1) || v[0] == v[1] ||
          !within(2, Settings::IDLE_OFF_HOURS_MAX)) {
        return false;
      }
      a.nightStartMinute = static_cast<uint16_t>(v[0]);
      a.nightEndMinute = static_cast<uint16_t>(v[1]);
      a.idleOffHours = static_cast<uint8_t>(v[2]);
      return true;
    case Settings::Group::Time:
      if (!within(0, Settings::TIME_ZONE_MAX) || v.size() - 1 < static_cast<size_t>(v[0])) {
        return false;
      }
      a.timeZoneText.clear();
      for (int i = 0; i < v[0]; ++i) {
        a.timeZoneText += static_cast<char>(v[1 + i]);
      }
      return a.timeZoneText.empty() || Settings::timeZoneProblem(a.timeZoneText) == nullptr;
  }
  return false;
}

// The text of an enum setting, in the order of the enum's numbers.
constexpr const char *BRIGHTNESS_TEXT[] = {"high", "medium", "low"};
constexpr const char *ROTATION_TEXT[] = {"auto", "0", "180"};
constexpr const char *SKIN_TEXT[] = {"none", "christmas"};
constexpr const char *VOLUME_TEXT[] = {"loud", "normal", "quiet"};
constexpr const char *REGION_TEXT[] = {"us", "ous", "jp"};
constexpr const char *TIME_ZONE_AUTO = "auto";

bool parseUnit(const std::string &s, GlucoseUnit &unit) {
  if (s != "mgdl" && s != "mmol") {
    return false;
  }
  unit = s == "mmol" ? GlucoseUnit::MmolL : GlucoseUnit::MgDl;
  return true;
}
constexpr const char *UNIT_PROBLEM = "must be mgdl or mmol";

template <typename T, size_t N>
bool parseChoice(const std::string &s, const char *const (&texts)[N], T &out) {
  for (size_t i = 0; i < N; ++i) {
    if (s == texts[i]) {
      out = static_cast<T>(i);
      return true;
    }
  }
  return false;
}

// Reads the given settings of a group into `a` and reports what is wrong with them. `value` gives the text for a key, or
// null when it is not given; that setting then stays as it is. The unit is not read here, but by the callers.
void readGroup(Settings::Group group,
               const std::function<const std::string *(const char *key)> &value, Settings::Adjustable &a,
               std::vector<SettingsProblem> &problems) {
  auto problem = [&problems](const char *key, const std::string &reason) { problems.push_back({key, reason}); };
  switch (group) {
    case Settings::Group::Thresholds: {
      const char *keys[] = {KEY_URGENT_LOW, KEY_LOW, KEY_HIGH, KEY_VERY_HIGH};
      int16_t *targets[] = {&a.thresholds.urgentLow, &a.thresholds.low, &a.thresholds.high, &a.thresholds.veryHigh};
      const bool mmol = a.unit == GlucoseUnit::MmolL;
      bool allValid = true;
      for (size_t i = 0; i < 4; ++i) {
        const std::string *v = value(keys[i]);
        if (v != nullptr && !(mmol ? parseMmolTenths(*v, *targets[i]) : parseMgdl(*v, *targets[i]))) {
          allValid = false;
          problem(keys[i], mmol ? "must be 2,2 to 22,2 with at most one decimal"
                                : "must be a whole number from 40 to 400");
        }
      }
      for (size_t i = 1; allValid && i < 4; ++i) {
        if (*targets[i] <= *targets[i - 1]) {
          problem(keys[i], std::string("must be above ") + keys[i - 1]);
        }
      }
      break;
    }
    case Settings::Group::Reminders: {
      if (const std::string *v = value(KEY_REMINDERS)) {
        if (*v == "on" || *v == "off") {
          a.remindersOn = *v == "on";
        } else {
          problem(KEY_REMINDERS, "must be on or off");
        }
      }
      auto limit = [&](const char *key, uint16_t &target) {
        const std::string *v = value(key);
        if (v != nullptr && !parseCount(*v, Settings::REMINDER_MINUTES_MAX, target)) {
          problem(key, "must be a whole number of minutes from 0 to 300");
        }
      };
      limit(KEY_HIGH_REMINDER_MINUTES, a.highReminderMinutes);
      limit(KEY_LOW_REMINDER_MINUTES, a.lowReminderMinutes);
      const std::string *volume = value(KEY_REMINDER_VOLUME);
      if (volume != nullptr && !parseChoice(*volume, VOLUME_TEXT, a.reminderVolume)) {
        problem(KEY_REMINDER_VOLUME, "must be loud, normal or quiet");
      }
      break;
    }
    case Settings::Group::Display: {
      const std::string *v = value(KEY_BRIGHTNESS);
      if (v != nullptr && !parseChoice(*v, BRIGHTNESS_TEXT, a.brightness)) {
        problem(KEY_BRIGHTNESS, "must be high, medium or low");
      }
      v = value(KEY_ROTATION);
      if (v != nullptr && !parseChoice(*v, ROTATION_TEXT, a.rotation)) {
        problem(KEY_ROTATION, "must be auto, 0 or 180");
      }
      v = value(KEY_SKIN);
      if (v != nullptr && !parseChoice(*v, SKIN_TEXT, a.skin)) {
        problem(KEY_SKIN, "must be none or christmas");
      }
      break;
    }
    case Settings::Group::NightIdle: {
      bool nightValid = true;
      auto nightTime = [&](const char *key, uint16_t &target) {
        const std::string *v = value(key);
        if (v != nullptr && !parseTimeOfDay(*v, target)) {
          nightValid = false;
          problem(key, "must be a time from 00:00 to 23:59, such as 22:00");
        }
      };
      nightTime(KEY_NIGHT_START, a.nightStartMinute);
      nightTime(KEY_NIGHT_END, a.nightEndMinute);
      if (nightValid && a.nightStartMinute == a.nightEndMinute) {
        problem(value(KEY_NIGHT_END) != nullptr ? KEY_NIGHT_END : KEY_NIGHT_START,
                "must differ from the other night time");
      }
      const std::string *v = value(KEY_IDLE_OFF_HOURS);
      if (v != nullptr && !parseCount(*v, Settings::IDLE_OFF_HOURS_MAX, a.idleOffHours)) {
        problem(KEY_IDLE_OFF_HOURS, "must be a whole number of hours from 0 to 99");
      }
      break;
    }
    case Settings::Group::Time: {
      const std::string *v = value(KEY_TIMEZONE);
      if (v != nullptr) {
        const char *wrong = *v == TIME_ZONE_AUTO ? nullptr : Settings::timeZoneProblem(*v);
        if (wrong != nullptr) {
          problem(KEY_TIMEZONE, wrong);
        } else {
          a.timeZoneText = *v == TIME_ZONE_AUTO ? "" : *v;
        }
      }
      break;
    }
  }
}

std::string thresholdText(int16_t value, GlucoseUnit unit) {
  return unit == GlucoseUnit::MmolL ? std::to_string(value / 10) + "," + std::to_string(value % 10)
                                    : std::to_string(value);
}

std::string timeText(uint16_t minute) {
  auto twoDigits = [](int n) { return (n < 10 ? "0" : "") + std::to_string(n); };
  return twoDigits(minute / 60) + ":" + twoDigits(minute % 60);
}

}  // namespace

constexpr Settings::Group Settings::GROUPS[];

Settings::Thresholds Settings::defaultThresholds(GlucoseUnit unit) {
  if (unit == GlucoseUnit::MmolL) {
    return {30, 39, 100, 139};
  }
  return {54, 70, 180, 250};
}

bool Settings::validThresholds(const Thresholds &t, GlucoseUnit unit) {
  const bool mmol = unit == GlucoseUnit::MmolL;
  return t.urgentLow >= (mmol ? MMOL_TENTHS_MIN : MGDL_MIN) && t.urgentLow < t.low && t.low < t.high &&
         t.high < t.veryHigh && t.veryHigh <= (mmol ? MMOL_TENTHS_MAX : MGDL_MAX);
}

Settings::Adjustable Settings::withUnit(Adjustable values, GlucoseUnit unit) {
  if (values.unit == unit) {
    return values;
  }
  values.unit = unit;
  const bool mmol = unit == GlucoseUnit::MmolL;
  Thresholds &t = values.thresholds;
  int16_t *const all[] = {&t.urgentLow, &t.low, &t.high, &t.veryHigh};
  int least = mmol ? MMOL_TENTHS_MIN : MGDL_MIN;
  for (int16_t *value : all) {
    const long converted = std::lround(mmol ? *value / 1.8 : *value * 1.8);
    *value = static_cast<int16_t>(std::max<long>(converted, least));
    least = *value + 1;
  }
  int most = mmol ? MMOL_TENTHS_MAX : MGDL_MAX;
  for (int i = 3; i >= 0; --i) {
    *all[i] = static_cast<int16_t>(std::min<int>(*all[i], most));
    most = *all[i] - 1;
  }
  return values;
}

const char *Settings::timeZoneProblem(const std::string &text) {
  TimeZone zone;
  return text.size() <= TIME_ZONE_MAX && TimeZone::parse(text, zone)
             ? nullptr
             : "must be a POSIX TZ string such as CET-1CEST,M3.5.0,M10.5.0/3";
}

Settings::Adjustable Settings::adjustable() const {
  return {thresholds, remindersOn, highReminderMinutes, lowReminderMinutes, reminderVolume, brightness,  rotation,
          skin,       nightStartMinute, nightEndMinute, idleOffHours,       unit,           timeZoneText};
}

void Settings::adjust(const Adjustable &values) {
  thresholds = values.thresholds;
  remindersOn = values.remindersOn;
  highReminderMinutes = values.highReminderMinutes;
  lowReminderMinutes = values.lowReminderMinutes;
  reminderVolume = values.reminderVolume;
  brightness = values.brightness;
  rotation = values.rotation;
  skin = values.skin;
  nightStartMinute = values.nightStartMinute;
  nightEndMinute = values.nightEndMinute;
  idleOffHours = values.idleOffHours;
  unit = values.unit;
  timeZoneText = values.timeZoneText;
}

bool Settings::sameGroup(Group group, const Adjustable &a, const Adjustable &b) {
  return groupValues(group, a) == groupValues(group, b) && (group != Group::Thresholds || a.unit == b.unit);
}

std::vector<Settings::Group> Settings::changedGroups(const Adjustable &a, const Adjustable &b) {
  std::vector<Group> changed;
  for (Group group : GROUPS) {
    if (!sameGroup(group, a, b)) {
      changed.push_back(group);
    }
  }
  return changed;
}

std::vector<Settings::Field> Settings::fields(Group group, const Adjustable &a) {
  switch (group) {
    case Group::Thresholds:
      return {{KEY_VERY_HIGH, thresholdText(a.thresholds.veryHigh, a.unit)},
              {KEY_HIGH, thresholdText(a.thresholds.high, a.unit)},
              {KEY_LOW, thresholdText(a.thresholds.low, a.unit)},
              {KEY_URGENT_LOW, thresholdText(a.thresholds.urgentLow, a.unit)},
              {KEY_UNIT, a.unit == GlucoseUnit::MmolL ? "mmol" : "mgdl"}};
    case Group::Reminders:
      return {{KEY_REMINDERS, a.remindersOn ? "on" : "off"},
              {KEY_HIGH_REMINDER_MINUTES, std::to_string(a.highReminderMinutes)},
              {KEY_LOW_REMINDER_MINUTES, std::to_string(a.lowReminderMinutes)},
              {KEY_REMINDER_VOLUME, VOLUME_TEXT[static_cast<int>(a.reminderVolume)]}};
    case Group::Display:
      return {{KEY_BRIGHTNESS, BRIGHTNESS_TEXT[static_cast<int>(a.brightness)]},
              {KEY_ROTATION, ROTATION_TEXT[static_cast<int>(a.rotation)]},
              {KEY_SKIN, SKIN_TEXT[static_cast<int>(a.skin)]}};
    case Group::Time:
      return {{KEY_TIMEZONE, a.timeZoneText.empty() ? TIME_ZONE_AUTO : a.timeZoneText}};
    case Group::NightIdle: break;
  }
  return {{KEY_NIGHT_START, timeText(a.nightStartMinute)},
          {KEY_NIGHT_END, timeText(a.nightEndMinute)},
          {KEY_IDLE_OFF_HOURS, std::to_string(a.idleOffHours)}};
}

std::vector<SettingsProblem> Settings::readFields(Group group, const std::vector<Field> &given, Adjustable &values) {
  std::vector<Field> trimmed = given;
  for (Field &field : trimmed) {
    field.value = trim(field.value);
  }
  auto value = [&trimmed](const std::string &key) -> const std::string * {
    for (const Field &field : trimmed) {
      if (field.key == key) {
        return &field.value;
      }
    }
    return nullptr;
  };
  std::vector<SettingsProblem> problems;
  for (const Field &field : fields(group, values)) {
    if (value(field.key) == nullptr) {
      problems.push_back({field.key, "is missing"});
    }
  }
  Adjustable read = values;
  if (problems.empty()) {
    readGroup(group, value, read, problems);
    if (group == Group::Thresholds) {
      GlucoseUnit unit = read.unit;
      if (!parseUnit(*value(KEY_UNIT), unit)) {
        problems.push_back({KEY_UNIT, UNIT_PROBLEM});
      } else if (problems.empty()) {
        read = withUnit(read, unit);
      }
    }
  }
  if (problems.empty()) {
    values = read;
  }
  return problems;
}

std::vector<uint8_t> Settings::encodeStored(Group group, const Adjustable &values, const Adjustable &file) {
  // Only thresholds depend on the unit; the other groups must survive a change of it.
  const bool thresholds = group == Group::Thresholds;
  std::vector<uint8_t> record = {
      thresholds && values.unit != file.unit ? STORED_VERSION_OTHER_UNIT
      : group == Group::Reminders            ? STORED_VERSION_WITH_VOLUME
      : group == Group::Display              ? STORED_VERSION_WITH_SKIN
      : group == Group::Time                 ? STORED_VERSION_WITHOUT_REGION
                                             : STORED_VERSION,
      static_cast<uint8_t>(thresholds && values.unit == GlucoseUnit::MmolL ? 1 : 0)};
  for (const Adjustable *a : {&values, &file}) {
    for (int16_t value : groupValues(group, *a)) {
      record.push_back(static_cast<uint8_t>(value & 0xFF));
      record.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    }
  }
  return record;
}

bool Settings::decodeStored(Group group, const std::vector<uint8_t> &given, const Adjustable &file,
                            Adjustable &values) {
  std::vector<uint8_t> record = given;
  // Adds the last value of a group to a record of version 1, which did not have it yet: the one of the file, as if it had
  // been stored with the others. `oldBytes` is the size of the values without it.
  auto addLastValue = [&record](size_t oldBytes, uint8_t version, uint8_t fileValue) {
    if (record.size() != STORED_HEADER_BYTES + 2 * oldBytes || record[0] != STORED_VERSION) {
      return;
    }
    const uint8_t added[] = {fileValue, 0};
    record[0] = version;
    record.insert(record.end(), std::begin(added), std::end(added));
    record.insert(record.begin() + STORED_HEADER_BYTES + oldBytes, std::begin(added), std::end(added));
  };
  if (group == Group::Reminders) {
    addLastValue(3 * 2, STORED_VERSION_WITH_VOLUME, static_cast<uint8_t>(file.reminderVolume));
  } else if (group == Group::Display) {
    addLastValue(2 * 2, STORED_VERSION_WITH_SKIN, static_cast<uint8_t>(file.skin));
  }
  // Time zones were once stored with the Dexcom region before the length of each text. The region is dropped.
  if (group == Group::Time && record.size() >= STORED_HEADER_BYTES + 4 && record[0] == STORED_VERSION) {
    const auto first = record.begin() + STORED_HEADER_BYTES;
    record.erase(first, first + 2);
    const size_t length = record[STORED_HEADER_BYTES] | record[STORED_HEADER_BYTES + 1] << 8;
    const size_t second = STORED_HEADER_BYTES + 2 + 2 * length;
    if (record.size() < second + 2) {
      return false;
    }
    record.erase(record.begin() + second, record.begin() + second + 2);
    record[0] = STORED_VERSION_WITHOUT_REGION;
  }
  if (record.size() < STORED_HEADER_BYTES || record.size() % 2 != 0) {
    return false;
  }
  std::vector<int16_t> numbers;
  for (size_t i = STORED_HEADER_BYTES; i < record.size(); i += 2) {
    numbers.push_back(static_cast<int16_t>(record[i] | record[i + 1] << 8));
  }
  Adjustable stored = values;
  if (group == Group::Thresholds) {
    stored.unit = record[1] == 1 ? GlucoseUnit::MmolL : GlucoseUnit::MgDl;
  }
  // The version, unit, file values and length must be the ones a record written now would have.
  if (!setGroupValues(group, numbers, stored) || record != encodeStored(group, stored, file)) {
    return false;
  }
  values = stored;
  return true;
}

const char *Settings::ssidProblem(const std::string &ssid) {
  return ssid.empty() || ssid.size() > SSID_MAX ? "must be 1 to 32 characters" : nullptr;
}

const char *Settings::wifiPasswordProblem(const std::string &password) {
  const bool valid = password.empty() || (password.size() >= WIFI_PASSWORD_MIN && password.size() <= WIFI_PASSWORD_MAX);
  return valid ? nullptr : "must be empty or 8 to 64 characters";
}

std::vector<Settings::WifiNetwork> Settings::withNetwork(std::vector<WifiNetwork> added, const WifiNetwork &network) {
  for (WifiNetwork &n : added) {
    if (n.ssid == network.ssid) {
      n.password = network.password;
      return added;
    }
  }
  added.push_back(network);
  return added;
}

std::vector<Settings::WifiNetwork> Settings::withoutNetwork(std::vector<WifiNetwork> added, const std::string &ssid) {
  std::vector<WifiNetwork> left;
  for (const WifiNetwork &n : added) {
    if (n.ssid != ssid) {
      left.push_back(n);
    }
  }
  return left;
}

std::vector<Settings::WifiNetwork> Settings::joinedNetworks(std::vector<WifiNetwork> file,
                                                            const std::vector<WifiNetwork> &added) {
  for (const WifiNetwork &n : added) {
    file = withNetwork(file, n);
  }
  return file;
}

std::vector<Settings::KnownNetwork> Settings::knownNetworks(const std::vector<WifiNetwork> &file,
                                                            const std::vector<WifiNetwork> &added) {
  std::vector<KnownNetwork> known;
  for (const WifiNetwork &n : joinedNetworks(file, added)) {
    known.push_back({n.ssid, withoutNetwork(added, n.ssid).size() == added.size()});
  }
  return known;
}

std::vector<uint8_t> Settings::encodeNetworks(const std::vector<WifiNetwork> &added) {
  std::vector<uint8_t> record = {NETWORKS_VERSION, static_cast<uint8_t>(added.size())};
  for (const WifiNetwork &n : added) {
    for (const std::string *text : {&n.ssid, &n.password}) {
      record.push_back(static_cast<uint8_t>(text->size()));
      record.insert(record.end(), text->begin(), text->end());
    }
  }
  return record;
}

bool Settings::decodeNetworks(const std::vector<uint8_t> &record, std::vector<WifiNetwork> &added) {
  added.clear();
  if (record.size() < 2 || record[0] != NETWORKS_VERSION || record[1] > MAX_ADDED_NETWORKS) {
    return false;
  }
  size_t pos = 2;
  auto read = [&](std::string &text) {
    if (pos >= record.size() || record[pos] > record.size() - pos - 1) {
      return false;
    }
    const size_t length = record[pos];
    text.assign(record.begin() + pos + 1, record.begin() + pos + 1 + length);
    pos += 1 + length;
    return true;
  };
  std::vector<WifiNetwork> networks;
  for (int i = 0; i < record[1]; ++i) {
    WifiNetwork n;
    if (!read(n.ssid) || !read(n.password) || ssidProblem(n.ssid) != nullptr ||
        wifiPasswordProblem(n.password) != nullptr) {
      return false;
    }
    networks.push_back(n);
  }
  if (pos != record.size()) {
    return false;
  }
  added = networks;
  return true;
}

SettingsResult Settings::parse(const std::string &text) {
  SettingsResult result;
  auto problem = [&result](const std::string &where, const char *reason) {
    result.problems.push_back({where, reason});
  };

  // Raw values by key index. Values are kept only here and in the settings, never in problems.
  std::string values[KEY_COUNT];
  bool present[KEY_COUNT] = {};

  size_t pos = 0;
  // A UTF-8 byte order mark, as some Windows editors write it.
  if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) {
    pos = 3;
  }
  int lineNumber = 0;
  while (pos <= text.size()) {
    size_t end = text.find('\n', pos);
    if (end == std::string::npos) {
      end = text.size();
    }
    const std::string line = trim(text.substr(pos, end - pos));
    pos = end + 1;
    ++lineNumber;

    if (line.empty() || line[0] == '#') {
      continue;
    }
    const std::string lineName = "line " + std::to_string(lineNumber);
    const size_t eq = line.find('=');
    if (eq == std::string::npos) {
      problem(lineName, "no '=', expected key=value");
      continue;
    }
    const std::string key = trim(line.substr(0, eq));
    if (key.empty()) {
      problem(lineName, "no key before '='");
      continue;
    }
    const int index = keyIndex(key);
    if (index < 0) {
      const bool numberedWifi = startsWith(key, std::string(KEY_WIFI_SSID) + "_") ||
                                startsWith(key, std::string(KEY_WIFI_PASSWORD) + "_");
      problem(key, numberedWifi ? "unknown key, Wi-Fi networks are numbered 2 to 5" : "unknown key");
      continue;
    }
    if (present[index]) {
      problem(key, "set more than once");
      continue;
    }
    present[index] = true;
    values[index] = trim(line.substr(eq + 1));
  }

  Settings &s = result.settings;
  auto has = [&](const std::string &key) { return present[keyIndex(key)]; };
  auto value = [&](const std::string &key) -> const std::string & { return values[keyIndex(key)]; };

  for (const char *key : {KEY_DEXCOM_USERNAME, KEY_DEXCOM_PASSWORD}) {
    if (!has(key)) {
      problem(key, "missing");
    }
  }

  for (int n = 1; n <= MAX_WIFI_NETWORKS; ++n) {
    const std::string ssidKey = wifiSsidKey(n);
    const std::string passwordKey = wifiPasswordKey(n);
    const bool hasSsid = has(ssidKey);
    const bool hasPassword = has(passwordKey);
    if (!hasSsid && !hasPassword) {
      continue;
    }
    if (hasSsid != hasPassword) {
      problem(hasSsid ? passwordKey : ssidKey, "missing");
    }
    bool valid = hasSsid && hasPassword;
    if (const char *wrong = hasSsid ? ssidProblem(value(ssidKey)) : nullptr) {
      valid = false;
      problem(ssidKey, wrong);
    }
    if (const char *wrong = hasPassword ? wifiPasswordProblem(value(passwordKey)) : nullptr) {
      valid = false;
      problem(passwordKey, wrong);
    }
    if (valid) {
      s.wifiNetworks.push_back({value(ssidKey), value(passwordKey)});
    }
  }

  if (has(KEY_DEXCOM_USERNAME)) {
    s.dexcomUsername = value(KEY_DEXCOM_USERNAME);
    if (s.dexcomUsername.empty()) {
      problem(KEY_DEXCOM_USERNAME, "must not be empty");
    }
  }
  if (has(KEY_DEXCOM_PASSWORD)) {
    s.dexcomPassword = value(KEY_DEXCOM_PASSWORD);
    if (s.dexcomPassword.empty()) {
      problem(KEY_DEXCOM_PASSWORD, "must not be empty");
    }
  }

  if (has(KEY_DEXCOM_REGION) && !parseChoice(value(KEY_DEXCOM_REGION), REGION_TEXT, s.dexcomRegion)) {
    problem(KEY_DEXCOM_REGION, "must be us, ous or jp");
  }

  const bool unitKnown = !has(KEY_UNIT) || parseUnit(value(KEY_UNIT), s.unit);
  if (!unitKnown) {
    problem(KEY_UNIT, UNIT_PROBLEM);
  }

  s.thresholds = defaultThresholds(s.unit);
  Adjustable adjustable = s.adjustable();
  auto given = [&](const std::string &key) -> const std::string * {
    const int index = keyIndex(key);
    return index >= 0 && present[index] ? &values[index] : nullptr;
  };
  for (Group group : GROUPS) {
    // Thresholds can only be judged once the unit is known.
    if (group != Group::Thresholds || unitKnown) {
      readGroup(group, given, adjustable, result.problems);
    }
  }
  s.adjust(adjustable);

  result.status = result.problems.empty() ? SettingsStatus::Ok : SettingsStatus::Invalid;
  return result;
}

#ifdef ARDUINO

namespace {

constexpr int PIN_SD_CLK = 2;
constexpr int PIN_SD_CMD = 1;
constexpr int PIN_SD_D0 = 3;
constexpr char SETTINGS_PATH[] = "/cgm-friend.cfg";
// A real settings file is a few hundred bytes. A larger file is not read into memory.
constexpr size_t SETTINGS_MAX_BYTES = 8 * 1024;

// Holds only the stored groups, so clearing them clears it.
// It has the project's former name, so that settings stored by earlier firmware stay in effect.
constexpr char NVS_NAMESPACE[] = "dexcom-friend";
// The added networks are not a group of the menu and have their own.
constexpr char NVS_WIFI_NAMESPACE[] = "dexcom-wifi";
constexpr char NVS_WIFI_KEY[] = "networks";

// The NVS key of a group's record.
const char *storedKey(Settings::Group group) {
  switch (group) {
    case Settings::Group::Thresholds: return "thresholds";
    case Settings::Group::Reminders: return "reminders";
    case Settings::Group::Display: return "display";
    case Settings::Group::Time: return "region_time";  // its name when it had the Dexcom region
    case Settings::Group::NightIdle: break;
  }
  return "night_idle";
}

SettingsResult withStatus(SettingsStatus status) {
  SettingsResult result;
  result.status = status;
  return result;
}

}  // namespace

SettingsResult Settings::load() {
  if (!SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0) || !SD_MMC.begin("/sdcard", true)) {
    return withStatus(SettingsStatus::NoCard);
  }

  SettingsResult result;
  File file = SD_MMC.open(SETTINGS_PATH, FILE_READ);
  if (!file || file.isDirectory()) {
    result = withStatus(SettingsStatus::NoFile);
  } else if (file.size() > SETTINGS_MAX_BYTES) {
    result = withStatus(SettingsStatus::Invalid);
    result.problems.push_back({"settings file", "larger than 8 KB"});
  } else {
    std::string text(file.size(), '\0');
    const size_t read = file.read(reinterpret_cast<uint8_t *>(&text[0]), text.size());
    result = read == text.size() ? parse(text) : withStatus(SettingsStatus::ReadError);
  }
  if (file) {
    file.close();
  }
  SD_MMC.end();
  return result;
}

Settings::Stored Settings::applyStored(Group group) {
  Preferences nvs;
  const char *key = storedKey(group);
  // Opened for writing, because a namespace that was never written cannot be opened read-only.
  if (!nvs.begin(NVS_NAMESPACE, false) || !nvs.isKey(key)) {
    return Stored::None;
  }
  std::vector<uint8_t> record(nvs.getBytesLength(key));
  if (!record.empty()) {
    record.resize(nvs.getBytes(key, record.data(), record.size()));
  }
  Adjustable values = adjustable();
  if (decodeStored(group, record, values, values)) {
    adjust(values);
    return Stored::Applied;
  }
  nvs.remove(key);
  return Stored::Cleared;
}

bool Settings::store(Group group, const Adjustable &values, const Adjustable &file) {
  Preferences nvs;
  const std::vector<uint8_t> record = encodeStored(group, values, file);
  return nvs.begin(NVS_NAMESPACE, false) &&
         nvs.putBytes(storedKey(group), record.data(), record.size()) == record.size();
}

bool Settings::clearStored() {
  bool ok = true;
  for (const char *name : {NVS_NAMESPACE, NVS_WIFI_NAMESPACE}) {
    Preferences nvs;
    ok = nvs.begin(name, false) && nvs.clear() && ok;
  }
  return ok;
}

std::vector<Settings::WifiNetwork> Settings::loadAddedNetworks() {
  std::vector<WifiNetwork> added;
  Preferences nvs;
  if (!nvs.begin(NVS_WIFI_NAMESPACE, false) || !nvs.isKey(NVS_WIFI_KEY)) {
    return added;
  }
  std::vector<uint8_t> record(nvs.getBytesLength(NVS_WIFI_KEY));
  if (!record.empty()) {
    record.resize(nvs.getBytes(NVS_WIFI_KEY, record.data(), record.size()));
  }
  if (!decodeNetworks(record, added)) {
    Serial.println("Settings: the stored Wi-Fi networks are damaged and not used");
  }
  return added;
}

bool Settings::storeAddedNetworks(const std::vector<WifiNetwork> &added) {
  Preferences nvs;
  const std::vector<uint8_t> record = encodeNetworks(added);
  return nvs.begin(NVS_WIFI_NAMESPACE, false) &&
         nvs.putBytes(NVS_WIFI_KEY, record.data(), record.size()) == record.size();
}

#endif
