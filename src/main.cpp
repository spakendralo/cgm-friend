#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

#include <ctime>
#include <string>
#include <sys/time.h>
#include <vector>

#include "dexcom/dexcom.h"
#include "display/display.h"
#include "orientation/orientation.h"
#include "settings/settings.h"
#include "sound/sound.h"
#include "websetup/websetup.h"
#include "wifi/wifi.h"

constexpr int PIN_I2C_SDA = 15;
constexpr int PIN_I2C_SCL = 14;

// XCA9554 / TCA9554 IO expander
constexpr uint8_t EXPANDER_ADDR = 0x20;
constexpr uint8_t EXPANDER_REG_OUTPUT = 0x01;
constexpr uint8_t EXPANDER_REG_CONFIG = 0x03;  // bit = 0 means output
constexpr uint8_t EXPANDER_STARTUP_PINS = 0b00000111;
constexpr uint8_t EXPANDER_SD_PIN = 0b10000000;
constexpr uint32_t SD_POWER_WAIT_MS = 3000;

constexpr uint32_t SCREEN_INTERVAL_MS = 1000;
// Longer than the worst case of one Dexcom cycle: a few requests, each with 15 s timeouts.
constexpr uint32_t DEXCOM_RESPONSIVE_LIMIT_MS = 3UL * 60 * 1000;
constexpr size_t MAX_PROBLEMS_SHOWN = 8;

const char *const NOTICE = "Not a medical device. Do not use it for treatment decisions.";

GlucoseScreen screen;
Orientation orientation;
Sound sound;
WifiConnection wifi;
WebSetup webSetup(wifi);
DexcomShareClient dexcomClient;
bool settingsOk = false;
Settings dexcomSettings;  // kept until the clock is set and the client starts
Settings::Adjustable fileValues{};  // as the settings file gives them, before stored ones apply
Settings::Adjustable activeValues{};  // in effect
std::vector<Settings::WifiNetwork> fileNetworks;   // from the settings file
std::vector<Settings::WifiNetwork> addedNetworks;  // on the device
bool dexcomStarted = false;
// What the menu uses the Wi-Fi radio for.
enum class RadioJob { None, Search, Test };
RadioJob radioJob = RadioJob::None;
Settings::WifiNetwork testedNetwork;  // to be saved when its test passes

