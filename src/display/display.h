#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../glucose/glucose.h"
#include "../menu/menu.h"
#include "../settings/settings.h"

enum class GlucoseBand { UrgentLow, Low, InRange, High, VeryHigh };

// Display logic without display or touch code, so it builds on the host.
namespace display {

constexpr int64_t STALE_AFTER_MS = 15LL * 60 * 1000;
constexpr uint8_t BRIGHTNESS_LEVELS[] = {255, 128, 32, 0};  // high, medium, low, off
constexpr size_t BRIGHTNESS_COUNT = sizeof(BRIGHTNESS_LEVELS);

// The value as drawn: whole mg/dL, or tenths of mmol/L, the same scale as @Settings thresholds.
int16_t valueInUnit(const GlucoseReading &reading, GlucoseUnit unit);

// A value equal to a threshold falls in the band nearer to in range.
GlucoseBand bandFor(int16_t value, const Settings::Thresholds &thresholds);

// `123` for mg/dL, `6,8` for mmol/L. Never a unit label.
std::string formatValue(int16_t value, GlucoseUnit unit);

// The value of a setting as the menu shows it, for example `180`, `Off`, `120 min`, `22:00` or `Auto`. The number and
// its unit are apart, because the editor draws them in different sizes.
struct MenuValue {
  std::string value;
  std::string unit;  // `min`, `h` or empty
};
// `unit` is that of a threshold.
MenuValue menuValue(ConfigMenu::Item item, int16_t value, GlucoseUnit unit);

// A network name as the fonts can show it: every character outside printable ASCII becomes one `?`.
std::string printableName(const std::string &ssid);

// `just now`, `3 min ago`, `2 h 5 min ago`.
std::string formatAge(int64_t ageMs);

bool isStale(int64_t ageMs);

// `07:05`: the local time at `nowMs` (Unix epoch milliseconds) for an offset east of UTC, in 24-hour format.
std::string formatClock(int64_t nowMs, int16_t offsetMinutes);

// The local offset in minutes east of UTC: the time zone from the settings when given, otherwise the offset of the
// newest reading in `history` that has one. False until the device's clock is set and while no offset is known.
bool localOffsetMinutes(bool clockSet, int64_t nowMs, const TimeZone *zone, const GlucoseHistory &history,
                        int16_t &offsetMinutes);

// What the clock shows: `--:--` until the device's clock is set and while no local offset is known. The time zone
// from the settings, when given, wins over the offset of the newest reading in `history` that has one.
std::string clockText(bool clockSet, int64_t nowMs, const TimeZone *zone, const GlucoseHistory &history);

size_t brightnessStart(Settings::Brightness brightness);

// The index of `off` in BRIGHTNESS_LEVELS.
constexpr size_t BRIGHTNESS_OFF = BRIGHTNESS_COUNT - 1;

// Night is from `nightStart` up to `nightEnd`, in minutes after local midnight, crossing midnight when the start is
// later.
bool isNight(uint16_t minuteOfDay, uint16_t nightStart, uint16_t nightEnd);

enum class DayPart { Unknown, Day, Night };

// Day or night at `nowMs` in the clock's local time; Unknown while the clock shows `--:--`.
DayPart dayPart(bool clockSet, int64_t nowMs, const TimeZone *zone, const GlucoseHistory &history, uint16_t nightStart,
                uint16_t nightEnd);

// Turns the display off after a number of daytime hours without a touch, and back on at its earlier level when it is
// touched or when it is night. Time is measured with `millis()` differences, so a wrap does not disturb it.
class IdleTimer {
 public:
  // `hours` of 0 never turns the display off.
  void begin(uint8_t hours, uint32_t nowMillis);

  // Changes the timeout and starts the count again.
  void setHours(uint8_t hours);

  // Call regularly with the current part of the day. The time since the last call counts as that part. Returns the
  // brightness index to use, which differs from `brightness` when the timer turns the display off or on.
  size_t update(uint32_t nowMillis, DayPart part, size_t brightness);

  // Call for every touch: starts the count again. True when the timer had turned the display off; `brightness` is
  // then the level to bring back, and the touch should change nothing else.
  bool touched(uint32_t nowMillis, size_t &brightness);

  bool isOff() const { return off_; }

