#include "menu.h"

namespace {

// All rows and buttons keep at least 4 px, the largest drift, from the panel edges.
constexpr int16_t PANEL_WIDTH = 368;
constexpr int16_t SIDE = 8;  // beside and between the buttons
constexpr int16_t FULL_WIDTH = PANEL_WIDTH - 2 * SIDE;
constexpr int16_t HALF_WIDTH = (PANEL_WIDTH - 3 * SIDE) / 2;
constexpr int16_t RIGHT_X = 2 * SIDE + HALF_WIDTH;
constexpr int16_t ROW_TOP = 52;
constexpr int16_t ROW_HEIGHT = 68;
constexpr int16_t ROW_STEP = ROW_HEIGHT + SIDE;
// Lists with lower rows, at most five at a time.
constexpr size_t LIST_ROWS = 5;
constexpr size_t HIGH_ROWS = 4;  // more rows than this need a list
constexpr int16_t LIST_TOP = 40;
constexpr int16_t LIST_HEIGHT = 60;
constexpr int16_t LIST_BOTTOM_TOP = LIST_TOP + 5 * (LIST_HEIGHT + SIDE);
constexpr int16_t STEP_TOP = 200;
constexpr int16_t STEP_HEIGHT = 120;
constexpr int16_t BOTTOM_TOP = 364;
constexpr int16_t BOTTOM_HEIGHT = 72;

// The keys of the text editor: 4 rows of 3.
constexpr int16_t KEY_TOP = 104;
constexpr int16_t KEY_WIDTH = (PANEL_WIDTH - 4 * SIDE) / 3;
constexpr int KEY_COLUMNS = 3;

// The characters of each key, by layout. Digits have keys of their own.
constexpr const char *LETTER_KEYS[] = {"abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz"};
constexpr const char *SYMBOL_KEYS[] = {".,:;", "-_+=", "/\\|~", "<>()", "[]{}", "!?'\"`", "@#$%", "&*^ "};
constexpr int CHARACTER_KEYS = 8;

constexpr int REMINDER_STEP = 5;  // minutes
constexpr int NIGHT_STEP = 15;
constexpr int MINUTES_PER_DAY = 24 * 60;

void setValue(Settings::Adjustable &s, ConfigMenu::Item item, int16_t value) {
  using Item = ConfigMenu::Item;
  switch (item) {
    case Item::VeryHigh: s.thresholds.veryHigh = value; break;
    case Item::High: s.thresholds.high = value; break;
    case Item::Low: s.thresholds.low = value; break;
    case Item::VeryLow: s.thresholds.urgentLow = value; break;
    case Item::RemindersOn: s.remindersOn = value != 0; break;
    case Item::HighReminder: s.highReminderMinutes = static_cast<uint16_t>(value); break;
    case Item::LowReminder: s.lowReminderMinutes = static_cast<uint16_t>(value); break;
    case Item::ReminderVolume: s.reminderVolume = static_cast<Settings::ReminderVolume>(value); break;
    case Item::Brightness: s.brightness = static_cast<Settings::Brightness>(value); break;
    case Item::Rotation: s.rotation = static_cast<Settings::Rotation>(value); break;
    case Item::NightStart: s.nightStartMinute = static_cast<uint16_t>(value); break;
    case Item::NightEnd: s.nightEndMinute = static_cast<uint16_t>(value); break;
    case Item::IdleOff: s.idleOffHours = static_cast<uint8_t>(value); break;
    case Item::Unit: s = Settings::withUnit(s, static_cast<GlucoseUnit>(value)); break;
    case Item::DexcomRegion: s.dexcomRegion = static_cast<Settings::Region>(value); break;
    case Item::TimeZone:
      s.timeZoneText = value > 0 ? TimeZone::common()[static_cast<size_t>(value - 1)].text : "";
      break;
  }
}

// The next multiple of `step` above or below a value that is not negative.
int nextMultiple(int value, int step, bool up) {
  return up ? (value / step + 1) * step : (value + step - 1) / step * step - step;
}

ConfigMenu::Button button(ConfigMenu::Action action, int16_t x, int16_t y, int16_t width, int16_t height) {
  ConfigMenu::Button b;
  b.action = action;
  b.x = x;
  b.y = y;
  b.width = width;
  b.height = height;
  return b;
}

bool isStep(ConfigMenu::Action action) {
  return action == ConfigMenu::Action::Minus || action == ConfigMenu::Action::Plus;
}

// The page a page returns to when it is done.
ConfigMenu::Page parentOf(ConfigMenu::Page page) {
  switch (page) {
    case ConfigMenu::Page::Editor:
    case ConfigMenu::Page::Text:
    case ConfigMenu::Page::Choices: return ConfigMenu::Page::Group;
    case ConfigMenu::Page::Network:
    case ConfigMenu::Page::Found:
    case ConfigMenu::Page::Join: return ConfigMenu::Page::Wifi;
    default: return ConfigMenu::Page::Top;
  }
}

}  // namespace

