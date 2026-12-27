#include "settings.h"

#include <cstddef>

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
constexpr const char *KEY_HIGH_REMINDER_MINUTES = "high_reminder_minutes";
constexpr const char *KEY_LOW_REMINDER_MINUTES = "low_reminder_minutes";

constexpr const char *KNOWN_KEYS[] = {
    KEY_WIFI_SSID, KEY_WIFI_PASSWORD,
    "wifi_ssid_2", "wifi_password_2", "wifi_ssid_3", "wifi_password_3",
    "wifi_ssid_4", "wifi_password_4", "wifi_ssid_5", "wifi_password_5",
    KEY_DEXCOM_USERNAME, KEY_DEXCOM_PASSWORD,
    KEY_DEXCOM_REGION, KEY_UNIT, KEY_URGENT_LOW, KEY_LOW, KEY_HIGH, KEY_VERY_HIGH,
    KEY_BRIGHTNESS, KEY_TIMEZONE, KEY_NIGHT_START, KEY_NIGHT_END, KEY_IDLE_OFF_HOURS,
    KEY_ROTATION, KEY_HIGH_REMINDER_MINUTES, KEY_LOW_REMINDER_MINUTES,
};
constexpr size_t KEY_COUNT = sizeof(KNOWN_KEYS) / sizeof(KNOWN_KEYS[0]);

// Dexcom's reporting range, in whole mg/dL and in tenths of mmol/L.
constexpr int MGDL_MIN = 40;
constexpr int MGDL_MAX = 400;
constexpr int MMOL_TENTHS_MIN = 22;
constexpr int MMOL_TENTHS_MAX = 222;

// A record of a stored group: version, unit, then the stored and the file's values as little-endian 16-bit numbers.
constexpr uint8_t STORED_VERSION = 1;
constexpr size_t STORED_HEADER_BYTES = 2;

// The record of added networks: version, count, then for each the name and the password, each after its length.
constexpr uint8_t NETWORKS_VERSION = 1;

constexpr size_t SSID_MAX = 32;
constexpr size_t WIFI_PASSWORD_MIN = 8;
constexpr size_t WIFI_PASSWORD_MAX = 64;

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
      return {number(a.remindersOn), number(a.highReminderMinutes), number(a.lowReminderMinutes)};
    case Settings::Group::Display: return {number(a.brightness), number(a.rotation)};
    case Settings::Group::NightIdle:
      return {number(a.nightStartMinute), number(a.nightEndMinute), number(a.idleOffHours)};
  }
  return {};
}