 private:
  uint32_t limitMs_ = 0;
  uint32_t daytimeMs_ = 0;  // daytime since the last touch, at most limitMs_
  uint32_t lastMillis_ = 0;
  bool off_ = false;
  size_t restore_ = 0;
};

// `35 min`, `2 h`, `2 h 5 min`.
std::string formatDuration(int64_t durationMs);

// The sound that is due for a reminder.
enum class ReminderSound { None, Low, High };

// Reminds of a value that stays above `high` or below `low`. The time out of range comes from the readings themselves,
// so it is known right after a restart and does not include time without readings.
class Reminder {
 public:
  static constexpr int HIGH_SNOOZE_MINUTES = 30;
  static constexpr int LOW_SNOOZE_MINUTES = 10;
  static constexpr int64_t SOUND_REPEAT_MS = 60 * 1000;

  void begin(const Settings &settings);

  // Judges the readings by new thresholds, in their unit, from the next update on. The time out of range is worked out again from the
  // history; a snooze or ignore stays in force.
  void setThresholds(const Settings::Thresholds &thresholds, GlucoseUnit unit);

  // Applies new limits, in minutes, and the switch for all reminders. A shown reminder and its sound are judged again by
  // the next update; a snooze or ignore stays in force.
  void setLimits(bool on, uint16_t highMinutes, uint16_t lowMinutes);

  // Call with every screen update. The reminder to show, for example `High for 2 h`, or empty.
  std::string update(bool clockSet, int64_t nowMs, const GlucoseHistory &history);

  // Answers to the shown reminder. Both hide it: snooze() for the snooze time of its side, ignore() until a reading is
  // no longer on that side. A drop to urgent low ends both.
  void snooze(int64_t nowMs);
  void ignore();

  // The snooze time of the shown reminder, in minutes.
  int snoozeMinutes() const { return side_ == Side::High ? HIGH_SNOOZE_MINUTES : LOW_SNOOZE_MINUTES; }

  // Whether update() last returned a reminder that is not answered since.
  bool isShown() const { return shown_; }

  // The sound due since the last call: when a reminder appears, then every SOUND_REPEAT_MS while it is shown.
  ReminderSound takeSound();

 private:
  enum class Side { None, High, Low };
  enum class Answer { None, Snoozed, Ignored };

  Side sideOf(const GlucoseReading &reading) const;
  bool isUrgent(const GlucoseReading &reading) const;
  void answer(Answer answer);
  void endOutdatedAnswer(const GlucoseHistory &history);
  int64_t limitMs(Side side) const { return side == Side::High ? highLimitMs_ : lowLimitMs_; }