bool expanderWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(EXPANDER_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

int expanderRead(uint8_t reg) {
  Wire.beginTransmission(EXPANDER_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(EXPANDER_ADDR, static_cast<uint8_t>(1)) != 1) {
    return -1;
  }
  return Wire.read();
}

// Waveshare V2 startup: pins 0-2 LOW, 20 ms, HIGH, and pin 7 HIGH for the microSD card.
// Must run before the display starts: pulsing pins 0-2 blanks a display that is already running.
bool runExpanderStartup() {
  const int config = expanderRead(EXPANDER_REG_CONFIG);
  const int output = expanderRead(EXPANDER_REG_OUTPUT);
  if (config < 0 || output < 0) {
    return false;
  }
  uint8_t out = static_cast<uint8_t>(output) & ~EXPANDER_STARTUP_PINS;
  bool ok = expanderWrite(EXPANDER_REG_OUTPUT, out) &&
            expanderWrite(EXPANDER_REG_CONFIG,
                          static_cast<uint8_t>(config) & ~(EXPANDER_STARTUP_PINS | EXPANDER_SD_PIN));
  delay(20);
  out |= EXPANDER_STARTUP_PINS | EXPANDER_SD_PIN;
  return ok && expanderWrite(EXPANDER_REG_OUTPUT, out);
}

void showInstructions(const char *reason) {
  screen.showStatus(reason, StatusTone::Warning,
                    {
                        {"Create dexcom-friend.cfg in the root of a FAT microSD card, one key=value per line:"},
                        {"dexcom_username, dexcom_password", StatusTone::Accent},
                        {"Optional: wifi_ssid, wifi_password (or add Wi-Fi with a phone later), dexcom_region "
                         "(us/ous/jp), unit (mgdl/mmol), urgent_low, low, high, very_high, brightness "
                         "(high/medium/low), reminders (on/off)",
                         StatusTone::Muted},
                        {"Then insert the card and restart."},
                        {NOTICE, StatusTone::Notice},
                    });
}

void showProblems(const SettingsResult &result) {
  std::vector<StatusLine> lines;
  for (size_t i = 0; i < result.problems.size() && i < MAX_PROBLEMS_SHOWN; ++i) {
    lines.push_back({result.problems[i].where + ": " + result.problems[i].reason});
  }
  if (result.problems.size() > MAX_PROBLEMS_SHOWN) {
    lines.push_back(
        {"... and " + std::to_string(result.problems.size() - MAX_PROBLEMS_SHOWN) + " more", StatusTone::Muted});
  }
  lines.push_back({"Edit dexcom-friend.cfg and restart.", StatusTone::Accent});
  lines.push_back({NOTICE, StatusTone::Notice});
  screen.showStatus("Settings file problems", StatusTone::Error, lines);
}

// Serial output never includes setting values, only status and problem key names.
void logSettingsResult(const SettingsResult &result) {
  switch (result.status) {
    case SettingsStatus::Ok: Serial.println("Settings: loaded"); break;
    case SettingsStatus::NoCard: Serial.println("Settings: no microSD card"); break;
    case SettingsStatus::NoFile: Serial.println("Settings: no settings file"); break;
    case SettingsStatus::ReadError: Serial.println("Settings: settings file could not be read"); break;
    case SettingsStatus::Invalid: Serial.println("Settings: invalid"); break;
  }
  for (const auto &problem : result.problems) {
    Serial.printf("  %s: %s\n", problem.where.c_str(), problem.reason.c_str());
  }
}

// Shows network names, never passwords.
std::string wifiStatusText() {
  if (Settings::joinedNetworks(fileNetworks, addedNetworks).empty()) {
    return "No Wi-Fi network";
  }
  const std::string network = wifi.networkName();
  if (wifi.isConnected()) {
    return "Wi-Fi: connected to " + network;
  }
  const std::string reason = wifi.reason();
  if (!reason.empty()) {
    return "Wi-Fi " + std::string(wifi.reasonNetwork()) + ": " + reason + ", retrying";
  }
  return network.empty() ? "Wi-Fi: searching..." : "Wi-Fi: connecting to " + network + "...";
}

// Collects what the glucose screen shows. The most important connection problem gets the status line.
GlucoseScreenState screenState() {
  GlucoseScreenState state;
  state.clockSet = wifi.isTimeSet();
  if (state.clockSet) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    state.nowMs = static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
  }
  const DexcomStatus &dexcom = dexcomClient.latest();
  state.hasReading = dexcom.hasReading;
  state.reading = dexcom.reading;
  state.history = dexcom.history;
  state.noNewerReading = dexcom.noNewerReading;
  state.attemptFailed = dexcom.error.kind != DexcomError::Kind::None;

  if (dexcom.loginStopped) {
    state.problem = "Dexcom " + dexcom.error.reason + ". Fix dexcom-friend.cfg and restart.";
    state.problemIsFatal = true;
  } else if (!wifi.isConnected()) {
    state.problem = wifiStatusText();
    if (wifi.isOffline()) {
      state.problem += ". For phone setup, touch with two fingers.";
    }
  } else if (dexcom.error.kind != DexcomError::Kind::None) {
    state.problem = "Dexcom: " + dexcom.error.reason;
  } else if (state.clockSet && !dexcom.hasReading) {
    state.problem = "Dexcom: logging in...";
  }
  return state;
}

void logWifiChanges() {
  static std::string last;
  const std::string text = wifiStatusText();
  if (text != last) {
    last = text;
    Serial.println(text.c_str());
  }
}

// Logs the UTC offset of the newest reading whenever it changes, to check it against the wearer's local time.
void logReadingOffsetChanges() {
  static bool logged = false;
  static bool lastHas = false;
  static int16_t lastOffset = 0;
  const GlucoseHistory &history = dexcomClient.latest().history;
  if (history.empty()) {
    return;
  }
  const GlucoseReading &newest = history.newest();
  if (logged && newest.hasUtcOffset == lastHas && newest.utcOffsetMinutes == lastOffset) {
    return;
  }
  logged = true;
  lastHas = newest.hasUtcOffset;
  lastOffset = newest.utcOffsetMinutes;
  if (newest.hasUtcOffset) {
    Serial.printf("Dexcom: newest reading has UTC offset %+d min\n", newest.utcOffsetMinutes);
  } else {
    Serial.println("Dexcom: newest reading has no UTC offset");
  }
}

const char *resetReasonText(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "other watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_USB: return "USB";
    default: return "other";
  }
}

