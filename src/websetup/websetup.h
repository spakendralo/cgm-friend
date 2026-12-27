#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../settings/settings.h"
#include "../wifi/wifi.h"

// The logic of web setup without network code, so it builds on the host.
namespace websetup {

// Not the usual 192.168.4.1, which collides with some home networks.
constexpr const char *ADDRESS = "10.77.7.1";
constexpr const char *PAGE_URL = "http://10.77.7.1";

constexpr uint32_t IDLE_LIMIT_MS = 10UL * 60 * 1000;  // without a phone joining or a submitted form
constexpr uint32_t FINISH_DELAY_MS = 2000;  // lets the phone load the last page

// A known network, by name only.
struct Known {
  std::string ssid;
  bool fromFile = false;
};

// The settings the page can change.
struct Device {
  GlucoseUnit unit = GlucoseUnit::MgDl;
  Settings::Adjustable active = Settings().adjustable();
  Settings::Adjustable file = active;  // as the settings file gives them
};

std::string escapeHtml(const std::string &text);

// What a phone's camera needs to join a WPA2 network.
std::string qrText(const std::string &name, const std::string &password);

// What a submitted form asks for.
struct Command {
  enum class Kind { None, Add, SaveAnyway, Forget, Survey, Store, Reset, Finish };
  Kind kind = Kind::None;
  Settings::WifiNetwork network;  // for Add, and the name only for Forget
  Settings::Group group = Settings::Group::Thresholds;  // for Store
  std::vector<Settings::Field> fields;                  // for Store, as typed
};

// Reads a form body (application/x-www-form-urlencoded). Kind::None when it is malformed or has another token.
Command parseCommand(const std::string &body, const std::string &token);

enum class Phase {
  Starting,   // listing the visible networks, then opening the access point
  Ready,      // waiting for the owner, perhaps with a message about the last command
  Surveying,
  Testing,
  Storing,    // waiting for the caller to save, forget, store or reset
  Finished,   // the owner is done; ends by itself
  Broken,     // the access point could not be opened
  Ended,
};

// The sequence of states. The owner of the radio and the storage calls it with results and does what takeAction() says.
class Flow {
 public:
  enum class Action { None, Survey, Test, Save, Forget, Store, Clear };

  void begin(uint32_t nowMillis, const std::vector<Known> &known, const Device &device);
  void opened(uint32_t nowMillis, bool ok);
  void setKnown(const std::vector<Known> &known) { known_ = known; }
  // The settings now in effect.
  void setActive(const Settings::Adjustable &active) { device_.active = active; }

  void command(uint32_t nowMillis, const Command &command);
  void surveyed();
  void tested(bool passed, const std::string &reason);
  void stored(uint32_t nowMillis, bool ok);
  void phoneJoined(uint32_t nowMillis);
  // Ends the setup when its time is up.
  void poll(uint32_t nowMillis);
  void end();

  Action takeAction();
  // The network of the last command: to be tested, saved or forgotten.
  const Settings::WifiNetwork &network() const { return network_; }
  // The settings to be stored: the changed group, and all of them with the change made.
  Settings::Group group() const { return last_.group; }
  const Settings::Adjustable &values() const { return values_; }

  Phase phase() const { return phase_; }
  bool isActive() const { return phase_ != Phase::Ended; }
  // Whether the page has to wait for a result.
  bool isBusy() const;
  const std::vector<Known> &known() const { return known_; }
  bool hasAddedNetworks() const;
  const Device &device() const { return device_; }
  // The last command, whose part of the page stays open. Without a Wi-Fi password.
  const Command &last() const { return last_; }
  // The texts for the fields of a group: those in effect, or as typed when they were not stored.
  std::vector<Settings::Field> fields(Settings::Group group) const;
  // The result of the last command, or what is going on. Never contains a password.
  const std::string &message() const { return message_; }
  bool isProblem() const { return problem_; }
  // Whether a failed network can be saved without another test.
  bool canSaveAnyway() const { return canSaveAnyway_; }

 private:
  void say(const std::string &message, bool problem = false);
  void store(Action action, const std::string &message);
  void addNetwork();
  void storeGroup(const std::vector<Settings::Field> &typed);

  Phase phase_ = Phase::Ended;
  Action action_ = Action::None;
  Action storing_ = Action::None;
  std::vector<Known> known_;
  Device device_;
  Command last_;  // its fields only when they were not stored
  Settings::Adjustable values_ = Settings().adjustable();
  Settings::WifiNetwork network_;
  bool passed_ = false;
  bool canSaveAnyway_ = false;
  std::string message_;
  bool problem_ = false;
  uint32_t lastUseMs_ = 0;
  uint32_t finishedMs_ = 0;
};

// The setup page. `version` changes with every new state, so a waiting page can tell when to reload.
std::string renderPage(const Flow &flow, const std::vector<WifiConnection::Visible> &visible, const std::string &token,
                       uint32_t version);

}  // namespace websetup

#ifdef ARDUINO

// Runs web setup: a temporary access point with a web page on which the owner adds and forgets Wi-Fi networks and changes
// the device's settings. One instance, which lives as long as the firmware.
class WebSetup {
 public:
  explicit WebSetup(WifiConnection &wifi) : wifi_(wifi) {}

  // Starts setup. The access point opens a few seconds later, once the visible networks are listed.
  void start(const std::vector<websetup::Known> &known, const websetup::Device &device);
  void close();
  bool isActive() const { return flow_.isActive(); }

  // Call from the main loop. Never blocks for long.
  void poll();

  // A network to save, the name of one to forget, a group of settings to store, or a reset of all settings and added
  // networks. The caller answers at once with stored().
  struct Request {
    enum class Kind { None, Save, Forget, Store, Clear };
    Kind kind = Kind::None;
    Settings::WifiNetwork network;
    Settings::Group group = Settings::Group::Thresholds;
    Settings::Adjustable values = Settings().adjustable();  // all settings, with the change to the group made
  };
  Request takeRequest();
  // `known` and `active` are the networks known and the settings in effect now.
  void stored(bool ok, const std::vector<websetup::Known> &known, const Settings::Adjustable &active);

  // What the screen shows.
  struct View {
    websetup::Phase phase = websetup::Phase::Ended;
    bool phoneJoined = false;
    std::string name;      // of the access point
    std::string password;  // of the access point; only for the screen
    std::string message;
    bool problem = false;
  };
  View view() const;

 private:
  bool open();
  void request(Request::Kind kind);
  void publish();

  WifiConnection &wifi_;
  websetup::Flow flow_;
  Request request_;
  std::string name_;
  std::string password_;
  std::string token_;
  bool opened_ = false;
  bool surveyStarted_ = false;
  uint8_t phones_ = 0;
  uint32_t version_ = 0;
};

#endif