const char *ConfigMenu::name(Group group) {
  switch (group) {
    case Group::Thresholds: return "Thresholds";
    case Group::Reminders: return "Reminders";
    case Group::Display: return "Display";
    case Group::RegionTime: return "Region & time";
    case Group::NightIdle: break;
  }
  return "Night & idle";
}

const char *ConfigMenu::name(Item item) {
  switch (item) {
    case Item::VeryHigh: return "Very high";
    case Item::High: return "High";
    case Item::Low: return "Low";
    case Item::VeryLow: return "Very low";
    case Item::RemindersOn: return "Reminders";
    case Item::HighReminder: return "High after";
    case Item::LowReminder: return "Low after";
    case Item::ReminderVolume: return "Volume";
    case Item::Brightness: return "Brightness";
    case Item::Rotation: return "Rotation";
    case Item::NightStart: return "Night from";
    case Item::NightEnd: return "Night until";
    case Item::Unit: return "Unit";
    case Item::DexcomRegion: return "Dexcom";
    case Item::TimeZone: return "Time zone";
    case Item::IdleOff: break;
  }
  return "Off after";
}

std::vector<ConfigMenu::Item> ConfigMenu::items(Group group) {
  switch (group) {
    case Group::Thresholds: return {Item::VeryHigh, Item::High, Item::Low, Item::VeryLow, Item::Unit};
    case Group::Reminders: return {Item::RemindersOn, Item::HighReminder, Item::LowReminder, Item::ReminderVolume};
    case Group::Display: return {Item::Brightness, Item::Rotation};
    case Group::RegionTime: return {Item::DexcomRegion, Item::TimeZone};
    case Group::NightIdle: break;
  }
  return {Item::NightStart, Item::NightEnd, Item::IdleOff};
}

std::vector<int16_t> ConfigMenu::choices(Item item) {
  auto number = [](auto value) { return static_cast<int16_t>(value); };
  switch (item) {
    case Item::RemindersOn: return {1, 0};
    case Item::ReminderVolume:
      return {number(Settings::ReminderVolume::Loud), number(Settings::ReminderVolume::Normal),
              number(Settings::ReminderVolume::Quiet)};
    case Item::Brightness:
      return {number(Settings::Brightness::High), number(Settings::Brightness::Medium),
              number(Settings::Brightness::Low)};
    case Item::Rotation:
      return {number(Settings::Rotation::Auto), number(Settings::Rotation::Upright),
              number(Settings::Rotation::UpsideDown)};
    case Item::Unit: return {number(GlucoseUnit::MgDl), number(GlucoseUnit::MmolL)};
    case Item::DexcomRegion:
      return {number(Settings::Region::US), number(Settings::Region::OUS), number(Settings::Region::JP)};
    case Item::TimeZone: {
      std::vector<int16_t> all;
      for (size_t i = 0; i <= TimeZone::common().size(); ++i) {
        all.push_back(number(i));
      }
      all.push_back(OTHER_TIME_ZONE);
      return all;
    }
    default: return {};
  }
}

