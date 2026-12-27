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
// Lists of five rows, on the top page and the Wi-Fi page.
constexpr int16_t LIST_TOP = 40;
constexpr int16_t LIST_HEIGHT = 60;
constexpr int16_t LIST_BOTTOM_TOP = LIST_TOP + 5 * (LIST_HEIGHT + SIDE);
constexpr size_t LIST_ROWS = 5;
constexpr int16_t STEP_TOP = 200;
constexpr int16_t STEP_HEIGHT = 120;
constexpr int16_t BOTTOM_TOP = 364;
constexpr int16_t BOTTOM_HEIGHT = 72;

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
    case Item::Brightness: s.brightness = static_cast<Settings::Brightness>(value); break;
    case Item::Rotation: s.rotation = static_cast<Settings::Rotation>(value); break;
    case Item::NightStart: s.nightStartMinute = static_cast<uint16_t>(value); break;
    case Item::NightEnd: s.nightEndMinute = static_cast<uint16_t>(value); break;
    case Item::IdleOff: s.idleOffHours = static_cast<uint8_t>(value); break;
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

// The page a page returns to.
ConfigMenu::Page parentOf(ConfigMenu::Page page) {
  switch (page) {
    case ConfigMenu::Page::Editor:
    case ConfigMenu::Page::Choices: return ConfigMenu::Page::Group;
    case ConfigMenu::Page::WifiNetwork: return ConfigMenu::Page::Wifi;
    default: return ConfigMenu::Page::Top;
  }
}

}  // namespace

const char *ConfigMenu::name(Group group) {
  switch (group) {
    case Group::Thresholds: return "Thresholds";
    case Group::Reminders: return "Reminders";
    case Group::Display: return "Display";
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
    case Item::Brightness: return "Brightness";
    case Item::Rotation: return "Rotation";
    case Item::NightStart: return "Night from";
    case Item::NightEnd: return "Night until";
    case Item::IdleOff: break;
  }
  return "Off after";
}

std::vector<ConfigMenu::Item> ConfigMenu::items(Group group) {
  switch (group) {
    case Group::Thresholds: return {Item::VeryHigh, Item::High, Item::Low, Item::VeryLow};
    case Group::Reminders: return {Item::RemindersOn, Item::HighReminder, Item::LowReminder};
    case Group::Display: return {Item::Brightness, Item::Rotation};
    case Group::NightIdle: break;
  }
  return {Item::NightStart, Item::NightEnd, Item::IdleOff};
}

std::vector<int16_t> ConfigMenu::choices(Item item) {
  auto number = [](auto value) { return static_cast<int16_t>(value); };
  switch (item) {
    case Item::RemindersOn: return {1, 0};
    case Item::Brightness:
      return {number(Settings::Brightness::High), number(Settings::Brightness::Medium),
              number(Settings::Brightness::Low)};
    case Item::Rotation:
      return {number(Settings::Rotation::Auto), number(Settings::Rotation::Upright),
              number(Settings::Rotation::UpsideDown)};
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
    case Item::Brightness: return static_cast<int16_t>(s.brightness);
    case Item::Rotation: return static_cast<int16_t>(s.rotation);
    case Item::NightStart: return static_cast<int16_t>(s.nightStartMinute);
    case Item::NightEnd: return static_cast<int16_t>(s.nightEndMinute);
    case Item::IdleOff: break;
  }
  return s.idleOffHours;
}

void ConfigMenu::begin(GlucoseUnit unit, const Settings::Adjustable &active, const Settings::Adjustable &file) {
  *this = ConfigMenu();
  unit_ = unit;
  active_ = active;
  file_ = file;
}

std::vector<ConfigMenu::Group> ConfigMenu::changedGroups() const {
  std::vector<Group> changed;
  for (Group group : Settings::GROUPS) {
    if (!Settings::sameGroup(group, active_, file_)) {
      changed.push_back(group);
    }
  }
  return changed;
}

bool ConfigMenu::hasAddedNetworks() const {
  for (const Network &network : networks_) {
    if (!network.fromFile) {
      return true;
    }
  }
  return false;
}

void ConfigMenu::open(uint32_t nowMillis) {
  lastTouchMs_ = nowMillis;
  show(Page::Top);
}

void ConfigMenu::openSetup(uint32_t nowMillis) {
  lastTouchMs_ = nowMillis;
  show(Page::WifiSetup);
}

void ConfigMenu::endSetup() {
  if (page_ == Page::WifiSetup) {
    show(Page::Closed);
  }
}

void ConfigMenu::setNetworks(const std::vector<Network> &networks) {
  networks_ = networks;
  firstNetwork_ = 0;
  if (page_ == Page::WifiNetwork) {
    show(Page::Wifi);
  }
}

void ConfigMenu::show(Page page) {
  page_ = page;
  request_ = Request();
  waiting_ = false;
  failed_ = false;
  down_ = false;
}

