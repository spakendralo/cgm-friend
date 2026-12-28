#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../glucose/glucose.h"
#include "../timezone/timezone.h"

struct SettingsProblem;
struct SettingsResult;

// Device settings from `/dexcom-friend.cfg` on the microSD card.
struct Settings {
  enum class Region { US, OUS, JP };
  enum class Brightness { High, Medium, Low };
  // `auto` follows the motion sensor; the others fix the picture upright or upside down.
  enum class Rotation { Auto, Upright, UpsideDown };
  // A decoration drawn over the screen.
  enum class Skin { None, Christmas };
  enum class ReminderVolume { Loud, Normal, Quiet };

  // Thresholds in the chosen unit: whole mg/dL, or tenths of mmol/L (`39` means 3,9 mmol/L).
  struct Thresholds {
    int16_t urgentLow;
    int16_t low;
    int16_t high;
    int16_t veryHigh;
  };

  // The settings the owner can also change on the device, in groups that are stored separately.
  enum class Group { Thresholds, Reminders, Display, NightIdle, Time };
  static constexpr Group GROUPS[] = {Group::Thresholds, Group::Reminders, Group::Display, Group::NightIdle,
                                     Group::Time};

  // See the fields of the same names below.
  struct Adjustable {
    Thresholds thresholds;
    bool remindersOn;
    uint16_t highReminderMinutes;
    uint16_t lowReminderMinutes;
    ReminderVolume reminderVolume;
    Brightness brightness;
    Rotation rotation;
    Skin skin;
    uint16_t nightStartMinute;
    uint16_t nightEndMinute;
    uint8_t idleOffHours;
    GlucoseUnit unit;  // of the thresholds, with which it is stored
    std::string timeZoneText;
  };

  static constexpr int REMINDER_MINUTES_MAX = 300;
  static constexpr int IDLE_OFF_HOURS_MAX = 99;
  // Lengths of texts, in characters.
  static constexpr size_t TIME_ZONE_MAX = 64;
  static constexpr size_t SSID_MAX = 32;
  static constexpr size_t WIFI_PASSWORD_MAX = 64;

  struct WifiNetwork {
    std::string ssid;
    std::string password;  // empty for an open network
  };
  // A network in use, by name only.
  struct KnownNetwork {
    std::string ssid;
    bool fromFile = false;
  };
  static constexpr int MAX_WIFI_NETWORKS = 5;
  static constexpr size_t MAX_ADDED_NETWORKS = 5;  // on the device, besides those of the file

  // Those of the file, in order of their number (`wifi_ssid` is network 1). May be empty.
  std::vector<WifiNetwork> wifiNetworks;
  std::string dexcomUsername;
  std::string dexcomPassword;
  Region dexcomRegion = Region::OUS;
  GlucoseUnit unit = GlucoseUnit::MgDl;
  Thresholds thresholds = defaultThresholds(GlucoseUnit::MgDl);
  Brightness brightness = Brightness::Low;
  // A POSIX TZ string, or empty for `auto`: local time then comes from the Dexcom readings.
  std::string timeZoneText;
  // Night, in minutes after local midnight: from `nightStartMinute` up to `nightEndMinute`, crossing midnight when the
  // start is later. The two always differ.
  uint16_t nightStartMinute = 22 * 60;
  uint16_t nightEndMinute = 7 * 60;
  // Daytime hours without a touch before the display turns off; 0 never turns it off.
  uint8_t idleOffHours = 6;
  Rotation rotation = Rotation::Auto;
  Skin skin = Skin::None;
  // False turns off all reminders and keeps their limits.
  bool remindersOn = true;
  // Minutes above `high` or below `low` before a reminder; 0 never reminds.
  uint16_t highReminderMinutes = 120;
  uint16_t lowReminderMinutes = 30;
  ReminderVolume reminderVolume = ReminderVolume::Normal;

  static Thresholds defaultThresholds(GlucoseUnit unit);

  // Whether thresholds lie within Dexcom's reporting range and increase from `urgentLow` to `veryHigh`.
  static bool validThresholds(const Thresholds &thresholds, GlucoseUnit unit);

  // The settings with another unit, and the thresholds converted to it so that they stay valid.
  static Adjustable withUnit(Adjustable values, GlucoseUnit unit);

  // Null for a TZ string that can be used, otherwise what is wrong with it.
  static const char *timeZoneProblem(const std::string &text);

  Adjustable adjustable() const;
  void adjust(const Adjustable &values);

  // Whether two sets of settings agree in a group.
  static bool sameGroup(Group group, const Adjustable &a, const Adjustable &b);

  // The groups in which two sets of settings differ.
  static std::vector<Group> changedGroups(const Adjustable &a, const Adjustable &b);

  // A setting as text, with the key and in the form of the settings file.
  struct Field {
    std::string key;
    std::string value;
  };
  // The settings of a group, in the order of the menu.
  static std::vector<Field> fields(Group group, const Adjustable &values);
  // Reads all fields of a group into `values`, by the rules of the settings file. When any is missing or invalid, returns
  // what is wrong and leaves `values` as they are. Thresholds are read in the unit `values` have, and then converted when
  // the given unit is another one.
  static std::vector<SettingsProblem> readFields(Group group, const std::vector<Field> &given, Adjustable &values);

  // The record kept for a group changed on the device: a format version, the unit for thresholds, the group's values,
  // and those the settings file gave at that time. Builds on the host, for tests.
  static std::vector<uint8_t> encodeStored(Group group, const Adjustable &values, const Adjustable &file);
  // Reads such a record into the group's fields of `values`. False, leaving `values` as they are, when it is damaged,
  // of another version, or does not belong to these file values because the file was edited since.
  static bool decodeStored(Group group, const std::vector<uint8_t> &record, const Adjustable &file, Adjustable &values);

  // Null when the name and password are valid, otherwise what is wrong with them.
  static const char *ssidProblem(const std::string &ssid);
  static const char *wifiPasswordProblem(const std::string &password);

  // The added networks with one more, which replaces an added one of the same name, or without the one of a name.
  static std::vector<WifiNetwork> withNetwork(std::vector<WifiNetwork> added, const WifiNetwork &network);
  static std::vector<WifiNetwork> withoutNetwork(std::vector<WifiNetwork> added, const std::string &ssid);
  // The networks in use: those of the file, then the added ones. For a name in both, the added password counts.
  static std::vector<WifiNetwork> joinedNetworks(std::vector<WifiNetwork> file, const std::vector<WifiNetwork> &added);
  // Their names. A name in both counts as added: forgetting it brings back the file's password.
  static std::vector<KnownNetwork> knownNetworks(const std::vector<WifiNetwork> &file,
                                                 const std::vector<WifiNetwork> &added);

  // The record of the added networks. Decoding a damaged record gives none and false.
  static std::vector<uint8_t> encodeNetworks(const std::vector<WifiNetwork> &added);
  static bool decodeNetworks(const std::vector<uint8_t> &record, std::vector<WifiNetwork> &added);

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
  static bool store(Group group, const Adjustable &values, const Adjustable &file);
  // Clears all groups and the added networks.
  static bool clearStored();

  // The networks added on the device. Storing returns whether it succeeded.
  static std::vector<WifiNetwork> loadAddedNetworks();
  static bool storeAddedNetworks(const std::vector<WifiNetwork> &added);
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