int16_t ConfigMenu::valueOf(const Settings::Adjustable &s, Item item) {
  switch (item) {
    case Item::VeryHigh: return s.thresholds.veryHigh;
    case Item::High: return s.thresholds.high;
    case Item::Low: return s.thresholds.low;
    case Item::VeryLow: return s.thresholds.urgentLow;
    case Item::RemindersOn: return s.remindersOn ? 1 : 0;
    case Item::HighReminder: return static_cast<int16_t>(s.highReminderMinutes);
    case Item::LowReminder: return static_cast<int16_t>(s.lowReminderMinutes);
    case Item::ReminderVolume: return static_cast<int16_t>(s.reminderVolume);
    case Item::Brightness: return static_cast<int16_t>(s.brightness);
    case Item::Rotation: return static_cast<int16_t>(s.rotation);
    case Item::NightStart: return static_cast<int16_t>(s.nightStartMinute);
    case Item::NightEnd: return static_cast<int16_t>(s.nightEndMinute);
    case Item::Unit: return static_cast<int16_t>(s.unit);
    case Item::DexcomRegion: return static_cast<int16_t>(s.dexcomRegion);
    case Item::TimeZone: {
      const std::vector<TimeZone::Common> &zones = TimeZone::common();
      for (size_t i = 0; i < zones.size(); ++i) {
        if (s.timeZoneText == zones[i].text) {
          return static_cast<int16_t>(i + 1);
        }
      }
      return s.timeZoneText.empty() ? 0 : OTHER_TIME_ZONE;
    }
    case Item::IdleOff: break;
  }
  return s.idleOffHours;
}

constexpr int16_t ConfigMenu::OTHER_TIME_ZONE;

void ConfigMenu::begin(const Settings::Adjustable &active, const Settings::Adjustable &file) {
  *this = ConfigMenu();
  active_ = active;
  file_ = file;
}

void ConfigMenu::open(uint32_t nowMillis) {
  lastTouchMs_ = nowMillis;
  show(Page::Top);
}

void ConfigMenu::openSetup(uint32_t nowMillis) {
  lastTouchMs_ = nowMillis;
  show(Page::PhoneSetup);
}

void ConfigMenu::endSetup() {
  if (page_ == Page::PhoneSetup) {
    show(Page::Closed);
  }
}

void ConfigMenu::show(Page page) {
  page_ = page;
  request_ = Request();
  waiting_ = false;
  failed_ = false;
  down_ = false;
  part_ = 0;
  problem_.clear();
  if (page != Page::Text && page != Page::Join) {
    text_.clear();
    network_ = Settings::WifiNetwork();  // also drops a password
  }
  if (page != Page::Found) {
    searching_ = false;
  }
}

size_t ConfigMenu::addedNetworks() const {
  size_t count = 0;
  for (const Settings::KnownNetwork &n : known_) {
    count += n.fromFile ? 0 : 1;
  }
  return count;
}

bool ConfigMenu::usesRadio() const {
  return (page_ == Page::Found && searching_) || (page_ == Page::Join && joinState_ == JoinState::Running);
}

// All rows of a page with a list, without their places.
std::vector<ConfigMenu::Button> ConfigMenu::rows() const {
  std::vector<Button> all;
  auto row = [&all](Action action) -> Button & {
    all.emplace_back();
    all.back().action = action;
    return all.back();
  };
  switch (page_) {
    case Page::Top:
      for (Group group : {Group::Thresholds, Group::Reminders, Group::Display, Group::NightIdle}) {
        row(Action::OpenGroup).group = group;
      }
      row(Action::OpenSetup);
      row(Action::OpenGroup).group = Group::RegionTime;
      row(Action::OpenWifi);
      row(Action::Reset);
      break;
    case Page::Group:
      for (Item item : items(group_)) {
        row(Action::Edit).item = item;
      }
      break;
    case Page::Choices:
      for (int16_t choice : choices(edited_)) {
        Button &b = row(Action::Choose);
        b.item = edited_;
        b.choice = choice;
      }
      break;
    case Page::Wifi:
      row(Action::AddNetwork);
      for (size_t i = 0; i < known_.size(); ++i) {
        Button &b = row(Action::OpenNetwork);
        b.choice = static_cast<int16_t>(i);
        b.label = known_[i].ssid;
      }
      break;
    case Page::Found:
      for (size_t i = 0; i < found_.size(); ++i) {
        Button &b = row(Action::PickNetwork);
        b.choice = static_cast<int16_t>(i);
        b.label = found_[i].ssid;
      }
      row(Action::OtherNetwork);
      break;
    default: break;
  }
  return all;
}

bool ConfigMenu::isList() const {
  return page_ == Page::Top || page_ == Page::Wifi || page_ == Page::Found || rows().size() > HIGH_ROWS;
}