// The reverse of groupValues(), for as many values as it gives. False when they are not valid settings.
bool setGroupValues(Settings::Group group, const std::vector<int16_t> &v, GlucoseUnit unit, Settings::Adjustable &a) {
  auto within = [&v](size_t i, int max) { return v[i] >= 0 && v[i] <= max; };
  switch (group) {
    case Settings::Group::Thresholds:
      a.thresholds = {v[0], v[1], v[2], v[3]};
      return Settings::validThresholds(a.thresholds, unit);
    case Settings::Group::Reminders:
      if (!within(0, 1) || !within(1, Settings::REMINDER_MINUTES_MAX) || !within(2, Settings::REMINDER_MINUTES_MAX)) {
        return false;
      }
      a.remindersOn = v[0] == 1;
      a.highReminderMinutes = static_cast<uint16_t>(v[1]);
      a.lowReminderMinutes = static_cast<uint16_t>(v[2]);
      return true;
    case Settings::Group::Display:
      if (!within(0, static_cast<int>(Settings::Brightness::Low)) ||
          !within(1, static_cast<int>(Settings::Rotation::UpsideDown))) {
        return false;
      }
      a.brightness = static_cast<Settings::Brightness>(v[0]);
      a.rotation = static_cast<Settings::Rotation>(v[1]);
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
  }
  return false;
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

Settings::Adjustable Settings::adjustable() const {
  return {thresholds, remindersOn,      highReminderMinutes, lowReminderMinutes, brightness,
          rotation,   nightStartMinute, nightEndMinute,      idleOffHours};
}

void Settings::adjust(const Adjustable &values) {
  thresholds = values.thresholds;
  remindersOn = values.remindersOn;
  highReminderMinutes = values.highReminderMinutes;
  lowReminderMinutes = values.lowReminderMinutes;
  brightness = values.brightness;
  rotation = values.rotation;
  nightStartMinute = values.nightStartMinute;
  nightEndMinute = values.nightEndMinute;
  idleOffHours = values.idleOffHours;
}

bool Settings::sameGroup(Group group, const Adjustable &a, const Adjustable &b) {
  return groupValues(group, a) == groupValues(group, b);
}

std::vector<uint8_t> Settings::encodeStored(Group group, GlucoseUnit unit, const Adjustable &values,
                                            const Adjustable &file) {
  // Only thresholds depend on the unit; the other groups must survive a change of it.
  const bool mmolThresholds = group == Group::Thresholds && unit == GlucoseUnit::MmolL;
  std::vector<uint8_t> record = {STORED_VERSION, static_cast<uint8_t>(mmolThresholds ? 1 : 0)};
  for (const Adjustable *a : {&values, &file}) {
    for (int16_t value : groupValues(group, *a)) {
      record.push_back(static_cast<uint8_t>(value & 0xFF));
      record.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    }
  }
  return record;
}

bool Settings::decodeStored(Group group, const std::vector<uint8_t> &record, GlucoseUnit unit, const Adjustable &file,
                            Adjustable &values) {
  const size_t count = groupValues(group, file).size();
  if (record.size() != STORED_HEADER_BYTES + 2 * count * 2) {
    return false;
  }
  std::vector<int16_t> numbers;
  for (size_t i = STORED_HEADER_BYTES; i < STORED_HEADER_BYTES + 2 * count; i += 2) {
    numbers.push_back(static_cast<int16_t>(record[i] | record[i + 1] << 8));
  }
  Adjustable stored = values;
  // The version, unit and file values must be the ones a record written now would have.
  if (!setGroupValues(group, numbers, unit, stored) || record != encodeStored(group, unit, stored, file)) {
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

  if (has(KEY_DEXCOM_REGION)) {
    const std::string &v = value(KEY_DEXCOM_REGION);
    if (v == "us") {
      s.dexcomRegion = Region::US;
    } else if (v == "ous") {
      s.dexcomRegion = Region::OUS;
    } else if (v == "jp") {
      s.dexcomRegion = Region::JP;
    } else {
      problem(KEY_DEXCOM_REGION, "must be us, ous or jp");
    }
  }

  if (has(KEY_BRIGHTNESS)) {
    const std::string &v = value(KEY_BRIGHTNESS);
    if (v == "high") {
      s.brightness = Brightness::High;
    } else if (v == "medium") {
      s.brightness = Brightness::Medium;
    } else if (v == "low") {
      s.brightness = Brightness::Low;
    } else {
      problem(KEY_BRIGHTNESS, "must be high, medium or low");
    }
  }

  if (has(KEY_TIMEZONE)) {
    if (TimeZone::parse(value(KEY_TIMEZONE), s.timeZone)) {
      s.hasTimeZone = true;
    } else {
      problem(KEY_TIMEZONE, "must be a POSIX TZ string such as CET-1CEST,M3.5.0,M10.5.0/3");
    }
  }

  bool nightValid = true;
  auto nightTime = [&](const char *key, uint16_t &target) {
    if (has(key) && !parseTimeOfDay(value(key), target)) {
      nightValid = false;
      problem(key, "must be a time from 00:00 to 23:59, such as 22:00");
    }
  };
  nightTime(KEY_NIGHT_START, s.nightStartMinute);
  nightTime(KEY_NIGHT_END, s.nightEndMinute);
  if (nightValid && s.nightStartMinute == s.nightEndMinute) {
    problem(has(KEY_NIGHT_END) ? KEY_NIGHT_END : KEY_NIGHT_START, "must differ from the other night time");
  }

  if (has(KEY_IDLE_OFF_HOURS) && !parseCount(value(KEY_IDLE_OFF_HOURS), IDLE_OFF_HOURS_MAX, s.idleOffHours)) {
    problem(KEY_IDLE_OFF_HOURS, "must be a whole number of hours from 0 to 99");
  }

  if (has(KEY_ROTATION)) {
    const std::string &v = value(KEY_ROTATION);
    if (v == "auto") {
      s.rotation = Rotation::Auto;
    } else if (v == "0") {
      s.rotation = Rotation::Upright;
    } else if (v == "180") {
      s.rotation = Rotation::UpsideDown;
    } else {
      problem(KEY_ROTATION, "must be auto, 0 or 180");
    }
  }

  auto reminderLimit = [&](const char *key, uint16_t &target) {
    if (has(key) && !parseCount(value(key), REMINDER_MINUTES_MAX, target)) {
      problem(key, "must be a whole number of minutes from 0 to 300");
    }
  };
  reminderLimit(KEY_HIGH_REMINDER_MINUTES, s.highReminderMinutes);
  reminderLimit(KEY_LOW_REMINDER_MINUTES, s.lowReminderMinutes);

  bool unitKnown = true;
  if (has(KEY_UNIT)) {
    const std::string &v = value(KEY_UNIT);
    if (v == "mgdl") {
      s.unit = GlucoseUnit::MgDl;
    } else if (v == "mmol") {
      s.unit = GlucoseUnit::MmolL;
    } else {
      unitKnown = false;
      problem(KEY_UNIT, "must be mgdl or mmol");
    }
  }

  // Thresholds can only be judged once the unit is known.
  if (unitKnown) {
    s.thresholds = defaultThresholds(s.unit);
    const char *keys[] = {KEY_URGENT_LOW, KEY_LOW, KEY_HIGH, KEY_VERY_HIGH};
    int16_t *targets[] = {&s.thresholds.urgentLow, &s.thresholds.low, &s.thresholds.high,
                          &s.thresholds.veryHigh};
    const bool mmol = s.unit == GlucoseUnit::MmolL;
    bool allValid = true;
    for (size_t i = 0; i < 4; ++i) {
      if (!has(keys[i])) {
        continue;
      }
      const bool ok = mmol ? parseMmolTenths(value(keys[i]), *targets[i])
                           : parseMgdl(value(keys[i]), *targets[i]);
      if (!ok) {
        allValid = false;
        problem(keys[i], mmol ? "must be 2,2 to 22,2 with at most one decimal"
                              : "must be a whole number from 40 to 400");
      }
    }
    if (allValid) {
      for (size_t i = 1; i < 4; ++i) {
        if (*targets[i] <= *targets[i - 1]) {
          result.problems.push_back({keys[i], std::string("must be above ") + keys[i - 1]});
        }
      }
    }
  }

  result.status = result.problems.empty() ? SettingsStatus::Ok : SettingsStatus::Invalid;
  return result;
}

#ifdef ARDUINO

namespace {

constexpr int PIN_SD_CLK = 2;
constexpr int PIN_SD_CMD = 1;
constexpr int PIN_SD_D0 = 3;
constexpr char SETTINGS_PATH[] = "/dexcom-friend.cfg";
// A real settings file is a few hundred bytes. A larger file is not read into memory.
constexpr size_t SETTINGS_MAX_BYTES = 8 * 1024;

// Holds only the stored groups, so clearing them clears it.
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
  if (decodeStored(group, record, unit, values, values)) {
    adjust(values);
    return Stored::Applied;
  }
  nvs.remove(key);
  return Stored::Cleared;
}

bool Settings::store(Group group, GlucoseUnit unit, const Adjustable &values, const Adjustable &file) {
  Preferences nvs;
  const std::vector<uint8_t> record = encodeStored(group, unit, values, file);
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