// Test aids: `hang` stops the main loop and `hang dexcom` the Dexcom task, for the automatic restart; `beep low` and
// `beep high` play a beep.
void handleSerialCommands() {
  static std::string line;
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c != '\n' && c != '\r') {
      if (line.size() < 32) {
        line += c;
      }
      continue;
    }
    if (line == "hang") {
      Serial.println("Hanging the main loop on purpose; the watchdog should restart the device in about 5 s");
      Serial.flush();
      for (;;) {
      }
    }
    if (line == "hang dexcom") {
      Serial.println("Stopping the Dexcom task on purpose; the device should restart within 3 min");
      dexcomClient.simulateHang();
    }
    if (line == "beep low") {
      sound.beep(Sound::Beep::Low);
    }
    if (line == "beep high") {
      sound.beep(Sound::Beep::High);
    }
    line.clear();
  }
}

void playReminderSound() {
  switch (screen.takeReminderSound()) {
    case display::ReminderSound::Low: sound.beep(Sound::Beep::Low); break;
    case display::ReminderSound::High: sound.beep(Sound::Beep::High); break;
    case display::ReminderSound::None: break;
  }
}

Sound::Volume soundVolume(Settings::ReminderVolume volume) {
  switch (volume) {
    case Settings::ReminderVolume::Loud: return Sound::Volume::Loud;
    case Settings::ReminderVolume::Normal: break;
    case Settings::ReminderVolume::Quiet: return Sound::Volume::Quiet;
  }
  return Sound::Volume::Normal;
}

const char *groupName(Settings::Group group) {
  switch (group) {
    case Settings::Group::Thresholds: return "thresholds";
    case Settings::Group::Reminders: return "reminders";
    case Settings::Group::Display: return "display settings";
    case Settings::Group::RegionTime: return "region and time zone";
    case Settings::Group::NightIdle: break;
  }
  return "night hours and idle timeout";
}

// Replaces the file's settings by those changed on the device.
void applyStoredSettings(Settings &settings) {
  for (Settings::Group group : Settings::GROUPS) {
    switch (settings.applyStored(group)) {
      case Settings::Stored::None: break;
      case Settings::Stored::Applied:
        Serial.printf("Settings: using %s stored on the device\n", groupName(group));
        break;
      case Settings::Stored::Cleared:
        Serial.printf("Settings: stored %s cleared, the file changed\n", groupName(group));
        break;
    }
  }
}

// The networks in use by name, for the menu and the setup page.
std::vector<Settings::KnownNetwork> knownNetworks() {
  return Settings::knownNetworks(fileNetworks, addedNetworks);
}

// Uses these added networks, which are already stored, with those of the settings file.
void useAddedNetworks(const std::vector<Settings::WifiNetwork> &added) {
  addedNetworks = added;
  wifi.setNetworks(Settings::joinedNetworks(fileNetworks, addedNetworks));
  screen.setKnownNetworks(knownNetworks());
}

// Stores the added networks and, when that worked, uses them.
bool changeAddedNetworks(const std::vector<Settings::WifiNetwork> &added) {
  const bool ok = Settings::storeAddedNetworks(added);
  Serial.printf("Settings: storing Wi-Fi networks %s\n", ok ? "done" : "failed");
  if (ok) {
    useAddedNetworks(added);
  }
  return ok;
}

// Uses these settings, which are already stored.
void useSettings(const Settings::Adjustable &values) {
  if (values.rotation != activeValues.rotation) {
    orientation.setRotation(values.rotation);
    screen.setRotation(orientation.upsideDown());
  }
  if (values.reminderVolume != activeValues.reminderVolume) {
    sound.setVolume(soundVolume(values.reminderVolume));
  }
  if (values.dexcomRegion != activeValues.dexcomRegion) {
    dexcomSettings.dexcomRegion = values.dexcomRegion;  // when the client has not started yet
    if (dexcomStarted) {
      dexcomClient.setRegion(values.dexcomRegion);
    }
  }
  activeValues = values;
  screen.setAdjustable(values);
}

// Stores a changed group and, when that worked, applies it.
bool changeSettings(Settings::Group group, const Settings::Adjustable &values) {
  const bool ok = Settings::store(group, values, fileValues);
  Serial.printf("Settings: storing %s %s\n", groupName(group), ok ? "done" : "failed");
  if (ok) {
    const bool newVolume = values.reminderVolume != activeValues.reminderVolume;
    useSettings(values);
    if (newVolume) {
      sound.beep(Sound::Beep::High);  // lets the owner judge it
    }
  }
  return ok;
}

// Clears all stored settings and added networks and, when that worked, goes back to the settings file.
bool resetSettings() {
  const bool ok = Settings::clearStored();
  Serial.printf("Settings: clearing all groups and added Wi-Fi networks %s\n", ok ? "done" : "failed");
  if (ok) {
    useAddedNetworks({});
    useSettings(fileValues);
  }
  return ok;
}