std::vector<ConfigMenu::Button> ConfigMenu::buttons() const {
  std::vector<Button> all;
  auto bottom = [&](Action left, Action right) {
    all.push_back(button(left, SIDE, BOTTOM_TOP, HALF_WIDTH, BOTTOM_HEIGHT));
    all.push_back(button(right, RIGHT_X, BOTTOM_TOP, HALF_WIDTH, BOTTOM_HEIGHT));
  };
  // Places the rows, with a button below them that leaves the page.
  auto list = [&](Action leave) {
    std::vector<Button> shown = rows();
    if (!isList()) {
      int16_t top = ROW_TOP;
      for (Button &b : shown) {
        b.x = SIDE;
        b.y = top;
        b.width = FULL_WIDTH;
        b.height = ROW_HEIGHT;
        all.push_back(b);
        top += ROW_STEP;
      }
      all.push_back(button(leave, SIDE, BOTTOM_TOP, FULL_WIDTH, BOTTOM_HEIGHT));
      return;
    }
    int16_t top = LIST_TOP;
    for (size_t i = part_ * LIST_ROWS; i < shown.size() && i < (part_ + 1) * LIST_ROWS; ++i) {
      Button &b = shown[i];
      b.x = SIDE;
      b.y = top;
      b.width = FULL_WIDTH;
      b.height = LIST_HEIGHT;
      all.push_back(b);
      top += LIST_HEIGHT + SIDE;
    }
    if (shown.size() > LIST_ROWS) {
      all.push_back(button(Action::More, SIDE, LIST_BOTTOM_TOP, HALF_WIDTH, LIST_HEIGHT));
      all.push_back(button(leave, RIGHT_X, LIST_BOTTOM_TOP, HALF_WIDTH, LIST_HEIGHT));
    } else {
      all.push_back(button(leave, SIDE, LIST_BOTTOM_TOP, FULL_WIDTH, LIST_HEIGHT));
    }
  };
  switch (page_) {
    case Page::Closed: break;
    case Page::Top: list(Action::Close); break;
    case Page::PhoneSetup:
      all.push_back(button(Action::Close, SIDE, LIST_BOTTOM_TOP, FULL_WIDTH, LIST_HEIGHT));
      break;
    case Page::Group:
    case Page::Wifi: list(Action::Back); break;
    case Page::Choices:
    case Page::Found: list(Action::Cancel); break;
    case Page::Network:
      if (networkFromFile_) {
        all.push_back(button(Action::Back, SIDE, BOTTOM_TOP, FULL_WIDTH, BOTTOM_HEIGHT));
      } else {
        bottom(Action::Back, Action::Forget);
      }
      break;
    case Page::Join:
      if (joinState_ == JoinState::Failed) {
        bottom(Action::Cancel, Action::Save);
      } else {
        all.push_back(button(joinState_ == JoinState::Passed ? Action::Back : Action::Cancel, SIDE, BOTTOM_TOP,
                             FULL_WIDTH, BOTTOM_HEIGHT));
      }
      break;
    case Page::Text: {
      const std::vector<EditorKey> shown = keys();
      for (size_t i = 0; i < shown.size(); ++i) {
        const auto column = static_cast<int16_t>(i % KEY_COLUMNS);
        const auto line = static_cast<int16_t>(i / KEY_COLUMNS);
        Button b = button(Action::Key, SIDE + column * (KEY_WIDTH + SIDE), KEY_TOP + line * (LIST_HEIGHT + SIDE),
                          KEY_WIDTH, LIST_HEIGHT);
        b.choice = static_cast<int16_t>(i);
        b.label = shown[i].label;
        all.push_back(b);
      }
      all.push_back(button(Action::Cancel, SIDE, LIST_BOTTOM_TOP, HALF_WIDTH, LIST_HEIGHT));
      all.push_back(button(Action::Save, RIGHT_X, LIST_BOTTOM_TOP, HALF_WIDTH, LIST_HEIGHT));
      break;
    }
    case Page::Editor:
      all.push_back(button(Action::Minus, SIDE, STEP_TOP, HALF_WIDTH, STEP_HEIGHT));
      all.push_back(button(Action::Plus, RIGHT_X, STEP_TOP, HALF_WIDTH, STEP_HEIGHT));
      bottom(Action::Cancel, Action::Save);
      break;
    case Page::ConfirmReset: bottom(Action::Cancel, Action::Reset); break;
  }
  return all;
}