  GlucoseUnit unit_ = GlucoseUnit::MgDl;
  Settings::Thresholds thresholds_ = Settings::defaultThresholds(GlucoseUnit::MgDl);
  int64_t highLimitMs_ = 0;  // 0 never reminds
  int64_t lowLimitMs_ = 0;
  bool shown_ = false;
  Side side_ = Side::None;  // the run of out-of-range readings seen by the last update
  int64_t startMs_ = 0;     // its first reading, which may have left the history since
  int64_t lastMs_ = 0;      // its newest reading
  bool urgent_ = false;     // which is urgent low
  Answer answer_ = Answer::None;
  Side answeredSide_ = Side::None;
  int64_t answerCheckedMs_ = 0;  // the newest reading the answer is known to hold for
  bool answerUrgent_ = false;    // whether that reading is urgent low
  int64_t snoozedUntilMs_ = 0;
  int64_t nextSoundMs_ = 0;
  ReminderSound sound_ = ReminderSound::None;
};

// The next step of the cycle high, medium, low, off; after off it starts again at high.
size_t nextBrightness(size_t index);

// The graph's time windows, shortest first. Swipes step through them and stop at both ends.
constexpr uint8_t GRAPH_HOURS[] = {1, 3, 6};
constexpr size_t GRAPH_WINDOW_COUNT = sizeof(GRAPH_HOURS);
constexpr size_t GRAPH_WINDOW_START = 1;  // 3 hours after every startup

int64_t graphWindowMs(size_t window);

// `1H`, `3H` or `6H`.
std::string graphWindowLabel(size_t window);

// Radius of a reading's dot: smaller in longer windows, where the dots are closer together.
int16_t graphDotRadius(size_t window);

// The panel in pixels, as the picture is laid out at rotation 0.
constexpr int16_t PANEL_WIDTH = 368;
constexpr int16_t PANEL_HEIGHT = 448;

struct Point {
  int16_t x = 0;
  int16_t y = 0;
};

// A touch point as the driver reports it, in the coordinates of the picture as the viewer sees it: turned by 180°
// together with an upside-down picture.
Point turnTouch(int16_t x, int16_t y, bool upsideDown);

// Where a finger was aimed, for a touch point as the viewer sees it. Measured on the board with 30 taps on targets, half
// of them upside down (2026-12-27): touches are reported too far from the middle of the screen, and a bit too low and to
// the right. That is the same in both rotations.
Point aimedPoint(Point touched);

// A touch, judged when the finger lifts.
enum class Touch { Tap, SwipeLeft, SwipeRight, TwoFingers };

// The CST820 keeps a second finger's coordinates in these registers. It counts one touch point all the same.
constexpr uint8_t SECOND_FINGER_REG = 0x09;
constexpr size_t SECOND_FINGER_BYTES = 4;

// Whether these registers hold a second finger: without one they are all 0xFF.
bool hasSecondFinger(const uint8_t (&registers)[SECOND_FINGER_BYTES]);

// A swipe moved at least this far horizontally, and further horizontally than vertically.
constexpr int16_t SWIPE_MIN_PX = 60;

// Classifies a touch from where it started and where it was last seen before the finger lifted. `twoFingers` is
// whether a second finger was seen at least once during it.
Touch classifyTouch(int16_t startX, int16_t startY, int16_t endX, int16_t endY, bool twoFingers = false);

struct TouchOutcome {
  size_t brightness;
  size_t window;
};

// While the display is off, any touch turns it on at high and changes nothing else. Otherwise a tap steps the
// brightness, a swipe left steps to the next longer window and a swipe right to the next shorter one. Two fingers
// change neither.
TouchOutcome applyTouch(Touch touch, size_t brightness, size_t window);

// The vertical range of the graph, in the unit as drawn: whole mg/dL or tenths of mmol/L.
struct GraphScale {
  int16_t bottom = 0;
  int16_t top = 0;
};

// The lowest value Dexcom reports.
constexpr int16_t DEXCOM_MIN_MGDL = 40;

// The fixed vertical scale, whatever the readings are: from the lowest value Dexcom reports up to the `very_high`
// threshold, which is already in `unit`.
GraphScale graphScale(GlucoseUnit unit, const Settings::Thresholds &thresholds);

// Horizontal position of a reading in a graph `width` pixels wide showing the last `windowMs`: 0 is the start of the
// window, `width - 1` is now. Returns false for a reading outside the window. A reading slightly in the future is
// placed at now.
bool graphX(int64_t timestampMs, int64_t nowMs, int64_t windowMs, int16_t width, int16_t &x);

// Vertical position of a value in a graph `height` pixels high: 0 is the top of the scale, `height - 1` the bottom.
// Values outside the scale are clamped to its edges.
int16_t graphY(int16_t value, const GraphScale &scale, int16_t height);

// Burn-in protection: every screen drifts within ±DRIFT_MAX px and the glucose screen's halves swap every hour.
constexpr int8_t DRIFT_MAX = 4;

struct Offset {
  int8_t dx = 0;
  int8_t dy = 0;
};

inline bool operator==(const Offset &a, const Offset &b) { return a.dx == b.dx && a.dy == b.dy; }
inline bool operator!=(const Offset &a, const Offset &b) { return !(a == b); }

// The drift offset for a minute of uptime. A back-and-forth path through every offset of the ±DRIFT_MAX grid,
// starting at no offset; each minute changes one axis by 1 px.
Offset driftOffset(uint32_t minute);

// True when the graph half is on top for a minute of uptime: the value half is on top for the first hour, then they
// alternate every hour.
bool graphOnTop(uint32_t minute);

// The buttons that answer a reminder. They take the graph's place, side by side in the middle of the graph half.
enum class ReminderButton { None, Snooze, Ignore };

struct Rect {
  int16_t x;
  int16_t y;
  int16_t width;
  int16_t height;
};

// Where a button is drawn at no drift offset. `button` is not None.
Rect reminderButtonRect(ReminderButton button, bool graphOnTop);

// The button a touch pressed: it starts and ends on the same one. The buttons are drawn at the drift `offset`.
ReminderButton reminderButtonAt(Point start, Point end, bool graphOnTop, Offset offset);

// Blinks the no-entry sign: shown for BLINK_MS, then hidden for BLINK_MS. Wrap-safe for `millis()`.
constexpr uint32_t BLINK_MS = 1000;

class Blink {
 public:
  // Call regularly. True when the sign is visible at `nowMillis`; never while not `active`. Starts visible each time it
  // becomes active.
  bool update(uint32_t nowMillis, bool active);