WebSetupView webSetupView() {
  using websetup::Phase;
  const WebSetup::View setup = webSetup.view();
  WebSetupView view;
  view.title = "Phone setup";
  view.message = setup.message;
  view.tone = setup.problem ? StatusTone::Error : StatusTone::Normal;
  if (setup.phase == Phase::Starting) {
    view.message = "Starting...";
  } else if (setup.message.empty()) {
    if (setup.phoneJoined) {
      view.title = "Phone connected";
      view.message = std::string("The setup page should open on the phone. If not, open ") + websetup::PAGE_URL +
                     " in its browser.";
    } else {
      view.qrText = websetup::qrText(setup.name, setup.password);
      view.name = setup.name;
      view.password = setup.password;
      view.address = websetup::PAGE_URL;
    }
  }
  return view;
}

void startWebSetup(bool openPage) {
  webSetup.start(knownNetworks(), {activeValues, fileValues});
  screen.showWebSetup(webSetupView(), openPage);
}

// Runs web setup, stores what the owner changed on the phone, and shows the state on the screen.
void handleWebSetup() {
  if (!webSetup.isActive()) {
    return;
  }
  webSetup.poll();
  const WebSetup::Request request = webSetup.takeRequest();
  bool ok = false;
  switch (request.kind) {
    case WebSetup::Request::Kind::None: break;
    case WebSetup::Request::Kind::Save:
      ok = changeAddedNetworks(Settings::withNetwork(addedNetworks, request.network));
      break;
    case WebSetup::Request::Kind::Forget:
      ok = changeAddedNetworks(Settings::withoutNetwork(addedNetworks, request.network.ssid));
      break;
    case WebSetup::Request::Kind::Store: ok = changeSettings(request.group, request.values); break;
    case WebSetup::Request::Kind::Clear: ok = resetSettings(); break;
  }
  if (request.kind != WebSetup::Request::Kind::None) {
    webSetup.stored(ok, knownNetworks(), activeValues);
  }
  if (webSetup.isActive()) {
    screen.showWebSetup(webSetupView());
  } else {
    screen.endWebSetup();
  }
}

void startRadioJob(RadioJob job) {
  radioJob = job;
  wifi.setSetupOpen(true);  // no attempts of its own meanwhile
}

// Gives the radio back. A network that was tested but not saved is left.
void endRadioJob() {
  radioJob = RadioJob::None;
  testedNetwork = Settings::WifiNetwork();
  wifi.setSetupOpen(false);
}

// Passes the result of a search or a test to the menu, and saves a network that passed.
void handleRadioJob() {
  if (radioJob == RadioJob::None) {
    return;
  }
  if (!screen.menuUsesRadio()) {
    endRadioJob();  // the menu left the page
  } else if (radioJob == RadioJob::Search && !wifi.isSurveying()) {
    std::vector<ConfigMenu::FoundNetwork> found;
    for (const WifiConnection::Visible &v : wifi.survey()) {
      found.push_back({v.ssid, v.open});
    }
    endRadioJob();
    screen.setFoundNetworks(found);
  } else if (radioJob == RadioJob::Test && wifi.test() == WifiConnection::Test::Passed) {
    const bool ok = changeAddedNetworks(Settings::withNetwork(addedNetworks, testedNetwork));
    endRadioJob();
    screen.networkTested(ok, ok ? "" : "It works, but could not be saved.");
  } else if (radioJob == RadioJob::Test && wifi.test() == WifiConnection::Test::Failed) {
    const std::string reason = wifi.testReason();
    endRadioJob();
    screen.networkTested(false, reason);
  }
}