std::vector<ConfigMenu::EditorKey> ConfigMenu::keys() const {
  using Kind = EditorKey::Kind;
  auto characters = [this](int key) {
    std::string text = layout_ == Layout::Symbols ? SYMBOL_KEYS[key] : LETTER_KEYS[key];
    if (layout_ == Layout::Capital) {
      for (char &c : text) {
        c = static_cast<char>(c - 'a' + 'A');
      }
    }
    return text;
  };
  auto layoutKey = [](Layout layout) {
    const char *const LABELS[] = {"abc", "ABC", "123", "#+="};
    return EditorKey{Kind::Layout, LABELS[static_cast<int>(layout)], static_cast<int>(layout)};
  };
  std::vector<EditorKey> all;
  if (openKey_ >= 0) {
    for (char c : characters(openKey_)) {
      all.push_back({Kind::Character, c == ' ' ? "space" : std::string(1, c), c});
    }
    all.push_back({Kind::Back, "Back", 0});
    return all;
  }
  const EditorKey erase = {Kind::Delete, "Del", 0};
  if (layout_ == Layout::Digits) {
    for (char c = '1'; c <= '9'; ++c) {
      all.push_back({Kind::Character, std::string(1, c), c});
    }
    all.push_back(erase);
    all.push_back({Kind::Character, "0", '0'});
    all.push_back(layoutKey(Layout::Small));
    return all;
  }
  for (int i = 0; i < CHARACTER_KEYS; ++i) {
    std::string label = characters(i);
    if (label.back() == ' ') {
      label += "sp";
    }
    all.push_back({Kind::Group, label, i});
  }
  all.push_back(erase);
  for (Layout layout : {Layout::Small, Layout::Capital, Layout::Digits, Layout::Symbols}) {
    if (layout != layout_) {
      all.push_back(layoutKey(layout));
    }
  }
  return all;
}

std::string ConfigMenu::shownText() const {
  if (textKind_ != TextKind::Password || text_.empty()) {
    return text_;
  }
  std::string shown(text_.size(), '*');
  if (reveal_) {
    shown.back() = text_.back();
  }
  return shown;
}

void ConfigMenu::openText(TextKind kind, const std::string &text) {
  show(Page::Text);
  textKind_ = kind;
  text_ = text;
  reveal_ = false;
  layout_ = kind == TextKind::TimeZone ? Layout::Capital : Layout::Small;
  openKey_ = -1;
}

void ConfigMenu::pressKey(const EditorKey &key) {
  reveal_ = false;
  switch (key.kind) {
    case EditorKey::Kind::Group: openKey_ = key.value; break;
    case EditorKey::Kind::Character: {
      const size_t max = textKind_ == TextKind::NetworkName ? Settings::SSID_MAX
                         : textKind_ == TextKind::Password  ? Settings::WIFI_PASSWORD_MAX
                                                            : Settings::TIME_ZONE_MAX;
      if (text_.size() < max) {
        text_ += static_cast<char>(key.value);
        reveal_ = true;
      }
      openKey_ = -1;
      break;
    }
    case EditorKey::Kind::Delete:
      if (!text_.empty()) {
        text_.pop_back();
      }
      break;
    case EditorKey::Kind::Layout: layout_ = static_cast<Layout>(key.value); break;
    case EditorKey::Kind::Back: openKey_ = -1; break;
  }
}

// Whether a network of this name can be added. If not, says why.
bool ConfigMenu::acceptName(const std::string &ssid) {
  if (const char *wrong = Settings::ssidProblem(ssid)) {
    problem_ = std::string("Name ") + wrong;
    return false;
  }
  for (const Settings::KnownNetwork &n : known_) {
    if (!n.fromFile && n.ssid == ssid) {
      return true;  // replaces its password
    }
  }
  if (addedNetworks() >= Settings::MAX_ADDED_NETWORKS) {
    problem_ = "5 are added, forget one first";
    return false;
  }
  return true;
}

void ConfigMenu::startTest() {
  show(Page::Join);
  text_.clear();
  joinState_ = JoinState::Running;
  joinReason_.clear();
  request_.kind = Request::Kind::TestNetwork;
  request_.network = network_;
}