std::vector<ConfigMenu::Button> ConfigMenu::buttons() const {
  std::vector<Button> all;
  auto bottom = [&](Action left, Action right) {
    all.push_back(button(left, SIDE, BOTTOM_TOP, HALF_WIDTH, BOTTOM_HEIGHT));
    all.push_back(button(right, RIGHT_X, BOTTOM_TOP, HALF_WIDTH, BOTTOM_HEIGHT));
  };
  int16_t listTop = LIST_TOP;
  auto listRow = [&](Action action) -> Button & {
    all.push_back(button(action, SIDE, listTop, FULL_WIDTH, LIST_HEIGHT));
    listTop += LIST_HEIGHT + SIDE;
    return all.back();
  };
  auto listBottom = [&](Action left, Action right) {
    all.push_back(button(left, SIDE, LIST_BOTTOM_TOP, HALF_WIDTH, LIST_HEIGHT));
    all.push_back(button(right, RIGHT_X, LIST_BOTTOM_TOP, HALF_WIDTH, LIST_HEIGHT));
  };
  int16_t rowTop = ROW_TOP;
  auto row = [&](Action action) -> Button & {
    all.push_back(button(action, SIDE, rowTop, FULL_WIDTH, ROW_HEIGHT));
    rowTop += ROW_STEP;
    return all.back();
  };
  switch (page_) {
    case Page::Closed: break;
    case Page::Top:
      for (Group group : Settings::GROUPS) {
        listRow(Action::OpenGroup).group = group;
      }
      listRow(Action::OpenWifi);
      listBottom(Action::Reset, Action::Close);
      break;
    case Page::Wifi: {
      const bool more = networks_.size() > LIST_ROWS;
      const size_t rows = more ? LIST_ROWS - 1 : LIST_ROWS;
      for (size_t i = firstNetwork_; i < networks_.size() && i < firstNetwork_ + rows; ++i) {
        listRow(Action::OpenNetwork).choice = static_cast<int16_t>(i);
      }
      if (more) {
        // Always in the last row, so it can be tapped repeatedly.
        all.push_back(button(Action::More, SIDE, LIST_BOTTOM_TOP - LIST_HEIGHT - SIDE, FULL_WIDTH, LIST_HEIGHT));
      }
      listBottom(Action::Back, Action::Add);
      break;
    }
    case Page::WifiNetwork:
      if (network_.fromFile) {
        all.push_back(button(Action::Back, SIDE, BOTTOM_TOP, FULL_WIDTH, BOTTOM_HEIGHT));
      } else {
        bottom(Action::Cancel, Action::Forget);
      }
      break;
    case Page::WifiSetup:
      all.push_back(button(Action::Close, SIDE, LIST_BOTTOM_TOP, FULL_WIDTH, LIST_HEIGHT));
      break;
    case Page::Group:
      for (Item item : items(group_)) {
        row(Action::Edit).item = item;
      }
      all.push_back(button(Action::Back, SIDE, BOTTOM_TOP, FULL_WIDTH, BOTTOM_HEIGHT));
      break;
    case Page::Choices:
      for (int16_t choice : choices(edited_)) {
        Button &b = row(Action::Choose);
        b.item = edited_;
        b.choice = choice;
      }
      all.push_back(button(Action::Cancel, SIDE, BOTTOM_TOP, FULL_WIDTH, BOTTOM_HEIGHT));
      break;
    case Page::Editor:
      all.push_back(button(Action::Minus, SIDE, STEP_TOP, HALF_WIDTH, STEP_HEIGHT));
      all.push_back(button(Action::Plus, RIGHT_X, STEP_TOP, HALF_WIDTH, STEP_HEIGHT));
      bottom(Action::Cancel, Action::Save);
      break;
    case Page::ConfirmReset: bottom(Action::Cancel, Action::Reset); break;
  }
  return all;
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
      return Settings::validThresholds(s.thresholds, unit_) ? static_cast<int16_t>(next) : value_;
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
      value_ = b.choice;
      save();
      break;
    case Action::Minus:
    case Action::Plus: value_ = stepped(b.action); break;
    case Action::Back:
    case Action::Cancel: show(parentOf(page_)); break;
    case Action::Save: save(); break;
    case Action::Reset:
      if (page_ == Page::Top) {
        show(Page::ConfirmReset);
      } else {
        request_.kind = Request::Kind::Clear;
        waiting_ = true;
      }
      break;
    case Action::Close: {
      const bool setup = page_ == Page::WifiSetup;
      show(Page::Closed);
      if (setup) {
        request_.kind = Request::Kind::StopSetup;
      }
      break;
    }
    case Action::OpenWifi:
      firstNetwork_ = 0;
      show(Page::Wifi);
      break;
    case Action::OpenNetwork:
      network_ = networks_[static_cast<size_t>(b.choice)];
      show(Page::WifiNetwork);
      break;
    case Action::More:
      firstNetwork_ += LIST_ROWS - 1;
      if (firstNetwork_ >= networks_.size()) {
        firstNetwork_ = 0;
      }
      break;
    case Action::Add:
      show(Page::WifiSetup);
      request_.kind = Request::Kind::StartSetup;
      break;
    case Action::Forget:
      request_.kind = Request::Kind::Forget;
      request_.ssid = network_.ssid;
      waiting_ = true;
      break;
  }
}

void ConfigMenu::save() {
  if (value_ == valueOf(active_, edited_)) {
    show(parentOf(page_));
    return;
  }
  request_.kind = Request::Kind::Store;
  request_.group = group_;
  request_.values = active_;
  setValue(request_.values, edited_, value_);
  waiting_ = true;
}

void ConfigMenu::poll(uint32_t nowMillis) {
  if (page_ == Page::WifiSetup) {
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

void ConfigMenu::requestFailed() {
  if (waiting_) {
    waiting_ = false;
    failed_ = true;
  }
}
