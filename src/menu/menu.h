#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../glucose/glucose.h"
#include "../settings/settings.h"

// The on-device configuration menu: its pages, what each touch does and when it closes. The display draws it, and the
// main loop stores what it reports. Builds on the host.
class ConfigMenu {
 public:
  enum class Page { Closed, List, Editor, ConfirmReset };

  // In the order of the list, highest first.
  enum class Threshold { VeryHigh, High, Low, VeryLow };
  static constexpr Threshold THRESHOLDS[] = {Threshold::VeryHigh, Threshold::High, Threshold::Low, Threshold::VeryLow};

  enum class Action { None, Edit, Minus, Plus, Cancel, Save, Reset, Close };

  // A list row or button, where it is drawn at no drift offset.
  struct Button {
    Action action = Action::None;
    Threshold threshold = Threshold::VeryHigh;  // for Edit
    int16_t x = 0;
    int16_t y = 0;
    int16_t width = 0;
    int16_t height = 0;
  };

  // What the owner asked for. The caller answers with setThresholds() or requestFailed().
  struct Request {
    enum class Kind { None, Store, Clear };
    Kind kind = Kind::None;
    Settings::Thresholds thresholds{};  // for Store
  };

  static constexpr uint32_t TIMEOUT_MS = 60 * 1000;
  static constexpr uint32_t REPEAT_DELAY_MS = 500;
  static constexpr uint32_t REPEAT_MS = 100;

  static const char *name(Threshold threshold);
  static int16_t valueOf(const Settings::Thresholds &thresholds, Threshold threshold);

  // `active` are the thresholds in effect, `file` those of the settings file.
  void begin(GlucoseUnit unit, const Settings::Thresholds &active, const Settings::Thresholds &file);

  void open(uint32_t nowMillis);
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
  // The thresholds now in effect. Returns to the list when that answers a request.
  void setThresholds(const Settings::Thresholds &active);
  void requestFailed();
  // The last request of this page failed.
  bool failed() const { return failed_; }

  const Settings::Thresholds &active() const { return active_; }
  const Settings::Thresholds &fileThresholds() const { return file_; }

  // The editor's threshold and its value, which may be unsaved.
  Threshold edited() const { return edited_; }
  int16_t editedValue() const { return value_; }
  // Whether `Minus` or `Plus` can still change the value.
  bool canStep(Action action) const;

  std::vector<Button> buttons() const;

 private:
  bool hit(const Button &button, int16_t x, int16_t y) const;
  void show(Page page);
  void step(Action action);
  void act(const Button &button);

  GlucoseUnit unit_ = GlucoseUnit::MgDl;
  Settings::Thresholds active_ = Settings::defaultThresholds(GlucoseUnit::MgDl);
  Settings::Thresholds file_ = active_;
  Page page_ = Page::Closed;
  Threshold edited_ = Threshold::VeryHigh;
  int16_t value_ = 0;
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
