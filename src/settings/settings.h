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
  // Minutes above `high` or below `low` before a reminder; 0 never reminds.
  uint16_t highReminderMinutes = 120;
  uint16_t lowReminderMinutes = 30;

  static Thresholds defaultThresholds(GlucoseUnit unit);

  // Parses and validates the text of a settings file. Builds on the host, for tests.
  static SettingsResult parse(const std::string &text);

#ifdef ARDUINO
  // Mounts the microSD card, reads the settings file, parses it and unmounts the card.
  // The IO expander must already have set pin 7 HIGH at least 3 s earlier.
  static SettingsResult load();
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