 private:
  bool active_ = false;
  bool visible_ = false;
  uint32_t phaseStartMs_ = 0;
};

// The skin `christmas`: snowflakes that fall over the picture, as the viewer sees it. They are not part of the layout
// and do not drift with it.
constexpr uint32_t SNOW_STEP_MS = 200;
constexpr size_t SNOWFLAKE_COUNT = 8;
constexpr int16_t SNOWFLAKE_RADIUS_MAX = 10;
// Around the value and the trend, flakes nearer than SNOW_CLEAR_PX are not drawn, and fade over the next SNOW_FADE_PX.
constexpr int16_t SNOW_CLEAR_PX = 4;
constexpr int16_t SNOW_FADE_PX = 24;

struct Snowflake {
  int16_t x;  // of its middle
  int16_t y;
  int16_t radius;
};

// Where a flake is after a number of steps. `index` is below SNOWFLAKE_COUNT.
Snowflake snowflakeAt(size_t index, uint32_t step);

// How much of the pixel (dx, dy) from the middle of a flake is covered by its shape, a star with six arms: 0 to 255.
uint8_t snowflakeCoverage(int16_t dx, int16_t dy, int16_t radius);

// How strongly a flake is drawn, 0 to 255, next to an area to keep clear. An area without a width keeps nothing clear.
uint8_t snowflakeOpacity(const Snowflake &flake, const Rect &keepClear);

// An RGB565 colour with another one over it, at an opacity of 0 to 255.
uint16_t blend(uint16_t under, uint16_t over, uint8_t opacity);

}  // namespace display

// Everything the glucose screen shows. The main loop fills it from the other modules.
struct GlucoseScreenState {
  bool clockSet = false;
  int64_t nowMs = 0;  // Unix epoch milliseconds, valid when clockSet
  bool hasReading = false;
  GlucoseReading reading;
  GlucoseHistory history;  // recent readings for the graph, newest last
  bool noNewerReading = false;  // the last attempt worked, but brought nothing newer than `reading`
  bool attemptFailed = false;   // the last attempt to read failed
  std::string problem;        // a connection problem with its reason, or empty
  bool problemIsFatal = false;  // the problem needs the owner to act, for example a rejected login
};

namespace display {

// True when the no-entry sign takes the place of the trend arrow: there is a current value, but the last attempt to
// read brought no new reading.
bool showsNoEntry(const GlucoseScreenState &state);

}  // namespace display

enum class StatusTone { Normal, Muted, Accent, Warning, Error, Notice };

struct StatusLine {
  std::string text;
  StatusTone tone = StatusTone::Normal;
};

// What the setup page of the menu shows about web setup.
struct WebSetupView {
  // Joins the access point; with it, `name`, `password` and `address` are shown. Without it, `title` and `message`.
  std::string qrText;
  std::string name;
  std::string password;
  std::string address;
  std::string title;
  std::string message;
  StatusTone tone = StatusTone::Normal;  // of the title
};

#ifdef ARDUINO

class Arduino_Canvas;
class Arduino_CO5300;

// Draws the glucose screen and status screens. A tap answers a reminder or steps the brightness, and a swipe
// switches the graph window. The display turns off after daytime hours without a touch.
class GlucoseScreen {
 public:
  // Starts the panel, the PSRAM frame buffer and touch. Wire must already run on the touch I2C pins.
  bool begin();

  // Unit, time zone and the adjustable settings, which `settings` has as they are in effect. `file` are those of the
  // settings file, to which the menu's reset goes back.
  void applySettings(const Settings &settings, const Settings::Adjustable &file);

  // What the owner asked for in the menu since the last call. See ConfigMenu::Request for the answers.
  ConfigMenu::Request takeMenuRequest() { return menu_.takeRequest(); }
  // Applies changed settings at once. The rotation is set with setRotation().
  void setAdjustable(const Settings::Adjustable &values);
  void menuRequestDone();
  void menuRequestFailed();

  // The networks in use, for the menu. After applySettings().
  void setKnownNetworks(const std::vector<Settings::KnownNetwork> &known) { menu_.setKnownNetworks(known); }
  // The results of a search and of a test that the menu asked for.
  void setFoundNetworks(const std::vector<ConfigMenu::FoundNetwork> &found);
  void networkTested(bool ok, const std::string &reason);
  // Whether the menu still waits for one of them.
  bool menuUsesRadio() const { return menu_.usesRadio(); }
  // The state of web setup, for the menu's setup page. Opens the menu at that page when `open` is set.
  void showWebSetup(const WebSetupView &view, bool open = false);
  // Setup has ended by itself.
  void endWebSetup();