void ConfigMenu::saveText() {
  reveal_ = false;
  switch (textKind_) {
    case TextKind::NetworkName:
      if (acceptName(text_)) {
        const std::string name = text_;
        openText(TextKind::Password, "");
        network_.ssid = name;
      }
      break;
    case TextKind::Password:
      if (const char *wrong = Settings::wifiPasswordProblem(text_)) {
        problem_ = std::string("Password ") + wrong;
      } else {
        network_.password = text_;
        startTest();
      }
      break;
    case TextKind::TimeZone:
      if (Settings::timeZoneProblem(text_) != nullptr) {
        problem_ = "Not a POSIX time zone";
      } else if (text_ == active_.timeZoneText) {
        show(Page::Group);
      } else {
        ask(Request::Kind::Store);
        request_.group = group_;
        request_.values = active_;
        request_.values.timeZoneText = text_;
      }
      break;
  }
}

void ConfigMenu::setFoundNetworks(const std::vector<FoundNetwork> &found) {
  if (page_ == Page::Found && searching_) {
    searching_ = false;
    found_ = found;
    down_ = false;  // the rows have moved
  }
}

void ConfigMenu::networkTested(bool ok, const std::string &reason) {
  if (page_ != Page::Join || joinState_ != JoinState::Running) {
    return;
  }
  joinState_ = ok ? JoinState::Passed : JoinState::Failed;
  joinReason_ = reason;
  down_ = false;  // the buttons are other ones
  if (ok) {
    network_.password.clear();
  }
}

// Asks for something that the caller answers.
void ConfigMenu::ask(Request::Kind kind) {
  request_ = Request();
  request_.kind = kind;
  waiting_ = true;
}

bool ConfigMenu::hit(const Button &b, int16_t x, int16_t y) const {
  return b.action != Action::None && x >= b.x && x < b.x + b.width && y >= b.y && y < b.y + b.height;
}

// The editor's value after one step, or the same value where it has to stop.
int16_t ConfigMenu::stepped(Action action) const {
  const bool up = action == Action::Plus;
  int next = value_ + (up ? 1 : -1);
  int max = Settings::IDLE_OFF_HOURS_MAX;
  switch (edited_) {
    case Item::HighReminder:
    case Item::LowReminder:
      next = nextMultiple(value_, REMINDER_STEP, up);
      max = Settings::REMINDER_MINUTES_MAX;
      break;
    case Item::NightStart:
    case Item::NightEnd: {
      const int other = edited_ == Item::NightStart ? active_.nightEndMinute : active_.nightStartMinute;
      next = value_;
      do {
        next = (nextMultiple(next, NIGHT_STEP, up) + MINUTES_PER_DAY) % MINUTES_PER_DAY;
      } while (next == other);
      return static_cast<int16_t>(next);
    }
    case Item::IdleOff: break;
    default: {  // a threshold; settings with choices are not stepped
      Settings::Adjustable s = active_;
      setValue(s, edited_, static_cast<int16_t>(next));
      return Settings::validThresholds(s.thresholds, active_.unit) ? static_cast<int16_t>(next) : value_;
    }
  }
  return next >= 0 && next <= max ? static_cast<int16_t>(next) : value_;
}

void ConfigMenu::press(uint32_t nowMillis, int16_t x, int16_t y, bool twoFingers) {
  if (!isOpen()) {
    return;
  }
  lastTouchMs_ = nowMillis;
  if (!down_) {
    down_ = true;
    failed_ = false;
    problem_.clear();
    pressed_ = Button();
    for (const Button &b : buttons()) {
      if (hit(b, x, y)) {
        pressed_ = b;
      }
    }
    repeated_ = false;
    canRepeat_ = isStep(pressed_.action);
    nextRepeatMs_ = nowMillis + REPEAT_DELAY_MS;
  }
  onPressed_ = hit(pressed_, x, y);
  if (!onPressed_ || twoFingers) {
    canRepeat_ = false;
  }
  if (canRepeat_ && static_cast<int32_t>(nowMillis - nextRepeatMs_) >= 0) {
    value_ = stepped(pressed_.action);
    repeated_ = true;
    nextRepeatMs_ += REPEAT_MS;
    // After a stall, go on at the normal rate instead of catching up in a burst.
    if (static_cast<int32_t>(nowMillis - nextRepeatMs_) >= 0) {
      nextRepeatMs_ = nowMillis + REPEAT_MS;
    }
  }
}

