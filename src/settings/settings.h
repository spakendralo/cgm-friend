#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../glucose/glucose.h"
#include "../timezone/timezone.h"

struct SettingsResult;

// Device settings from `/dexcom-friend.cfg` on the microSD card.
struct Settings {
  enum class Region { US, OUS, JP };
  enum class Brightness { High, Medium, Low };
  // `auto` follows the motion sensor; the others fix the picture upright or upside down.
  enum class Rotation { Auto, Upright, UpsideDown };

  // Thresholds in the chosen unit: whole mg/dL, or tenths of mmol/L (`39` means 3,9 mmol/L).
  struct Thresholds {
    int16_t urgentLow;
    int16_t low;
    int16_t high;
    int16_t veryHigh;
  };

  // The settings the owner can also change on the device, in groups that are stored separately.
  enum class Group { Thresholds, Reminders, Display, NightIdle };
  static constexpr Group GROUPS[] = {Group::Thresholds, Group::Reminders, Group::Display, Group::NightIdle};

  // See the fields of the same names below.
  struct Adjustable {
    Thresholds thresholds;
    bool remindersOn;
    uint16_t highReminderMinutes;
    uint16_t lowReminderMinutes;
    Brightness brightness;
    Rotation rotation;
    uint16_t nightStartMinute;
    uint16_t nightEndMinute;
    uint8_t idleOffHours;
  };

  static constexpr int REMINDER_MINUTES_MAX = 300;
  static constexpr int IDLE_OFF_HOURS_MAX = 99;

  struct WifiNetwork {
    std::string ssid;
    std::string password;  // empty for an open network
  };
  static constexpr int MAX_WIFI_NETWORKS = 5;

  // At least one when the settings are valid, in order of their number in the file (`wifi_ssid` is network 1).
  std::vector<WifiNetwork> wifiNetworks;
  std::string dexcomUsername;
  std::string dexcomPassword;
  Region dexcomRegion = Region::OUS;
  GlucoseUnit unit = GlucoseUnit::MgDl;
  Thresholds thresholds = defaultThresholds(GlucoseUnit::MgDl);
  Brightness brightness = Brightness::Low;
  // Set by the optional `timezone` key. Without it, local time comes from the Dexcom readings.
  bool hasTimeZone = false;
  TimeZone timeZone;
  // Night, in minutes after local midnight: from `nightStartMinute` up to `nightEndMinute`, crossing midnight when the
  // start is later. The two always differ.
  uint16_t nightStartMinute = 22 * 60;
  uint16_t nightEndMinute = 7 * 60;
  // Daytime hours without a touch before the display turns off; 0 never turns it off.
  uint8_t idleOffHours = 6;
  Rotation rotation = Rotation::Auto;
  // False turns off all reminders and keeps their limits. Only changed on the device, so there is no key for it.
  bool remindersOn = true;
  // Minutes above `high` or below `low` before a reminder; 0 never reminds.
  uint16_t highReminderMinutes = 120;
  uint16_t lowReminderMinutes = 30;

  static Thresholds defaultThresholds(GlucoseUnit unit);

  // Whether thresholds lie within Dexcom's reporting range and increase from `urgentLow` to `veryHigh`.
  static bool validThresholds(const Thresholds &thresholds, GlucoseUnit unit);

  Adjustable adjustable() const;
  void adjust(const Adjustable &values);

  // Whether two sets of settings agree in a group.
  static bool sameGroup(Group group, const Adjustable &a, const Adjustable &b);

  // The record kept for a group changed on the device: a format version, the unit for thresholds, the group's values,
  // and those the settings file gave at that time. Builds on the host, for tests.
  static std::vector<uint8_t> encodeStored(Group group, GlucoseUnit unit, const Adjustable &values,
                                           const Adjustable &file);
  // Reads such a record into the group's fields of `values`. False, leaving `values` as they are, when it is damaged,
  // of another version, or does not belong to this unit and these file values because the file was edited since.
  static bool decodeStored(Group group, const std::vector<uint8_t> &record, GlucoseUnit unit, const Adjustable &file,
                           Adjustable &values);

  // Parses and validates the text of a settings file. Builds on the host, for tests.
  static SettingsResult parse(const std::string &text);

#ifdef ARDUINO
  // Mounts the microSD card, reads the settings file, parses it and unmounts the card.
  // The IO expander must already have set pin 7 HIGH at least 3 s earlier.
  static SettingsResult load();

  enum class Stored { None, Applied, Cleared };

  // Replaces a group's settings, which must still be those of a valid settings file, by the ones stored in NVS. Clears
  // stored ones that no longer belong to the file.
  Stored applyStored(Group group);

  // Both return whether they succeeded. `file` are the values of the settings file.
  static bool store(Group group, GlucoseUnit unit, const Adjustable &values, const Adjustable &file);
  // Clears all groups.
  static bool clearStored();
#endif
};

enum class SettingsStatus {
  Ok,
  NoCard,      // the card could not be mounted
  NoFile,      // the card is mounted, but there is no settings file
  ReadError,   // the file exists but could not be read
  Invalid,     // the file was read, see the problems
};

// One problem in the settings file. `where` is a key name or `line N`. Neither field ever contains a value.
struct SettingsProblem {
  std::string where;
  std::string reason;
};

struct SettingsResult {
  SettingsStatus status = SettingsStatus::Ok;
  Settings settings;
  std::vector<SettingsProblem> problems;
};