// Does what the owner asked for in the menu: stores or clears settings and applies them, starts or stops web setup, or
// looks for, tests, saves or forgets Wi-Fi networks.
void handleMenuRequest() {
  const ConfigMenu::Request request = screen.takeMenuRequest();
  bool ok = true;
  switch (request.kind) {
    case ConfigMenu::Request::Kind::None: break;
    case ConfigMenu::Request::Kind::StartSetup: startWebSetup(false); break;
    case ConfigMenu::Request::Kind::StopSetup: webSetup.close(); break;
    case ConfigMenu::Request::Kind::Store: ok = changeSettings(request.group, request.values); break;
    case ConfigMenu::Request::Kind::Clear: ok = resetSettings(); break;
    case ConfigMenu::Request::Kind::FindNetworks:
      startRadioJob(RadioJob::Search);
      wifi.startSurvey();
      break;
    case ConfigMenu::Request::Kind::TestNetwork:
      startRadioJob(RadioJob::Test);
      testedNetwork = request.network;
      wifi.startTest(request.network);
      break;
    case ConfigMenu::Request::Kind::SaveNetwork:
    case ConfigMenu::Request::Kind::ForgetNetwork:
      ok = changeAddedNetworks(request.kind == ConfigMenu::Request::Kind::SaveNetwork
                                   ? Settings::withNetwork(addedNetworks, request.network)
                                   : Settings::withoutNetwork(addedNetworks, request.network.ssid));
      if (ok) {
        screen.menuRequestDone();
      }
      break;
  }
  if (!ok) {
    screen.menuRequestFailed();
  }
}

// The Dexcom task runs outside the loop watchdog, so the loop restarts the device if the task stops responding.
void checkDexcomResponsive() {
  if (dexcomStarted && !dexcomClient.isResponsive(millis(), DEXCOM_RESPONSIVE_LIMIT_MS)) {
    Serial.println("Dexcom client stopped responding, restarting");
    Serial.flush();
    esp_restart();
  }
}

void setup() {
  Serial.begin(115200);
  Serial.printf("dexcom-friend starting, last reset: %s\n", resetReasonText(esp_reset_reason()));

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  const bool expanderOk = runExpanderStartup();
  const uint32_t sdPowerOnMs = millis();
  if (!expanderOk) {
    Serial.println("IO expander did not answer");
  }

  screen.begin();
  screen.showStatus("dexcom-friend", StatusTone::Normal, {{"Reading settings...", StatusTone::Muted}});

  // Waveshare's SD example waits 3 s after setting expander pin 7 HIGH before mounting the card.
  while (millis() - sdPowerOnMs < SD_POWER_WAIT_MS) {
    delay(10);
  }
  const SettingsResult result = Settings::load();
  logSettingsResult(result);

  switch (result.status) {
    case SettingsStatus::Ok: break;
    case SettingsStatus::NoCard: showInstructions("No microSD card"); break;
    case SettingsStatus::NoFile: showInstructions("No settings file"); break;
    case SettingsStatus::ReadError: showInstructions("Settings file unreadable"); break;
    case SettingsStatus::Invalid: showProblems(result); break;
  }

  settingsOk = result.status == SettingsStatus::Ok;
  Settings startSettings;
  if (settingsOk) {
    startSettings = result.settings;
    fileValues = startSettings.adjustable();
    applyStoredSettings(startSettings);
  }
  // Without valid settings the screen still follows the sensor, so the instructions can be read either way up.
  activeValues = startSettings.adjustable();
  orientation.begin(activeValues.rotation);
  screen.setRotation(orientation.upsideDown());
  sound.begin();
  sound.setVolume(soundVolume(activeValues.reminderVolume));
  if (settingsOk) {
    screen.applySettings(startSettings, fileValues);
    screen.showReading(screenState());
    fileNetworks = result.settings.wifiNetworks;
    addedNetworks = Settings::loadAddedNetworks();
    screen.setKnownNetworks(knownNetworks());
    wifi.begin(Settings::joinedNetworks(fileNetworks, addedNetworks));
    if (fileNetworks.empty() && addedNetworks.empty()) {
      startWebSetup(true);
    }
    dexcomSettings = startSettings;
  }

  // From here on, the core resets the watchdog after every loop() pass; a stuck loop restarts the device.
  enableLoopWDT();
}

void loop() {
  static uint32_t lastScreenMs = 0;
  handleSerialCommands();
  checkDexcomResponsive();
  if (orientation.poll()) {
    screen.setRotation(orientation.upsideDown());
  }
  screen.poll();
  if (settingsOk) {
    handleMenuRequest();
    wifi.poll();
    handleRadioJob();
    handleWebSetup();
    // Certificate checks need the date, so the client starts after the first NTP sync of this startup.
    if (!dexcomStarted && wifi.isTimeSet()) {
      dexcomStarted = true;
      dexcomClient.begin(dexcomSettings);
      dexcomSettings = Settings();
    }
    const bool changed = dexcomClient.poll();
    const uint32_t now = millis();
    if (changed || now - lastScreenMs >= SCREEN_INTERVAL_MS) {
      lastScreenMs = now;
      logWifiChanges();
      logReadingOffsetChanges();
      screen.showReading(screenState());
      playReminderSound();
    }
  }
  delay(10);
}