void ConfigMenu::release(uint32_t nowMillis, bool tap) {
  if (!isOpen() || !down_) {
    return;
  }
  lastTouchMs_ = nowMillis;
  down_ = false;
  if (tap && onPressed_ && !repeated_ && !waiting_) {
    act(pressed_);
  }
}

void ConfigMenu::act(const Button &b) {
  switch (b.action) {
    case Action::None: break;
    case Action::OpenGroup:
      group_ = b.group;
      show(Page::Group);
      break;
    case Action::Edit:
      edited_ = b.item;
      value_ = valueOf(active_, edited_);
      show(choices(edited_).empty() ? Page::Editor : Page::Choices);
      break;
    case Action::Choose:
      if (b.item == Item::TimeZone && b.choice == OTHER_TIME_ZONE) {
        openText(TextKind::TimeZone, active_.timeZoneText);
        break;
      }
      value_ = b.choice;
      save();
      break;
    case Action::More: part_ = (part_ + 1) * LIST_ROWS < rows().size() ? part_ + 1 : 0; break;
    case Action::OpenWifi: show(Page::Wifi); break;
    case Action::OpenNetwork:
      if (static_cast<size_t>(b.choice) < known_.size()) {
        show(Page::Network);
        network_.ssid = known_[b.choice].ssid;
        networkFromFile_ = known_[b.choice].fromFile;
      }
      break;
    case Action::AddNetwork:
      show(Page::Found);
      found_.clear();
      searching_ = true;
      request_.kind = Request::Kind::FindNetworks;
      break;
    case Action::PickNetwork:
      if (static_cast<size_t>(b.choice) < found_.size() && acceptName(found_[b.choice].ssid)) {
        const FoundNetwork picked = found_[b.choice];
        openText(TextKind::Password, "");
        network_.ssid = picked.ssid;
        if (picked.open) {
          startTest();
        }
      }
      break;
    case Action::OtherNetwork: openText(TextKind::NetworkName, ""); break;
    case Action::Forget:
      ask(Request::Kind::ForgetNetwork);
      request_.network.ssid = network_.ssid;
      break;
    case Action::Key: {
      const std::vector<EditorKey> all = keys();
      if (static_cast<size_t>(b.choice) < all.size()) {
        pressKey(all[b.choice]);
      }
      break;
    }
    case Action::Minus:
    case Action::Plus: value_ = stepped(b.action); break;
    case Action::Back:
    case Action::Cancel:
      if (page_ == Page::Text) {
        show(textKind_ == TextKind::TimeZone ? Page::Choices : Page::Found);
      } else {
        show(parentOf(page_));
      }
      break;
    case Action::Save:
      if (page_ == Page::Text) {
        saveText();
      } else if (page_ == Page::Join) {
        ask(Request::Kind::SaveNetwork);
        request_.network = network_;
      } else {
        save();
      }
      break;
    case Action::Reset:
      if (page_ == Page::Top) {
        show(Page::ConfirmReset);
      } else {
        ask(Request::Kind::Clear);
      }
      break;
    case Action::Close: {
      const bool setup = page_ == Page::PhoneSetup;
      show(Page::Closed);
      if (setup) {
        request_.kind = Request::Kind::StopSetup;
      }
      break;
    }
    case Action::OpenSetup:
      show(Page::PhoneSetup);
      request_.kind = Request::Kind::StartSetup;
      break;
  }
}

void ConfigMenu::save() {
  if (value_ == valueOf(active_, edited_)) {
    show(parentOf(page_));
    return;
  }
  ask(Request::Kind::Store);
  request_.group = group_;
  request_.values = active_;
  setValue(request_.values, edited_, value_);
}

void ConfigMenu::poll(uint32_t nowMillis) {
  if (page_ == Page::PhoneSetup) {
    return;  // setup has its own time limit
  }
  if (isOpen() && nowMillis - lastTouchMs_ >= TIMEOUT_MS) {
    show(Page::Closed);
  }
}

ConfigMenu::Request ConfigMenu::takeRequest() {
  const Request request = request_;
  request_ = Request();
  return request;
}

void ConfigMenu::setActive(const Settings::Adjustable &active) {
  active_ = active;
  if (waiting_) {
    show(parentOf(page_));
  }
}

void ConfigMenu::requestDone() {
  if (waiting_) {
    show(parentOf(page_));
  }
}

void ConfigMenu::requestFailed() {
  if (waiting_) {
    waiting_ = false;
    failed_ = true;
  }
}
