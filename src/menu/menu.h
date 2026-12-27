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
  // `PhoneSetup` shows the running web setup. `Wifi` lists the known networks, `Network` is the page of one of them,
  // `Found` lists those in range, and `Join` shows the test of a new one. `Text` is the text editor.
  enum class Page { Closed, Top, Group, Editor, Choices, ConfirmReset, PhoneSetup, Wifi, Network, Found, Text, Join };

  // A setting. Its value is a number: as in Settings::Adjustable, with enums and the switch as their number.
  enum class Item {
    VeryHigh, High, Low, VeryLow,
    RemindersOn, HighReminder, LowReminder, ReminderVolume,
    Brightness, Rotation,
    NightStart, NightEnd, IdleOff,
    Unit, DexcomRegion, TimeZone,
  };

  // The value of Item::TimeZone is 0 for `auto`, the number of a common zone counted from 1, or this for another one.
  static constexpr int16_t OTHER_TIME_ZONE = -1;

  enum class Action {
    None, OpenGroup, OpenSetup, Edit, Choose, Minus, Plus, Back, Cancel, Save, Reset, Close,
    More, OpenWifi, AddNetwork, OpenNetwork, PickNetwork, OtherNetwork, Forget, Key,
  };

  // A list row or button, where it is drawn at no drift offset.
  struct Button {
    Action action = Action::None;
    Group group = Group::Thresholds;  // for OpenGroup
    Item item = Item::VeryHigh;       // for Edit and Choose
    int16_t choice = 0;               // for Choose, and the number of the network or key
    int16_t x = 0;
    int16_t y = 0;
    int16_t width = 0;
    int16_t height = 0;
    std::string label;  // for Key and the networks
  };

  // A network in range.
  struct FoundNetwork {
    std::string ssid;
    bool open = false;
  };

  // What the text editor is for.
  enum class TextKind { NetworkName, Password, TimeZone };

  enum class JoinState { Running, Passed, Failed };

  // What the owner asked for. The caller answers Store and Clear with setActive(), SaveNetwork and ForgetNetwork with
  // requestDone(), or any of them with requestFailed(). It answers FindNetworks with setFoundNetworks() and TestNetwork,
  // which also saves a network that passed, with networkTested(). The others have no answer.
  struct Request {
    enum class Kind {
      None, Store, Clear, StartSetup, StopSetup, FindNetworks, TestNetwork, SaveNetwork, ForgetNetwork,
    };
    Kind kind = Kind::None;
    // For Store: the changed group, and all settings with the change made.
    Group group = Group::Thresholds;
    Settings::Adjustable values{};
    Settings::WifiNetwork network;  // for the last three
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
  void begin(const Settings::Adjustable &active, const Settings::Adjustable &file);

  // The networks in use. A reset would forget those that are not from the file. After begin().
  void setKnownNetworks(const std::vector<Settings::KnownNetwork> &known) { known_ = known; }
  // The networks in range, strongest first.
  void setFoundNetworks(const std::vector<FoundNetwork> &found);
  // The result of a test: whether the network was joined and saved, or why not.
  void networkTested(bool ok, const std::string &reason);
  // Whether a search or a test is wanted. When it ends early, the caller stops it.
  bool usesRadio() const;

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

  // The settings now in effect. Leaves the page when that answers its request.
  void setActive(const Settings::Adjustable &active);
  void requestDone();
  void requestFailed();
  // The last request of this page failed.
  bool failed() const { return failed_; }

  const Settings::Adjustable &active() const { return active_; }
  // The groups whose active settings differ from the settings file.
  std::vector<Group> changedGroups() const { return Settings::changedGroups(active_, file_); }
  bool hasAddedNetworks() const { return addedNetworks() > 0; }

  // Whether the page is a list of low rows, with its title in the smaller space above them.
  bool isList() const;
  bool isSearching() const { return searching_; }
  // Why an input was refused, until the next touch.
  const std::string &problem() const { return problem_; }
  // The network of the pages `Network` and `Join`, and of the password. Never its password.
  const std::string &networkName() const { return network_.ssid; }
  bool isNetworkFromFile() const { return networkFromFile_; }
  JoinState joinState() const { return joinState_; }
  const std::string &joinReason() const { return joinReason_; }
  TextKind textKind() const { return textKind_; }
  // The text as it may be shown: a password is masked, except for the character just typed.
  std::string shownText() const;

  // The group of the current page.
  Group group() const { return group_; }
  // The setting of the editor or the page of choices, and the editor's value, which may be unsaved.
  Item edited() const { return edited_; }
  int16_t editedValue() const { return value_; }
  // Whether `Minus` or `Plus` can still change the value.
  bool canStep(Action action) const { return stepped(action) != value_; }

  std::vector<Button> buttons() const;

 private:
  // A key of the text editor: a group of characters to choose from, a character, or a function.
  struct EditorKey {
    enum class Kind { Group, Character, Delete, Layout, Back };
    Kind kind;
    std::string label;
    int value;  // the group, character or layout
  };
  enum class Layout { Small, Capital, Digits, Symbols };

  size_t addedNetworks() const;
  std::vector<Button> rows() const;
  std::vector<EditorKey> keys() const;
  void openText(TextKind kind, const std::string &text);
  void pressKey(const EditorKey &key);
  void saveText();
  bool acceptName(const std::string &ssid);
  void startTest();
  void ask(Request::Kind kind);
  bool hit(const Button &button, int16_t x, int16_t y) const;
  void show(Page page);
  int16_t stepped(Action action) const;
  void act(const Button &button);
  void save();

  Settings::Adjustable active_ = Settings().adjustable();
  Settings::Adjustable file_ = active_;
  Page page_ = Page::Closed;
  Group group_ = Group::Thresholds;
  Item edited_ = Item::VeryHigh;
  int16_t value_ = 0;
  size_t part_ = 0;  // of a list that does not fit

  std::vector<Settings::KnownNetwork> known_;
  std::vector<FoundNetwork> found_;
  bool searching_ = false;
  Settings::WifiNetwork network_;  // the one looked at or being added
  bool networkFromFile_ = false;
  JoinState joinState_ = JoinState::Running;
  std::string joinReason_;

  TextKind textKind_ = TextKind::NetworkName;
  std::string text_;
  bool reveal_ = false;  // the last character was just typed
  Layout layout_ = Layout::Small;
  int openKey_ = -1;  // the group of characters shown, or -1
  std::string problem_;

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
