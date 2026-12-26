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
constexpr int16_t STEP_TOP = 200;
constexpr int16_t STEP_HEIGHT = 120;
constexpr int16_t BOTTOM_TOP = 364;
constexpr int16_t BOTTOM_HEIGHT = 72;

int16_t &valueRef(Settings::Thresholds &t, ConfigMenu::Threshold threshold) {
  switch (threshold) {
    case ConfigMenu::Threshold::VeryHigh: return t.veryHigh;
    case ConfigMenu::Threshold::High: return t.high;
    case ConfigMenu::Threshold::Low: return t.low;
    case ConfigMenu::Threshold::VeryLow: break;
  }
  return t.urgentLow;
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

}  // namespace

constexpr ConfigMenu::Threshold ConfigMenu::THRESHOLDS[];

const char *ConfigMenu::name(Threshold threshold) {
  switch (threshold) {
    case Threshold::VeryHigh: return "Very high";
    case Threshold::High: return "High";
    case Threshold::Low: return "Low";
    case Threshold::VeryLow: break;
  }
  return "Very low";
}

int16_t ConfigMenu::valueOf(const Settings::Thresholds &thresholds, Threshold threshold) {
  Settings::Thresholds copy = thresholds;
  return valueRef(copy, threshold);
}

void ConfigMenu::begin(GlucoseUnit unit, const Settings::Thresholds &active, const Settings::Thresholds &file) {
  *this = ConfigMenu();
  unit_ = unit;
  active_ = active;
  file_ = file;
}

void ConfigMenu::open(uint32_t nowMillis) {
  lastTouchMs_ = nowMillis;
  show(Page::List);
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
  switch (page_) {
    case Page::Closed: break;
    case Page::List: {
      int16_t y = ROW_TOP;
      for (Threshold threshold : THRESHOLDS) {
        Button row = button(Action::Edit, SIDE, y, FULL_WIDTH, ROW_HEIGHT);
        row.threshold = threshold;
        all.push_back(row);
        y += ROW_STEP;
      }
      bottom(Action::Reset, Action::Close);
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

bool ConfigMenu::hit(const Button &b, int16_t x, int16_t y) const {
  return b.action != Action::None && x >= b.x && x < b.x + b.width && y >= b.y && y < b.y + b.height;
}

bool ConfigMenu::canStep(Action action) const {
  Settings::Thresholds t = active_;
  valueRef(t, edited_) = static_cast<int16_t>(value_ + (action == Action::Plus ? 1 : -1));
  return Settings::validThresholds(t, unit_);
}

void ConfigMenu::step(Action action) {
  if (canStep(action)) {
    value_ = static_cast<int16_t>(value_ + (action == Action::Plus ? 1 : -1));
  }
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
    step(pressed_.action);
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
    case Action::Edit:
      show(Page::Editor);
      edited_ = b.threshold;
      value_ = valueOf(active_, edited_);
      break;
    case Action::Minus:
    case Action::Plus: step(b.action); break;
    case Action::Cancel: show(Page::List); break;
    case Action::Save:
      if (value_ == valueOf(active_, edited_)) {
        show(Page::List);
        break;
      }
      request_.kind = Request::Kind::Store;
      request_.thresholds = active_;
      valueRef(request_.thresholds, edited_) = value_;
      waiting_ = true;
      break;
    case Action::Reset:
      if (page_ == Page::List) {
        show(Page::ConfirmReset);
      } else {
        request_.kind = Request::Kind::Clear;
        waiting_ = true;
      }
      break;
    case Action::Close: show(Page::Closed); break;
  }
}

void ConfigMenu::poll(uint32_t nowMillis) {
  if (isOpen() && nowMillis - lastTouchMs_ >= TIMEOUT_MS) {
    show(Page::Closed);
  }
}

ConfigMenu::Request ConfigMenu::takeRequest() {
  const Request request = request_;
  request_ = Request();
  return request;
}

void ConfigMenu::setThresholds(const Settings::Thresholds &active) {
  active_ = active;
  if (waiting_) {
    show(Page::List);
  }
}

void ConfigMenu::requestFailed() {
  if (waiting_) {
    waiting_ = false;
    failed_ = true;
  }
}