  void showStatus(const std::string &title, StatusTone titleTone, const std::vector<StatusLine> &lines);
  void showReading(const GlucoseScreenState &state);

  // Call from the main loop: drifts the picture, blinks the no-entry sign, moves the snowflakes, runs the idle timeout and handles taps and
  // swipes.
  void poll();

  // Shows every screen upright or turned by 180°. The screen on the panel turns at once; nothing else changes.
  void setRotation(bool upsideDown);

  // The sound due for a reminder since the last call. The caller plays it.
  display::ReminderSound takeReminderSound() { return reminder_.takeSound(); }

 private:
  void present(const std::string &key);
  bool snows() const;
  void flushFrame();
  void updateClock();
  void shiftFrame(int dx, int dy);
  void turnFrame();
  std::vector<std::string> limitedLines(const std::string &text, const uint8_t *font, size_t maxLines);
  int16_t drawWrapped(const std::string &text, const uint8_t *font, int16_t lineHeight, int16_t y, uint16_t color);
  void drawCentered(const std::string &text, const uint8_t *font, int16_t baseline, uint16_t color);
  void drawTrend(GlucoseTrend trend, int16_t x, int16_t centerY, uint16_t color);
  void drawNoEntry(int16_t x, int16_t centerY);
  void drawReminderButton(display::ReminderButton button, const std::string &label, const std::string &detail,
                          bool graphOnTop);
  void drawGraph(const GlucoseHistory &history, int64_t nowMs, int16_t top, int16_t bottom);
  void handleTouch(display::Touch t);
  void drawMenu();
  void drawWebSetup();
  void drawMenuHead(const std::vector<ConfigMenu::Group> &changed);
  void drawJoin();
  void setZone(const std::string &text);
  // The text cut to a width, with `...` for what is missing at its end, or without its start when `keepEnd` is set.
  std::string fitted(const std::string &text, const uint8_t *font, int16_t width, bool keepEnd = false);
  void showMenuOrReading();
  int16_t graphRowFor(int16_t value, const display::GraphScale &scale, int16_t top, int16_t bottom);
  // The width of the drawn pixels. `left`, when given, is how far they start right of the cursor.
  int16_t textWidth(const std::string &text, const uint8_t *font, int16_t *left = nullptr);
  void setBrightnessIndex(size_t index);

  Arduino_CO5300 *panel_ = nullptr;
  Arduino_Canvas *canvas_ = nullptr;
  bool ready_ = false;
  bool touchReady_ = false;
  bool wasPressed_ = false;
  bool twoFingers_ = false;  // a second finger was seen during the current touch
  ConfigMenu menu_;
  WebSetupView webSetup_;
  int16_t touchStartX_ = 0;  // where the current touch started
  int16_t touchStartY_ = 0;
  int16_t touchLastX_ = 0;  // where it was last seen
  int16_t touchLastY_ = 0;
  size_t window_ = display::GRAPH_WINDOW_START;
  bool hasState_ = false;
  GlucoseScreenState state_;  // the last glucose screen shown, redrawn when the window changes
  uint32_t lastTouchPollMs_ = 0;
  size_t brightnessIndex_ = 2;  // low
  GlucoseUnit unit_ = GlucoseUnit::MgDl;
  bool hasZone_ = false;  // a `timezone` from the settings
  display::DayPart dayPart_ = display::DayPart::Unknown;  // as of the last glucose screen
  display::IdleTimer idle_;
  display::Reminder reminder_;
  TimeZone zone_;
  Settings::Adjustable adjustable_ = Settings().adjustable();  // in effect
  std::string shownKey_;
  bool shownGraphOnTop_ = false;  // the order of the halves in the last glucose screen drawn
  uint32_t minute_ = 0;  // minutes of uptime, counted so that a `millis()` wrap does not disturb it
  uint32_t minuteStartMs_ = 0;
  display::Offset shownOffset_;  // the drift of the frame, as the viewer sees the picture
  bool upsideDown_ = false;
  display::Blink blink_;
  bool noEntry_ = false;         // the last glucose screen has the no-entry sign, visible or not
  bool noEntryVisible_ = false;  // and the sign is in its visible phase
  display::Rect valueArea_{};    // of the last glucose screen, at no offset: the value and the trend, if any
  uint32_t snowStep_ = 0;
  uint32_t snowStepMs_ = 0;  // when the last step was due
  struct CoveredPixel {
    size_t index;
    uint16_t color;
  };
  std::vector<CoveredPixel> covered_;  // by snowflakes while a frame is sent
};

#endif
