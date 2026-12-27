#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../glucose/glucose.h"
#include "../settings/settings.h"

// The on-device configuration menu: its pages, what each touch does and when it closes. The display draws it, and the
// main loop stores what it reports. Builds on the host.
class ConfigMenu {
 public:
  using Group = Settings::Group;

  // `Top` lists the groups, `Group` the settings of one. Numbers are changed in the editor, others on a page of choices.
  // `Wifi` lists the known networks, `WifiNetwork` is about one of them, and `WifiSetup` shows the running Wi-Fi setup.
  enum class Page { Closed, Top, Group, Editor, Choices, ConfirmReset, Wifi, WifiNetwork, WifiSetup };

  // A setting. Its value is a number: as in Settings::Adjustable, with enums and the switch as their number.
  enum class Item {
    VeryHigh, High, Low, VeryLow,
    RemindersOn, HighReminder, LowReminder,
    Brightness, Rotation,
    NightStart, NightEnd, IdleOff,
  };

  enum class Action {
    None, OpenGroup, Edit, Choose, Minus, Plus, Back, Cancel, Save, Reset, Close,
    OpenWifi, OpenNetwork, More, Add, Forget,
  };

  // A known Wi-Fi network, by name only.
  struct Network {
    std::string ssid;
    bool fromFile = false;  // it cannot be forgotten on the device
  };

  // A list row or button, where it is drawn at no drift offset.
  struct Button {
    Action action = Action::None;
    Group group = Group::Thresholds;  // for OpenGroup
    Item item = Item::VeryHigh;       // for Edit and Choose
    int16_t choice = 0;               // for Choose, and the index of the network for OpenNetwork
    int16_t x = 0;
    int16_t y = 0;
    int16_t width = 0;
    int16_t height = 0;
  };

  // What the owner asked for. The caller answers Store and Clear with setActive() or requestFailed(), Forget with
  // setNetworks() or requestFailed(), and the others not at all.
  struct Request {
    enum class Kind { None, Store, Clear, Forget, StartSetup, StopSetup };
    Kind kind = Kind::None;
    // For Store: the changed group, and all settings with the change made.
    Group group = Group::Thresholds;
    Settings::Adjustable values{};
    std::string ssid;  // for Forget
  };

  static constexpr uint32_t TIMEOUT_MS = 60 * 1000;
  static constexpr uint32_t REPEAT_DELAY_MS = 500;
  static constexpr uint32_t REPEAT_MS = 100;

  static const char *name(Group group);
  static const char *name(Item item);
  // The settings of a group, in the order of its page.
  static std::vector<Item> items(Group group);
  // The values to choose from, or none for a setting that is changed in the editor.
  static std::vector<int16_t> choices(Item item);
  static int16_t valueOf(const Settings::Adjustable &settings, Item item);

  // `active` are the settings in effect, `file` those of the settings file.
  void begin(GlucoseUnit unit, const Settings::Adjustable &active, const Settings::Adjustable &file);

  // The known networks, after begin().
  void setNetworks(const std::vector<Network> &networks);

  void open(uint32_t nowMillis);
  // Opens the menu at the setup page, for a setup that the caller started itself.
  void openSetup(uint32_t nowMillis);
  // Setup has ended by itself: closes the menu if it shows the setup page.
  void endSetup();
  bool isOpen() const { return page_ != Page::Closed; }
  Page page() const { return page_; }

  // Call at every poll while a finger is down, with its position less the drift offset.
  void press(uint32_t nowMillis, int16_t x, int16_t y, bool twoFingers);
  // Call when the finger lifts. `tap` is false for a swipe or a touch with two fingers.
  void release(uint32_t nowMillis, bool tap);
  // Call regularly: closes the menu after TIMEOUT_MS without a touch.
  void poll(uint32_t nowMillis);

  // The request since the last call. The page that asked stays open until it is answered.
  Request takeRequest();
  const std::vector<Network> &networks() const { return networks_; }
  // The network of the WifiNetwork page.
  const Network &network() const { return network_; }

  // The settings now in effect. Leaves the page when that answers its request.
  void setActive(const Settings::Adjustable &active);
  void requestFailed();
  // The last request of this page failed.
  bool failed() const { return failed_; }

  const Settings::Adjustable &active() const { return active_; }
  // The groups whose active settings differ from the settings file.
  std::vector<Group> changedGroups() const;
  // Whether a reset would forget any network.
  bool hasAddedNetworks() const;

  // The group of the current page.
  Group group() const { return group_; }
  // The setting of the editor or the page of choices, and the editor's value, which may be unsaved.
  Item edited() const { return edited_; }
  int16_t editedValue() const { return value_; }
  // Whether `Minus` or `Plus` can still change the value.
  bool canStep(Action action) const { return stepped(action) != value_; }

  std::vector<Button> buttons() const;

 private:
  bool hit(const Button &button, int16_t x, int16_t y) const;
  void show(Page page);
  int16_t stepped(Action action) const;
  void act(const Button &button);
  void save();

  GlucoseUnit unit_ = GlucoseUnit::MgDl;
  Settings::Adjustable active_ = Settings().adjustable();
  Settings::Adjustable file_ = active_;
  Page page_ = Page::Closed;
  Group group_ = Group::Thresholds;
  Item edited_ = Item::VeryHigh;
  int16_t value_ = 0;
  std::vector<Network> networks_;
  Network network_;
  size_t firstNetwork_ = 0;  // the first one listed
  uint32_t lastTouchMs_ = 0;

  Request request_;
  bool waiting_ = false;  // for the answer to a request
  bool failed_ = false;

  bool down_ = false;
  Button pressed_;           // where the touch started; None beside the buttons
  bool onPressed_ = false;   // whether the finger was last seen on it
  bool canRepeat_ = false;   // `Minus` or `Plus` held without a break
  bool repeated_ = false;
  uint32_t nextRepeatMs_ = 0;
};
