#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../settings/settings.h"
#include "../wifi/wifi.h"

// The logic of Wi-Fi setup without network code, so it builds on the host.
namespace wifisetup {

// Not the usual 192.168.4.1, which collides with some home networks.
constexpr const char *ADDRESS = "10.77.7.1";
constexpr const char *PAGE_URL = "http://10.77.7.1";

constexpr uint32_t IDLE_LIMIT_MS = 10UL * 60 * 1000;  // without a phone joining or a submitted form
constexpr uint32_t CLOSE_AFTER_SUCCESS_MS = 10UL * 1000;

// A known network, by name only.
struct Known {
  std::string ssid;
  bool fromFile = false;
};

std::string escapeHtml(const std::string &text);

// What a phone's camera needs to join a WPA2 network.
std::string qrText(const std::string &name, const std::string &password);

// What a submitted form asks for.
struct Command {
  enum class Kind { None, Add, SaveAnyway, Forget, Survey };
  Kind kind = Kind::None;
  Settings::WifiNetwork network;  // for Add, and the name only for Forget
};

// Reads a form body (application/x-www-form-urlencoded). Kind::None when it is malformed or has another token.
Command parseCommand(const std::string &body, const std::string &token);

enum class Phase {
  Starting,   // listing the visible networks, then opening the access point
  Ready,      // waiting for the owner, perhaps with a message about the last command
  Surveying,
  Testing,
  Storing,    // waiting for the caller to save or forget
  Connected,  // a tested network was saved; ends by itself
  Broken,     // the access point could not be opened
  Ended,
};

// The sequence of states. The owner of the radio and the storage calls it with results and does what takeAction() says.
class Flow {
 public:
  enum class Action { None, Survey, Test, Save, Forget };

  void begin(uint32_t nowMillis, const std::vector<Known> &known);
  void opened(uint32_t nowMillis, bool ok);
  void setKnown(const std::vector<Known> &known) { known_ = known; }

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

  Phase phase() const { return phase_; }
  bool isActive() const { return phase_ != Phase::Ended; }
  // Whether the page has to wait for a result.
  bool isBusy() const;
  const std::vector<Known> &known() const { return known_; }
  // The result of the last command, or what is going on. Never contains a password.
  const std::string &message() const { return message_; }
  bool isProblem() const { return problem_; }
  // Whether a failed network can be saved without another test.
  bool canSaveAnyway() const { return canSaveAnyway_; }

 private:
  void say(const std::string &message, bool problem = false);
  void store(Action action, const std::string &message);

  Phase phase_ = Phase::Ended;
  Action action_ = Action::None;
  Action storing_ = Action::None;
  std::vector<Known> known_;
  Settings::WifiNetwork network_;
  bool passed_ = false;
  bool canSaveAnyway_ = false;
  std::string message_;
  bool problem_ = false;
  uint32_t lastUseMs_ = 0;
  uint32_t connectedMs_ = 0;
};

// The setup page. `version` changes with every new state, so a waiting page can tell when to reload.
std::string renderPage(const Flow &flow, const std::vector<WifiConnection::Visible> &visible, const std::string &token,
                       uint32_t version);

}  // namespace wifisetup

#ifdef ARDUINO

// Runs Wi-Fi setup: a temporary access point with a web page on which the owner adds and forgets networks. One
// instance, which lives as long as the firmware.
class WifiSetup {
 public:
  explicit WifiSetup(WifiConnection &wifi) : wifi_(wifi) {}

  // Starts setup. The access point opens a few seconds later, once the visible networks are listed.
  void start(const std::vector<wifisetup::Known> &known);
  void close();
  bool isActive() const { return flow_.isActive(); }

  // Call from the main loop. Never blocks for long.
  void poll();

  // A network to save, or the name of one to forget. The caller answers with stored().
  struct Request {
    enum class Kind { None, Save, Forget };
    Kind kind = Kind::None;
    Settings::WifiNetwork network;
  };
  Request takeRequest();
  // `known` are the networks known now.
  void stored(bool ok, const std::vector<wifisetup::Known> &known);

  // What the screen shows.
  struct View {
    wifisetup::Phase phase = wifisetup::Phase::Ended;
    bool phoneJoined = false;
    std::string name;      // of the access point
    std::string password;  // of the access point; only for the screen
    std::string message;
    bool problem = false;
  };
  View view() const;

 private:
  bool open();
  void publish();

  WifiConnection &wifi_;
  wifisetup::Flow flow_;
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
