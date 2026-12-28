#include "display.h"

#include <algorithm>
#include <cmath>

#include <cstdio>

namespace display {

int16_t valueInUnit(const GlucoseReading &reading, GlucoseUnit unit) {
  return unit == GlucoseUnit::MmolL ? reading.mmolTenths() : static_cast<int16_t>(reading.mgdl);
}

GlucoseBand bandFor(int16_t value, const Settings::Thresholds &thresholds) {
  if (value < thresholds.urgentLow) {
    return GlucoseBand::UrgentLow;
  }
  if (value < thresholds.low) {
    return GlucoseBand::Low;
  }
  if (value > thresholds.veryHigh) {
    return GlucoseBand::VeryHigh;
  }
  if (value > thresholds.high) {
    return GlucoseBand::High;
  }
  return GlucoseBand::InRange;
}

std::string formatValue(int16_t value, GlucoseUnit unit) {
  if (unit == GlucoseUnit::MmolL) {
    return std::to_string(value / 10) + "," + std::to_string(value % 10);
  }
  return std::to_string(value);
}

std::string printableName(const std::string &ssid) {
  std::string text;
  for (char c : ssid) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte >= 0x20 && byte < 0x7F) {
      text += c;
    } else if ((byte & 0xC0) != 0x80) {  // not a further byte of a UTF-8 character
      text += '?';
    }
  }
  return text;
}

std::string formatAge(int64_t ageMs) {
  const int64_t minutes = ageMs / 60000;
  if (minutes < 1) {
    return "just now";
  }
  if (minutes < 60) {
    return std::to_string(minutes) + " min ago";
  }
  const int64_t hours = minutes / 60;
  if (hours >= 24) {
    return "more than a day ago";
  }
  return std::to_string(hours) + " h " + std::to_string(minutes % 60) + " min ago";
}

bool isStale(int64_t ageMs) {
  return ageMs > STALE_AFTER_MS;
}

bool showsNoEntry(const GlucoseScreenState &state) {
  return state.clockSet && state.hasReading && !isStale(state.reading.ageMs(state.nowMs)) &&
         (state.noNewerReading || state.attemptFailed);
}

bool Blink::update(uint32_t nowMillis, bool active) {
  if (!active || !active_) {
    active_ = active;
    visible_ = active;
    phaseStartMs_ = nowMillis;
    return visible_;
  }
  while (nowMillis - phaseStartMs_ >= BLINK_MS) {
    phaseStartMs_ += BLINK_MS;
    visible_ = !visible_;
  }
  return visible_;
}

std::string formatClock(int64_t nowMs, int16_t offsetMinutes) {
  const int64_t localMinutes = nowMs / 60000 - (nowMs % 60000 < 0 ? 1 : 0) + offsetMinutes;
  const int64_t minuteOfDay = ((localMinutes % 1440) + 1440) % 1440;
  char text[6];
  std::snprintf(text, sizeof(text), "%02d:%02d", static_cast<int>(minuteOfDay / 60), static_cast<int>(minuteOfDay % 60));
  return text;
}

bool localOffsetMinutes(bool clockSet, int64_t nowMs, const TimeZone *zone, const GlucoseHistory &history,
                        int16_t &offsetMinutes) {
  if (!clockSet) {
    return false;
  }
  if (zone != nullptr) {
    const int64_t nowSec = nowMs / 1000 - (nowMs % 1000 < 0 ? 1 : 0);
    offsetMinutes = zone->offsetMinutesAt(nowSec);
    return true;
  }
  for (size_t i = history.count; i > 0; --i) {
    const GlucoseReading &r = history.readings[i - 1];
    if (r.hasUtcOffset) {
      offsetMinutes = r.utcOffsetMinutes;
      return true;
    }
  }
  return false;
}

std::string clockText(bool clockSet, int64_t nowMs, const TimeZone *zone, const GlucoseHistory &history) {
  int16_t offset;
  if (!localOffsetMinutes(clockSet, nowMs, zone, history, offset)) {
    return "--:--";
  }
  return formatClock(nowMs, offset);
}

bool isNight(uint16_t minuteOfDay, uint16_t nightStart, uint16_t nightEnd) {
  if (nightStart <= nightEnd) {
    return minuteOfDay >= nightStart && minuteOfDay < nightEnd;
  }
  return minuteOfDay >= nightStart || minuteOfDay < nightEnd;
}

DayPart dayPart(bool clockSet, int64_t nowMs, const TimeZone *zone, const GlucoseHistory &history, uint16_t nightStart,
                uint16_t nightEnd) {
  int16_t offset;
  if (!localOffsetMinutes(clockSet, nowMs, zone, history, offset)) {
    return DayPart::Unknown;
  }
  const int64_t localMinutes = nowMs / 60000 - (nowMs % 60000 < 0 ? 1 : 0) + offset;
  const auto minuteOfDay = static_cast<uint16_t>(((localMinutes % 1440) + 1440) % 1440);
  return isNight(minuteOfDay, nightStart, nightEnd) ? DayPart::Night : DayPart::Day;
}

void IdleTimer::begin(uint8_t hours, uint32_t nowMillis) {
  setHours(hours);
  lastMillis_ = nowMillis;
  off_ = false;
}

void IdleTimer::setHours(uint8_t hours) {
  limitMs_ = static_cast<uint32_t>(hours) * 60 * 60 * 1000;
  daytimeMs_ = 0;
}

size_t IdleTimer::update(uint32_t nowMillis, DayPart part, size_t brightness) {
  const uint32_t elapsed = nowMillis - lastMillis_;  // unsigned, so a `millis()` wrap gives the right difference
  lastMillis_ = nowMillis;
  if (off_) {
    if (part != DayPart::Night) {
      return brightness;
    }
    off_ = false;
    daytimeMs_ = 0;
    return restore_;
  }
  if (limitMs_ == 0) {
    return brightness;
  }
  if (part == DayPart::Day) {
    daytimeMs_ = elapsed >= limitMs_ - daytimeMs_ ? limitMs_ : daytimeMs_ + elapsed;
  }
  // Only a display that is on is turned off; one turned off by tapping stays as it is.
  if (daytimeMs_ >= limitMs_ && brightness != BRIGHTNESS_OFF) {
    off_ = true;
    restore_ = brightness;
    return BRIGHTNESS_OFF;
  }
  return brightness;
}

bool IdleTimer::touched(uint32_t nowMillis, size_t &brightness) {
  lastMillis_ = nowMillis;
  daytimeMs_ = 0;
  if (!off_) {
    return false;
  }
  off_ = false;
  brightness = restore_;
  return true;
}

std::string formatDuration(int64_t durationMs) {
  const int64_t minutes = durationMs / 60000;
  const int64_t hours = minutes / 60;
  if (hours == 0) {
    return std::to_string(minutes) + " min";
  }
  const std::string text = std::to_string(hours) + " h";
  return minutes % 60 == 0 ? text : text + " " + std::to_string(minutes % 60) + " min";
}

namespace {

// Whether the value is already moving back toward range.
bool headsDown(GlucoseTrend trend) {
  return trend == GlucoseTrend::FortyFiveDown || trend == GlucoseTrend::SingleDown || trend == GlucoseTrend::DoubleDown;
}

bool headsUp(GlucoseTrend trend) {
  return trend == GlucoseTrend::FortyFiveUp || trend == GlucoseTrend::SingleUp || trend == GlucoseTrend::DoubleUp;
}

}  // namespace

void Reminder::begin(const Settings &settings) {
  *this = Reminder();
  unit_ = settings.unit;
  thresholds_ = settings.thresholds;
  setLimits(settings.remindersOn, settings.highReminderMinutes, settings.lowReminderMinutes);
}

void Reminder::setLimits(bool on, uint16_t highMinutes, uint16_t lowMinutes) {
  highLimitMs_ = on ? highMinutes * 60000LL : 0;
  lowLimitMs_ = on ? lowMinutes * 60000LL : 0;
  shown_ = false;
  sound_ = ReminderSound::None;
}

void Reminder::setThresholds(const Settings::Thresholds &thresholds, GlucoseUnit unit) {
  thresholds_ = thresholds;
  unit_ = unit;
  side_ = Side::None;  // the known start was judged by the old thresholds
}

Reminder::Side Reminder::sideOf(const GlucoseReading &reading) const {
  switch (bandFor(valueInUnit(reading, unit_), thresholds_)) {
    case GlucoseBand::UrgentLow:
    case GlucoseBand::Low: return Side::Low;
    case GlucoseBand::High:
    case GlucoseBand::VeryHigh: return Side::High;
    case GlucoseBand::InRange: return Side::None;
  }
  return Side::None;
}

bool Reminder::isUrgent(const GlucoseReading &reading) const {
  return bandFor(valueInUnit(reading, unit_), thresholds_) == GlucoseBand::UrgentLow;
}

// An answer holds while every reading since is on the same side, without a new drop to urgent low.
void Reminder::endOutdatedAnswer(const GlucoseHistory &history) {
  for (size_t i = 0; i < history.count && answer_ != Answer::None; ++i) {
    const GlucoseReading &r = history.readings[i];
    if (r.timestampMs <= answerCheckedMs_) {
      continue;
    }
    const bool urgent = isUrgent(r);
    if (sideOf(r) != answeredSide_ || (urgent && !answerUrgent_)) {
      answer_ = Answer::None;
    }
    answerCheckedMs_ = r.timestampMs;
    answerUrgent_ = urgent;
  }
}

std::string Reminder::update(bool clockSet, int64_t nowMs, const GlucoseHistory &history) {
  shown_ = false;
  if (!clockSet || history.empty() || isStale(history.newest().ageMs(nowMs))) {
    return "";
  }
  endOutdatedAnswer(history);
  const GlucoseReading &newest = history.newest();
  const Side side = sideOf(newest);
  if (side == Side::None) {
    side_ = Side::None;
    return "";
  }

  // Back through the readings on this side, up to a reading elsewhere or a gap without current readings.
  size_t first = history.count - 1;
  while (first > 0 && sideOf(history.readings[first - 1]) == side &&
         history.readings[first].timestampMs - history.readings[first - 1].timestampMs <= STALE_AFTER_MS) {
    --first;
  }
  int64_t start = history.readings[first].timestampMs;
  // A run that reaches the oldest reading held may have started earlier, when it continues the last known run.
  if (first == 0 && side == side_ && startMs_ < start && start <= lastMs_) {
    start = startMs_;
  }
  side_ = side;
  startMs_ = start;
  lastMs_ = newest.timestampMs;
  urgent_ = isUrgent(newest);

  const int64_t duration = lastMs_ - startMs_;
  const bool high = side == Side::High;
  if (limitMs(side) == 0 || duration < limitMs(side) || (high ? headsDown(newest.trend) : headsUp(newest.trend)) ||
      answer_ == Answer::Ignored || (answer_ == Answer::Snoozed && nowMs < snoozedUntilMs_)) {
    return "";
  }
  shown_ = true;
  if (nowMs >= nextSoundMs_) {
    sound_ = high ? ReminderSound::High : ReminderSound::Low;
    nextSoundMs_ = nowMs + SOUND_REPEAT_MS;
  }
  return (high ? "High for " : "Low for ") + formatDuration(duration);
}

ReminderSound Reminder::takeSound() {
  const ReminderSound due = sound_;
  sound_ = ReminderSound::None;
  return due;
}

void Reminder::answer(Answer answer) {
  shown_ = false;
  sound_ = ReminderSound::None;
  answer_ = answer;
  answeredSide_ = side_;
  answerCheckedMs_ = lastMs_;
  answerUrgent_ = urgent_;
}

void Reminder::snooze(int64_t nowMs) {
  if (shown_) {
    snoozedUntilMs_ = nowMs + snoozeMinutes() * 60000LL;
    answer(Answer::Snoozed);
  }
}

void Reminder::ignore() {
  if (shown_) {
    answer(Answer::Ignored);
  }
}

MenuValue menuValue(ConfigMenu::Item item, int16_t value, GlucoseUnit unit) {
  using Item = ConfigMenu::Item;
  switch (item) {
    case Item::VeryHigh:
    case Item::High:
    case Item::Low:
    case Item::VeryLow: return {formatValue(value, unit), ""};
    case Item::RemindersOn: return {value != 0 ? "On" : "Off", ""};
    case Item::HighReminder:
    case Item::LowReminder: return value == 0 ? MenuValue{"Off", ""} : MenuValue{std::to_string(value), "min"};
    case Item::IdleOff: return value == 0 ? MenuValue{"Off", ""} : MenuValue{std::to_string(value), "h"};
    case Item::NightStart:
    case Item::NightEnd: return {formatClock(value * 60000LL, 0), ""};
    case Item::Brightness:
      switch (static_cast<Settings::Brightness>(value)) {
        case Settings::Brightness::High: return {"High", ""};
        case Settings::Brightness::Medium: return {"Medium", ""};
        case Settings::Brightness::Low: break;
      }
      return {"Low", ""};
    case Item::ReminderVolume:
      switch (static_cast<Settings::ReminderVolume>(value)) {
        case Settings::ReminderVolume::Loud: return {"Loud", ""};
        case Settings::ReminderVolume::Normal: return {"Normal", ""};
        case Settings::ReminderVolume::Quiet: break;
      }
      return {"Quiet", ""};
    case Item::Rotation:
      switch (static_cast<Settings::Rotation>(value)) {
        case Settings::Rotation::Auto: return {"Auto", ""};
        case Settings::Rotation::Upright: return {"0", ""};
        case Settings::Rotation::UpsideDown: break;
      }
      return {"180", ""};
    case Item::Skin: return {static_cast<Settings::Skin>(value) == Settings::Skin::Christmas ? "Christmas" : "None", ""};
    case Item::Unit: return {static_cast<GlucoseUnit>(value) == GlucoseUnit::MmolL ? "mmol/L" : "mg/dL", ""};
    case Item::TimeZone:
      if (value == ConfigMenu::OTHER_TIME_ZONE) {
        return {"Custom", ""};
      }
      return {value == 0 ? "Auto" : TimeZone::common()[static_cast<size_t>(value - 1)].name, ""};
  }
  return {};
}

size_t brightnessStart(Settings::Brightness brightness) {
  switch (brightness) {
    case Settings::Brightness::High: return 0;
    case Settings::Brightness::Medium: return 1;
    case Settings::Brightness::Low: return 2;
  }
  return 2;
}

size_t nextBrightness(size_t index) {
  return (index + 1) % BRIGHTNESS_COUNT;
}

int64_t graphWindowMs(size_t window) {
  return static_cast<int64_t>(GRAPH_HOURS[window]) * 60 * 60 * 1000;
}

std::string graphWindowLabel(size_t window) {
  return std::to_string(GRAPH_HOURS[window]) + "H";
}

int16_t graphDotRadius(size_t window) {
  constexpr int16_t RADIUS[GRAPH_WINDOW_COUNT] = {4, 3, 2};
  return RADIUS[window];
}

Point turnTouch(int16_t x, int16_t y, bool upsideDown) {
  if (!upsideDown) {
    return {x, y};
  }
  return {static_cast<int16_t>(PANEL_WIDTH - 1 - x), static_cast<int16_t>(PANEL_HEIGHT - 1 - y)};
}

Point aimedPoint(Point touched) {
  return {static_cast<int16_t>(std::lround(25.9 + 0.808 * touched.x)),
          static_cast<int16_t>(std::lround(17.1 + 0.844 * touched.y))};
}

bool hasSecondFinger(const uint8_t (&registers)[SECOND_FINGER_BYTES]) {
  for (uint8_t value : registers) {
    if (value != 0xFF) {
      return true;
    }
  }
  return false;
}

Touch classifyTouch(int16_t startX, int16_t startY, int16_t endX, int16_t endY, bool twoFingers) {
  if (twoFingers) {
    return Touch::TwoFingers;
  }
  const int dx = endX - startX;
  const int dy = endY - startY;
  const int ax = dx < 0 ? -dx : dx;
  const int ay = dy < 0 ? -dy : dy;
  if (ax >= SWIPE_MIN_PX && ax > ay) {
    return dx < 0 ? Touch::SwipeLeft : Touch::SwipeRight;
  }
  return Touch::Tap;
}

TouchOutcome applyTouch(Touch touch, size_t brightness, size_t window) {
  if (BRIGHTNESS_LEVELS[brightness] == 0) {
    return {0, window};  // off: on at high
  }
  switch (touch) {
    case Touch::Tap: return {nextBrightness(brightness), window};
    case Touch::SwipeLeft: return {brightness, window + 1 < GRAPH_WINDOW_COUNT ? window + 1 : window};
    case Touch::SwipeRight: return {brightness, window > 0 ? window - 1 : window};
  }
  return {brightness, window};
}

namespace {

// A reading this far in the future is taken as a small clock difference and placed at now.
constexpr int64_t FUTURE_TOLERANCE_MS = 5LL * 60 * 1000;

bool inWindow(int64_t timestampMs, int64_t nowMs, int64_t windowMs) {
  return timestampMs >= nowMs - windowMs && timestampMs <= nowMs + FUTURE_TOLERANCE_MS;
}

}  // namespace

GraphScale graphScale(GlucoseUnit unit, const Settings::Thresholds &thresholds) {
  GlucoseReading lowest;
  lowest.mgdl = DEXCOM_MIN_MGDL;
  GraphScale scale;
  scale.bottom = valueInUnit(lowest, unit);
  scale.top = thresholds.veryHigh;
  return scale;
}

bool graphX(int64_t timestampMs, int64_t nowMs, int64_t windowMs, int16_t width, int16_t &x) {
  if (windowMs <= 0 || !inWindow(timestampMs, nowMs, windowMs) || width < 2) {
    return false;
  }
  const int64_t sinceStart = (timestampMs > nowMs ? nowMs : timestampMs) - (nowMs - windowMs);
  x = static_cast<int16_t>((sinceStart * (width - 1) + windowMs / 2) / windowMs);
  return true;
}

int16_t graphY(int16_t value, const GraphScale &scale, int16_t height) {
  if (value > scale.top) {
    value = scale.top;
  }
  if (value < scale.bottom) {
    value = scale.bottom;
  }
  const int32_t range = scale.top - scale.bottom;
  if (range <= 0 || height < 2) {
    return 0;
  }
  return static_cast<int16_t>((static_cast<int32_t>(scale.top - value) * (height - 1) + range / 2) / range);
}

Offset driftOffset(uint32_t minute) {
  constexpr uint32_t SIDE = 2 * DRIFT_MAX + 1;
  constexpr uint32_t LAST = SIDE * SIDE - 1;
  constexpr uint32_t PERIOD = 2 * LAST;
  // Starting halfway along the path puts minute 0 at the centre of the grid.
  const uint32_t p = (minute % PERIOD + LAST / 2) % PERIOD;
  const uint32_t k = p <= LAST ? p : PERIOD - p;
  const uint32_t row = k / SIDE;
  const uint32_t col = row % 2 == 0 ? k % SIDE : SIDE - 1 - k % SIDE;
  Offset offset;
  offset.dx = static_cast<int8_t>(static_cast<int>(col) - DRIFT_MAX);
  offset.dy = static_cast<int8_t>(static_cast<int>(row) - DRIFT_MAX);
  return offset;
}

bool graphOnTop(uint32_t minute) {
  return (minute / 60) % 2 == 1;
}

Rect reminderButtonRect(ReminderButton button, bool graphOnTop) {
  constexpr int16_t HALF = PANEL_HEIGHT / 2;
  constexpr int16_t SIDE = 8;  // beside and between the buttons
  constexpr int16_t WIDTH = (PANEL_WIDTH - 3 * SIDE) / 2;
  constexpr int16_t HEIGHT = 110;
  Rect rect;
  rect.x = button == ReminderButton::Ignore ? 2 * SIDE + WIDTH : SIDE;
  rect.y = static_cast<int16_t>((graphOnTop ? 0 : HALF) + (HALF - HEIGHT) / 2);
  rect.width = WIDTH;
  rect.height = HEIGHT;
  return rect;
}

ReminderButton reminderButtonAt(Point start, Point end, bool graphOnTop, Offset offset) {
  for (ReminderButton button : {ReminderButton::Snooze, ReminderButton::Ignore}) {
    const Rect rect = reminderButtonRect(button, graphOnTop);
    auto inside = [&](Point p) {
      const int x = p.x - offset.dx - rect.x;
      const int y = p.y - offset.dy - rect.y;
      return x >= 0 && x < rect.width && y >= 0 && y < rect.height;
    };
    if (inside(start) && inside(end)) {
      return button;
    }
  }
  return ReminderButton::None;
}

Snowflake snowflakeAt(size_t index, uint32_t step) {
  constexpr int16_t RADII[SNOWFLAKE_COUNT] = {8, 10, 7, 9, 7, 10, 8, 9};
  constexpr uint32_t SPEEDS[] = {2, 3, 3, 4};  // px per step, for radius 7 to 10
  constexpr int16_t COLUMN = PANEL_WIDTH / static_cast<int16_t>(SNOWFLAKE_COUNT);
  constexpr int16_t SWAY = 10;
  constexpr uint32_t SWAY_STEPS = 64;
  constexpr float TWO_PI_F = 6.2831853f;

  Snowflake flake;
  flake.radius = RADII[index];
  // From just above the panel to just below it, and then again in another column. The flakes start spread over it.
  const uint32_t path = static_cast<uint32_t>(PANEL_HEIGHT + 2 * flake.radius);
  const uint32_t moved = step * SPEEDS[flake.radius - 7] + (index * 5 % SNOWFLAKE_COUNT) * path / SNOWFLAKE_COUNT;
  const size_t column = (index + moved / path * 3) % SNOWFLAKE_COUNT;
  const float phase = static_cast<float>((step + index * 11) % SWAY_STEPS) / SWAY_STEPS;
  flake.x = static_cast<int16_t>(COLUMN / 2 + static_cast<int16_t>(column) * COLUMN +
                                 std::lround(SWAY * std::sin(phase * TWO_PI_F)));
  flake.y = static_cast<int16_t>(static_cast<int16_t>(moved % path) - flake.radius);
  return flake;
}

uint8_t snowflakeCoverage(int16_t dx, int16_t dy, int16_t radius) {
  constexpr float HALF_LINE = 0.6f;
  constexpr float SIN_60 = 0.8660254f;
  const float reach = radius - HALF_LINE - 0.5f;  // of an arm, so that its end stays inside the radius
  const float twig = 0.38f * reach;               // the length of the two twigs on each arm, 60 degrees off it
  const float axes[3][2] = {{0, 1}, {SIN_60, 0.5f}, {SIN_60, -0.5f}};
  auto squared = [](float x, float y) { return x * x + y * y; };
  float nearest = squared(radius, radius);  // the square of the distance to the nearest line
  for (const auto &axis : axes) {
    // Along and beside the axis. Both arms on it and both sides of an arm are alike.
    const float along = std::fabs(dx * axis[0] + dy * axis[1]);
    const float beside = std::fabs(dx * axis[1] - dy * axis[0]);
    nearest = std::fmin(nearest, squared(std::fmax(along - reach, 0.0f), beside));
    const float fromX = along - 0.5f * reach;
    const float t = std::fmin(std::fmax(fromX * 0.5f + beside * SIN_60, 0.0f), twig);
    nearest = std::fmin(nearest, squared(fromX - t * 0.5f, beside - t * SIN_60));
  }
  const float covered = std::fmin(std::fmax(HALF_LINE + 0.5f - std::sqrt(nearest), 0.0f), 1.0f);
  return static_cast<uint8_t>(covered * 255);
}

uint8_t snowflakeOpacity(const Snowflake &flake, const Rect &keepClear) {
  if (keepClear.width <= 0) {
    return 255;
  }
  const int besideX = std::max(keepClear.x - flake.x, flake.x - (keepClear.x + keepClear.width - 1));
  const int besideY = std::max(keepClear.y - flake.y, flake.y - (keepClear.y + keepClear.height - 1));
  const int distance = std::max(besideX, besideY) - flake.radius - SNOW_CLEAR_PX;
  return static_cast<uint8_t>(std::min(std::max(distance, 0), static_cast<int>(SNOW_FADE_PX)) * 255 / SNOW_FADE_PX);
}

uint16_t blend(uint16_t under, uint16_t over, uint8_t opacity) {
  auto mix = [opacity](int from, int to) { return from + (to - from) * opacity / 255; };
  const int r = mix(under >> 11, over >> 11);
  const int g = mix(under >> 5 & 0x3F, over >> 5 & 0x3F);
  const int b = mix(under & 0x1F, over & 0x1F);
  return static_cast<uint16_t>(r << 11 | g << 5 | b);
}

}  // namespace display

#ifdef ARDUINO

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <TouchDrvCST.hpp>
#include <Wire.h>
#include <qrcode.h>

#include <cctype>
#include <cstring>
#include <functional>

// U8g2 font data, from the U8g2 library's C sources.
extern "C" {
extern const uint8_t u8g2_font_logisoso92_tn[];
extern const uint8_t u8g2_font_logisoso30_tr[];
extern const uint8_t u8g2_font_helvB24_tr[];
extern const uint8_t u8g2_font_helvR18_tr[];
extern const uint8_t u8g2_font_helvR14_tr[];
}

namespace {

// Waveshare ESP32-S3-Touch-AMOLED-1.8 V2: CO5300 on QSPI
constexpr int8_t PIN_LCD_CS = 12;
constexpr int8_t PIN_LCD_SCLK = 11;
constexpr int8_t PIN_LCD_SDIO0 = 4;
constexpr int8_t PIN_LCD_SDIO1 = 5;
constexpr int8_t PIN_LCD_SDIO2 = 6;
constexpr int8_t PIN_LCD_SDIO3 = 7;
constexpr int16_t WIDTH = display::PANEL_WIDTH;
constexpr int16_t HEIGHT = display::PANEL_HEIGHT;
constexpr uint8_t COL_OFFSET = 16;

constexpr int16_t MARGIN = 16;
constexpr uint32_t TOUCH_POLL_MS = 20;

const uint8_t *const FONT_VALUE = u8g2_font_logisoso92_tn;
const uint8_t *const FONT_HEADING = u8g2_font_logisoso30_tr;  // the age and the headlines
const uint8_t *const FONT_LARGE = u8g2_font_helvB24_tr;
const uint8_t *const FONT_MEDIUM = u8g2_font_helvR18_tr;
const uint8_t *const FONT_SMALL = u8g2_font_helvR14_tr;
constexpr int16_t LINE_LARGE = 32;
constexpr int16_t LINE_SMALL = 22;

// The glucose screen has two halves of equal height that swap places every hour, so the graph's tinted zones never
// stay on the same rows. All content keeps at least DRIFT_MAX px from the panel edges and the line between the halves.
constexpr int16_t HALF = HEIGHT / 2;

// The value half. Its content is stacked against the edge it shares with the graph, CONTENT_GAP px from it. Rows are
// measured from the top of the stack.
constexpr int16_t CONTENT_GAP = 12;
constexpr int16_t VALUE_HEIGHT = 92;       // the value glyphs, all above the baseline
constexpr int16_t ARROW_GAP = 18;          // between the value's last digit and the arrow or no-entry sign
constexpr int16_t ARROW_BOX = 70;
constexpr int16_t DOUBLE_ARROW_BOX = 104;
constexpr int16_t NO_ENTRY_RADIUS = 33;    // the sign is as wide as an arrow is long, inside ARROW_BOX
constexpr int16_t NO_ENTRY_BAR_WIDTH = 46;
constexpr int16_t NO_ENTRY_BAR_HEIGHT = 14;
constexpr int16_t AGE_GAP = 10;            // between the value and the age
constexpr int16_t HEADING_ASCENT = 30;     // FONT_HEADING, used for the age and the headlines
constexpr int16_t HEADING_DESCENT = 8;
constexpr int16_t DETAIL_GAP = 10;         // between a headline and its detail
constexpr int16_t DETAIL_ASCENT = 19;      // FONT_MEDIUM
constexpr int16_t DETAIL_DESCENT = 5;
constexpr int16_t DETAIL_LINE = 24;
constexpr size_t DETAIL_LINES = 2;
constexpr int16_t STATUS_GAP = 7;          // between the rows above and the status area
constexpr int16_t STATUS_ASCENT = 15;      // FONT_SMALL
constexpr int16_t STATUS_DESCENT = 4;
constexpr int16_t STATUS_LINE = 20;
constexpr size_t STATUS_LINES = 3;
constexpr int16_t REMINDER_GAP = 5;        // between the age and a reminder, which is in FONT_MEDIUM
constexpr size_t STATUS_LINES_BELOW_REMINDER = 2;
constexpr int16_t CLOCK_GAP = 24;          // between the clock and the age in the age row
constexpr int16_t CLOCK_ROW_GAP = 8;       // between the clock's own row and the headline
// The tallest stacks, a clock row, a headline, two detail lines and three status lines, or a value, an age row, a
// reminder and two status lines, are 208 px. They fit the half at every drift offset: the half is 224 px, less
// CONTENT_GAP at the middle and DRIFT_MAX at the panel edge.

// The graph half: the graph keeps GRAPH_PAD px from the half's top and bottom.
constexpr int16_t GRAPH_PAD = 10;
constexpr int16_t GRAPH_SIDE = 8;          // the graph is wider than the text margins
constexpr int16_t GRAPH_LABEL_GAP = 4;     // between the graph and its threshold labels
constexpr int16_t RING_RADIUS = 5;  // the newest reading, the same in every window
constexpr int16_t DOT_INSET = RING_RADIUS + 1;  // keeps every dot and the ring inside the graph

// The configuration menu, around the rows and buttons placed by ConfigMenu.
constexpr int16_t MENU_TITLE_BASELINE = 38;
constexpr int16_t MENU_VALUE_BASELINE = 164;
constexpr int16_t MENU_UNIT_BASELINE = 192;
constexpr int16_t MENU_MESSAGE_BASELINE = 348;  // between the content and the bottom buttons
constexpr int16_t MENU_TEXT_X = 28;
constexpr int16_t LIST_TITLE_BASELINE = 31;     // above the five rows of the top page
constexpr int16_t TEXT_BASELINE = 80;           // what is typed, above the keys
constexpr int16_t QR_TOP = 42;
constexpr int16_t QR_SIZE = 260;                // at most, with the margin
constexpr int16_t QR_MARGIN = 4;                // modules
constexpr int16_t SETUP_TEXT_BASELINE = 324;
constexpr int16_t MENU_SIGN = 40;               // the size of the minus and plus signs

constexpr uint16_t COLOR_BLACK = RGB565_BLACK;
constexpr uint16_t COLOR_WHITE = RGB565_WHITE;
constexpr uint16_t COLOR_MUTED = RGB565(150, 150, 150);
constexpr uint16_t COLOR_RED = RGB565(255, 40, 40);
constexpr uint16_t COLOR_ORANGE = RGB565(255, 140, 0);
constexpr uint16_t COLOR_GREEN = RGB565(40, 220, 60);
constexpr uint16_t COLOR_YELLOW = RGB565(255, 230, 0);
constexpr uint16_t COLOR_MAGENTA = RGB565(255, 60, 255);
constexpr uint16_t COLOR_CYAN = RGB565(80, 210, 255);
constexpr uint16_t COLOR_BUTTON = RGB565(55, 55, 65);
constexpr uint16_t COLOR_SNOW = RGB565(165, 205, 255);
constexpr uint16_t COLOR_CHOSEN = RGB565(0, 80, 130);  // the active one of several choices

// Dark shades of the band colours, for the graph zones.
constexpr uint16_t COLOR_ZONE_RED = RGB565(64, 10, 10);
constexpr uint16_t COLOR_ZONE_ORANGE = RGB565(64, 35, 0);
constexpr uint16_t COLOR_ZONE_GREEN = RGB565(10, 52, 15);
constexpr uint16_t COLOR_ZONE_YELLOW = RGB565(60, 54, 0);
constexpr uint16_t COLOR_ZONE_MAGENTA = RGB565(60, 15, 60);

uint16_t bandColor(GlucoseBand band) {
  switch (band) {
    case GlucoseBand::UrgentLow: return COLOR_RED;
    case GlucoseBand::Low: return COLOR_ORANGE;
    case GlucoseBand::InRange: return COLOR_GREEN;
    case GlucoseBand::High: return COLOR_YELLOW;
    case GlucoseBand::VeryHigh: return COLOR_MAGENTA;
  }
  return COLOR_WHITE;
}

uint16_t zoneColor(GlucoseBand band) {
  switch (band) {
    case GlucoseBand::UrgentLow: return COLOR_ZONE_RED;
    case GlucoseBand::Low: return COLOR_ZONE_ORANGE;
    case GlucoseBand::InRange: return COLOR_ZONE_GREEN;
    case GlucoseBand::High: return COLOR_ZONE_YELLOW;
    case GlucoseBand::VeryHigh: return COLOR_ZONE_MAGENTA;
  }
  return COLOR_BLACK;
}

uint16_t toneColor(StatusTone tone) {
  switch (tone) {
    case StatusTone::Normal: return COLOR_WHITE;
    case StatusTone::Muted: return COLOR_MUTED;
    case StatusTone::Accent: return COLOR_CYAN;
    case StatusTone::Warning: return COLOR_YELLOW;
    case StatusTone::Error: return COLOR_RED;
    case StatusTone::Notice: return COLOR_ORANGE;
  }
  return COLOR_WHITE;
}

// Screen angle of the arrow, in degrees: 0 points right, -90 up, 90 down.
bool trendAngle(GlucoseTrend trend, int &angle, bool &twin) {
  twin = trend == GlucoseTrend::DoubleUp || trend == GlucoseTrend::DoubleDown;
  switch (trend) {
    case GlucoseTrend::DoubleUp:
    case GlucoseTrend::SingleUp: angle = -90; return true;
    case GlucoseTrend::FortyFiveUp: angle = -45; return true;
    case GlucoseTrend::Flat: angle = 0; return true;
    case GlucoseTrend::FortyFiveDown: angle = 45; return true;
    case GlucoseTrend::SingleDown:
    case GlucoseTrend::DoubleDown: angle = 90; return true;
    default: return false;
  }
}

int16_t trendBoxWidth(GlucoseTrend trend) {
  int angle;
  bool twin;
  if (trendAngle(trend, angle, twin)) {
    return twin ? DOUBLE_ARROW_BOX : ARROW_BOX;
  }
  // `?` for a trend Dexcom could not compute; nothing for no trend.
  return trend == GlucoseTrend::None ? 0 : ARROW_BOX;
}

void fillArrow(Arduino_GFX *gfx, float cx, float cy, int angleDeg, float length, uint16_t color) {
  const float a = angleDeg * static_cast<float>(M_PI) / 180.0f;
  const float dx = std::cos(a);
  const float dy = std::sin(a);
  const float px = -dy;
  const float py = dx;
  const float shaft = 7.0f;  // half the shaft thickness
  const float headHalf = 24.0f;
  const float headLength = length * 0.45f;

  const float tailX = cx - dx * length / 2;
  const float tailY = cy - dy * length / 2;
  const float tipX = cx + dx * length / 2;
  const float tipY = cy + dy * length / 2;
  const float baseX = tipX - dx * headLength;
  const float baseY = tipY - dy * headLength;

  auto p = [](float v) { return static_cast<int16_t>(std::lround(v)); };
  gfx->fillTriangle(p(tailX + px * shaft), p(tailY + py * shaft), p(tailX - px * shaft), p(tailY - py * shaft),
                    p(baseX + px * shaft), p(baseY + py * shaft), color);
  gfx->fillTriangle(p(tailX - px * shaft), p(tailY - py * shaft), p(baseX - px * shaft), p(baseY - py * shaft),
                    p(baseX + px * shaft), p(baseY + py * shaft), color);
  gfx->fillTriangle(p(tipX), p(tipY), p(baseX + px * headHalf), p(baseY + py * headHalf), p(baseX - px * headHalf),
                    p(baseY - py * headHalf), color);
}

TouchDrvCSTXXX touch;

// SensorLib supports one finger on this chip, so the second one is read next to it.
bool readSecondFinger() {
  Wire.beginTransmission(CST816_SLAVE_ADDRESS);
  Wire.write(display::SECOND_FINGER_REG);
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(static_cast<uint8_t>(CST816_SLAVE_ADDRESS), display::SECOND_FINGER_BYTES) !=
          display::SECOND_FINGER_BYTES) {
    return false;
  }
  uint8_t registers[display::SECOND_FINGER_BYTES];
  for (uint8_t &value : registers) {
    value = static_cast<uint8_t>(Wire.read());
  }
  return display::hasSecondFinger(registers);
}

// A threshold has the colour of the band it borders on the side away from in range; other settings are white.
uint16_t itemColor(ConfigMenu::Item item) {
  switch (item) {
    case ConfigMenu::Item::VeryHigh: return COLOR_MAGENTA;
    case ConfigMenu::Item::High: return COLOR_YELLOW;
    case ConfigMenu::Item::Low: return COLOR_ORANGE;
    case ConfigMenu::Item::VeryLow: return COLOR_RED;
    default: return COLOR_WHITE;
  }
}

}  // namespace

bool GlucoseScreen::begin() {
  Arduino_DataBus *bus =
      new Arduino_ESP32QSPI(PIN_LCD_CS, PIN_LCD_SCLK, PIN_LCD_SDIO0, PIN_LCD_SDIO1, PIN_LCD_SDIO2, PIN_LCD_SDIO3);
  panel_ = new Arduino_CO5300(bus, GFX_NOT_DEFINED, 0, WIDTH, HEIGHT, COL_OFFSET, 0, 0, 0);
  // The frame buffer is about 330 KB, so malloc places it in PSRAM.
  canvas_ = new Arduino_Canvas(WIDTH, HEIGHT, panel_);
  ready_ = canvas_->begin();
  if (!ready_) {
    Serial.println("Display init failed");
    return false;
  }
  setBrightnessIndex(brightnessIndex_);
  minuteStartMs_ = millis();
  canvas_->fillScreen(COLOR_BLACK);
  canvas_->flush();

  touch.setPins(-1, -1);
  touch.setTouchDrvModel(TouchDrv_CST8XX);
  touchReady_ = touch.begin(Wire, CST816_SLAVE_ADDRESS);
  if (touchReady_) {
    touch.disableAutoSleep();
  } else {
    Serial.println("Touch init failed");
  }
  return true;
}

void GlucoseScreen::applySettings(const Settings &settings, const Settings::Adjustable &file) {
  adjustable_ = settings.adjustable();
  menu_.begin(adjustable_, file);
  unit_ = settings.unit;
  setZone(settings.timeZoneText);
  idle_.begin(settings.idleOffHours, millis());
  reminder_.begin(settings);
  setBrightnessIndex(display::brightnessStart(settings.brightness));
  shownKey_.clear();
}

void GlucoseScreen::setZone(const std::string &text) {
  hasZone_ = !text.empty() && TimeZone::parse(text, zone_);
}

void GlucoseScreen::setAdjustable(const Settings::Adjustable &values) {
  const Settings::Adjustable old = adjustable_;
  adjustable_ = values;
  // Only what changed is applied, because each of these starts something again.
  if (!Settings::sameGroup(Settings::Group::Thresholds, old, values)) {
    unit_ = values.unit;
    reminder_.setThresholds(values.thresholds, unit_);
  }
  if (values.timeZoneText != old.timeZoneText) {
    setZone(values.timeZoneText);
  }
  if (!Settings::sameGroup(Settings::Group::Reminders, old, values)) {
    reminder_.setLimits(values.remindersOn, values.highReminderMinutes, values.lowReminderMinutes);
  }
  if (values.brightness != old.brightness) {
    setBrightnessIndex(display::brightnessStart(values.brightness));
  }
  if (values.idleOffHours != old.idleOffHours) {
    idle_.setHours(values.idleOffHours);
  }
  menu_.setActive(values);
  shownKey_.clear();  // the thresholds are not in the key
  showMenuOrReading();
}

void GlucoseScreen::menuRequestDone() {
  menu_.requestDone();
  showMenuOrReading();
}

void GlucoseScreen::setFoundNetworks(const std::vector<ConfigMenu::FoundNetwork> &found) {
  menu_.setFoundNetworks(found);
  showMenuOrReading();
}

void GlucoseScreen::networkTested(bool ok, const std::string &reason) {
  menu_.networkTested(ok, reason);
  showMenuOrReading();
}

void GlucoseScreen::menuRequestFailed() {
  menu_.requestFailed();
  showMenuOrReading();
}

void GlucoseScreen::showWebSetup(const WebSetupView &view, bool open) {
  webSetup_ = view;
  if (open) {
    menu_.openSetup(millis());
  }
  if (menu_.page() == ConfigMenu::Page::PhoneSetup) {
    drawMenu();
  }
}

void GlucoseScreen::endWebSetup() {
  webSetup_ = WebSetupView();
  if (menu_.page() == ConfigMenu::Page::PhoneSetup) {
    menu_.endSetup();
    showMenuOrReading();
  }
}

void GlucoseScreen::showMenuOrReading() {
  if (menu_.isOpen()) {
    drawMenu();
  } else if (hasState_) {
    showReading(state_);
  }
}

void GlucoseScreen::setBrightnessIndex(size_t index) {
  brightnessIndex_ = index;
  if (ready_) {
    panel_->setBrightness(display::BRIGHTNESS_LEVELS[index]);
  }
}

void GlucoseScreen::updateClock() {
  const uint32_t now = millis();
  while (now - minuteStartMs_ >= 60000) {
    minuteStartMs_ += 60000;
    ++minute_;
  }
}

// Moves the frame buffer contents by (dx, dy) pixels, filling the uncovered edge with black. Content keeps at least
// DRIFT_MAX px from the edges, so only black pixels are pushed out.
void GlucoseScreen::shiftFrame(int dx, int dy) {
  uint16_t *fb = canvas_->getFramebuffer();
  const size_t rowBytes = WIDTH * sizeof(uint16_t);
  if (dy > 0) {
    memmove(fb + dy * WIDTH, fb, (HEIGHT - dy) * rowBytes);
    memset(fb, 0, dy * rowBytes);
  } else if (dy < 0) {
    memmove(fb, fb - dy * WIDTH, (HEIGHT + dy) * rowBytes);
    memset(fb + (HEIGHT + dy) * WIDTH, 0, -dy * rowBytes);
  }
  if (dx == 0) {
    return;
  }
  const int n = dx > 0 ? dx : -dx;
  for (int16_t y = 0; y < HEIGHT; ++y) {
    uint16_t *row = fb + y * WIDTH;
    if (dx > 0) {
      memmove(row + n, row, (WIDTH - n) * sizeof(uint16_t));
      memset(row, 0, n * sizeof(uint16_t));
    } else {
      memmove(row, row + n, (WIDTH - n) * sizeof(uint16_t));
      memset(row + WIDTH - n, 0, n * sizeof(uint16_t));
    }
  }
}

// Turns the frame buffer contents by 180°. A frame drifted by (dx, dy) ends up drifted by (-dx, -dy) on the panel,
// which is (dx, dy) as the viewer of the turned picture sees it.
void GlucoseScreen::turnFrame() {
  uint16_t *fb = canvas_->getFramebuffer();
  std::reverse(fb, fb + static_cast<size_t>(WIDTH) * HEIGHT);
}

// Whether snowflakes are drawn on the current screen: not on the setup page, whose QR code must stay readable.
bool GlucoseScreen::snows() const {
  return adjustable_.skin == Settings::Skin::Christmas && menu_.page() != ConfigMenu::Page::PhoneSetup;
}

// Sends the frame to the panel, with the snowflakes over it. The frame buffer itself is without them again afterwards.
void GlucoseScreen::flushFrame() {
  if (!snows()) {
    canvas_->flush();
    return;
  }
  // Only the glucose screen has a value to keep clear.
  display::Rect clear{};
  if (shownKey_.rfind("reading|", 0) == 0) {
    clear = valueArea_;
    clear.x += shownOffset_.dx;
    clear.y += shownOffset_.dy;
  }
  uint16_t *fb = canvas_->getFramebuffer();
  covered_.clear();
  for (size_t i = 0; i < display::SNOWFLAKE_COUNT; ++i) {
    const display::Snowflake flake = display::snowflakeAt(i, snowStep_);
    const int opacity = display::snowflakeOpacity(flake, clear);
    if (opacity == 0) {
      continue;
    }
    for (int16_t dy = -flake.radius; dy <= flake.radius; ++dy) {
      for (int16_t dx = -flake.radius; dx <= flake.radius; ++dx) {
        const int x = flake.x + dx;
        const int y = flake.y + dy;
        const uint8_t coverage = display::snowflakeCoverage(dx, dy, flake.radius);
        if (coverage == 0 || x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) {
          continue;
        }
        size_t index = static_cast<size_t>(y) * WIDTH + x;
        if (upsideDown_) {
          index = static_cast<size_t>(WIDTH) * HEIGHT - 1 - index;
        }
        covered_.push_back({index, fb[index]});
        fb[index] = display::blend(fb[index], COLOR_SNOW, static_cast<uint8_t>(coverage * opacity / 255));
      }
    }
  }
  canvas_->flush();
  // Backwards, because flakes can overlap.
  for (auto pixel = covered_.rbegin(); pixel != covered_.rend(); ++pixel) {
    fb[pixel->index] = pixel->color;
  }
}

void GlucoseScreen::setRotation(bool upsideDown) {
  if (upsideDown == upsideDown_) {
    return;
  }
  upsideDown_ = upsideDown;
  if (ready_ && !shownKey_.empty()) {
    turnFrame();
    flushFrame();
  }
}

void GlucoseScreen::poll() {
  updateClock();
  // The display does not turn off while a reminder waits for an answer: like unknown time, that does not count.
  const size_t brightness =
      idle_.update(millis(), reminder_.isShown() ? display::DayPart::Unknown : dayPart_, brightnessIndex_);
  if (brightness != brightnessIndex_) {
    setBrightnessIndex(brightness);
  }
  // Screens that are not redrawn, such as status screens, still drift with each minute.
  if (ready_ && !shownKey_.empty()) {
    const display::Offset offset = display::driftOffset(minute_);
    if (offset != shownOffset_) {
      // On the panel, an upside-down picture moves the other way.
      const int sign = upsideDown_ ? -1 : 1;
      shiftFrame(sign * (offset.dx - shownOffset_.dx), sign * (offset.dy - shownOffset_.dy));
      shownOffset_ = offset;
      flushFrame();
    }
  }
  if (millis() - snowStepMs_ >= display::SNOW_STEP_MS) {
    snowStepMs_ = millis();
    if (ready_ && !shownKey_.empty() && snows() && brightnessIndex_ != display::BRIGHTNESS_OFF) {
      ++snowStep_;
      flushFrame();
    }
  }
  // Blinks from here rather than with the main loop's screen updates, which are not exactly 1 s apart.
  if (noEntry_ && shownKey_.rfind("reading|", 0) == 0 && blink_.update(millis(), true) != noEntryVisible_) {
    showReading(state_);
  }
  if (menu_.isOpen()) {
    menu_.poll(millis());
    if (!menu_.isOpen()) {
      showMenuOrReading();
    }
  }
  if (!touchReady_ || millis() - lastTouchPollMs_ < TOUCH_POLL_MS) {
    return;
  }
  lastTouchPollMs_ = millis();
  // A touch is judged when the finger lifts, so the start of a swipe is not taken for a tap.
  const TouchPoints &points = touch.getTouchPoints();
  const bool pressed = points.hasPoints();
  if (pressed) {
    const TouchPoint &p = points.getPoint(0);
    const display::Point turned =
        display::aimedPoint(display::turnTouch(static_cast<int16_t>(p.x), static_cast<int16_t>(p.y), upsideDown_));
    touchLastX_ = turned.x;
    touchLastY_ = turned.y;
    if (!wasPressed_) {
      touchStartX_ = touchLastX_;
      touchStartY_ = touchLastY_;
      twoFingers_ = false;
    }
    // The second finger drops out now and then while it is held, so one sighting is enough.
    twoFingers_ = twoFingers_ || readSecondFinger();
    if (menu_.isOpen()) {
      menu_.press(millis(), touchLastX_ - shownOffset_.dx, touchLastY_ - shownOffset_.dy, twoFingers_);
      drawMenu();
    }
  } else if (wasPressed_) {
    handleTouch(display::classifyTouch(touchStartX_, touchStartY_, touchLastX_, touchLastY_, twoFingers_));
  }
  wasPressed_ = pressed;
}

void GlucoseScreen::handleTouch(display::Touch t) {
  // A touch that brings the display back from the idle timeout does nothing else.
  size_t restored;
  if (idle_.touched(millis(), restored)) {
    setBrightnessIndex(restored);
    return;
  }
  if (menu_.isOpen()) {
    menu_.release(millis(), t == display::Touch::Tap);
    showMenuOrReading();
    return;
  }
  if (t == display::Touch::TwoFingers && brightnessIndex_ != display::BRIGHTNESS_OFF) {
    if (shownKey_.rfind("reading|", 0) == 0) {
      menu_.open(millis());
      drawMenu();
    }
    return;
  }
  if (reminder_.isShown() && brightnessIndex_ != display::BRIGHTNESS_OFF && shownKey_.rfind("reading|", 0) == 0) {
    if (t != display::Touch::Tap) {
      return;  // the buttons are in the graph's place, so there is no window to switch
    }
    const display::ReminderButton button = display::reminderButtonAt(
        {touchStartX_, touchStartY_}, {touchLastX_, touchLastY_}, shownGraphOnTop_, shownOffset_);
    if (button != display::ReminderButton::None) {
      if (button == display::ReminderButton::Snooze) {
        reminder_.snooze(state_.nowMs);
      } else {
        reminder_.ignore();
      }
      showReading(state_);
      return;
    }
  }
  const display::TouchOutcome outcome = display::applyTouch(t, brightnessIndex_, window_);
  if (outcome.brightness != brightnessIndex_) {
    setBrightnessIndex(outcome.brightness);
  }
  if (outcome.window != window_) {
    window_ = outcome.window;
    // Draw the new window at once instead of waiting for the main loop's next update.
    if (hasState_ && shownKey_.rfind("reading|", 0) == 0) {
      showReading(state_);
    }
  }
}

int16_t GlucoseScreen::textWidth(const std::string &text, const uint8_t *font, int16_t *left) {
  canvas_->setFont(font);
  canvas_->setTextSize(1);
  int16_t x1, y1;
  uint16_t w, h;
  canvas_->getTextBounds(text.c_str(), 0, 0, &x1, &y1, &w, &h);
  if (left != nullptr) {
    *left = x1;
  }
  return static_cast<int16_t>(w);
}

namespace {

std::vector<std::string> wrapLines(const std::string &text, const std::function<int16_t(const std::string &)> &width,
                                   int16_t maxWidth) {
  std::vector<std::string> lines;
  std::string line;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find(' ', pos);
    if (end == std::string::npos) {
      end = text.size();
    }
    const std::string word = text.substr(pos, end - pos);
    pos = end + 1;
    const std::string candidate = line.empty() ? word : line + " " + word;
    if (!line.empty() && width(candidate) > maxWidth) {
      lines.push_back(line);
      line = word;
    } else {
      line = candidate;
    }
  }
  if (!line.empty()) {
    lines.push_back(line);
  }
  return lines;
}

}  // namespace

int16_t GlucoseScreen::drawWrapped(const std::string &text, const uint8_t *font, int16_t lineHeight, int16_t y,
                                   uint16_t color) {
  const auto lines = wrapLines(
      text, [&](const std::string &s) { return textWidth(s, font); }, WIDTH - 2 * MARGIN);
  canvas_->setFont(font);
  canvas_->setTextColor(color);
  for (const auto &line : lines) {
    canvas_->setCursor(MARGIN, y);
    canvas_->print(line.c_str());
    y += lineHeight;
  }
  return y;
}

void GlucoseScreen::drawCentered(const std::string &text, const uint8_t *font, int16_t baseline, uint16_t color) {
  const int16_t w = textWidth(text, font);
  canvas_->setFont(font);
  canvas_->setTextColor(color);
  canvas_->setCursor((WIDTH - w) / 2, baseline);
  canvas_->print(text.c_str());
}

void GlucoseScreen::drawTrend(GlucoseTrend trend, int16_t x, int16_t centerY, uint16_t color) {
  int angle;
  bool twin;
  if (trendAngle(trend, angle, twin)) {
    if (twin) {
      fillArrow(canvas_, x + ARROW_BOX / 2 - 8, centerY, angle, 66, color);
      fillArrow(canvas_, x + DOUBLE_ARROW_BOX - ARROW_BOX / 2 + 8, centerY, angle, 66, color);
    } else {
      fillArrow(canvas_, x + ARROW_BOX / 2, centerY, angle, 66, color);
    }
  } else if (trend != GlucoseTrend::None) {
    const int16_t w = textWidth("?", FONT_LARGE);
    canvas_->setFont(FONT_LARGE);
    canvas_->setTextColor(color);
    canvas_->setCursor(x + (ARROW_BOX - w) / 2, centerY + 12);
    canvas_->print("?");
  }
}

void GlucoseScreen::drawNoEntry(int16_t x, int16_t centerY) {
  const int16_t centerX = x + ARROW_BOX / 2;
  canvas_->fillCircle(centerX, centerY, NO_ENTRY_RADIUS, COLOR_RED);
  canvas_->fillRect(centerX - NO_ENTRY_BAR_WIDTH / 2, centerY - NO_ENTRY_BAR_HEIGHT / 2, NO_ENTRY_BAR_WIDTH,
                    NO_ENTRY_BAR_HEIGHT, COLOR_WHITE);
}

int16_t GlucoseScreen::graphRowFor(int16_t value, const display::GraphScale &scale, int16_t top, int16_t bottom) {
  return top + DOT_INSET + display::graphY(value, scale, bottom - top - 2 * DOT_INSET);
}

void GlucoseScreen::drawReminderButton(display::ReminderButton button, const std::string &label,
                                       const std::string &detail, bool graphOnTop) {
  const display::Rect rect = display::reminderButtonRect(button, graphOnTop);
  canvas_->fillRoundRect(rect.x, rect.y, rect.width, rect.height, 14, COLOR_BUTTON);
  auto print = [&](const std::string &text, const uint8_t *font, int16_t baseline, uint16_t color) {
    const int16_t w = textWidth(text, font);
    canvas_->setTextColor(color);
    canvas_->setCursor(rect.x + (rect.width - w) / 2, rect.y + baseline);
    canvas_->print(text.c_str());
  };
  const int16_t middle = rect.height / 2;
  if (detail.empty()) {
    print(label, FONT_LARGE, middle + 12, COLOR_WHITE);
  } else {
    print(label, FONT_LARGE, middle, COLOR_WHITE);
    print(detail, FONT_MEDIUM, middle + 32, COLOR_MUTED);
  }
}

void GlucoseScreen::drawGraph(const GlucoseHistory &history, int64_t nowMs, int16_t top, int16_t bottom) {
  const display::GraphScale scale = display::graphScale(unit_, adjustable_.thresholds);
  const std::string highLabel = display::formatValue(adjustable_.thresholds.high, unit_);
  const std::string lowLabel = display::formatValue(adjustable_.thresholds.low, unit_);
  const int16_t labelWidth = std::max(textWidth(highLabel, FONT_SMALL), textWidth(lowLabel, FONT_SMALL));
  const int16_t left = GRAPH_SIDE;
  const int16_t right = WIDTH - GRAPH_SIDE - labelWidth - GRAPH_LABEL_GAP;
  const int16_t width = right - left;

  // A zone boundary at a threshold; a threshold beyond the scale puts it at the graph's edge.
  auto boundary = [&](int16_t threshold) -> int16_t {
    if (threshold >= scale.top) {
      return top;
    }
    if (threshold <= scale.bottom) {
      return bottom;
    }
    return graphRowFor(threshold, scale, top, bottom);
  };
  const int16_t yVeryHigh = boundary(adjustable_.thresholds.veryHigh);
  const int16_t yHigh = boundary(adjustable_.thresholds.high);
  const int16_t yLow = boundary(adjustable_.thresholds.low);
  const int16_t yUrgentLow = boundary(adjustable_.thresholds.urgentLow);
  auto zone = [&](int16_t from, int16_t to, GlucoseBand band) {
    if (to > from) {
      canvas_->fillRect(left, from, width, to - from, zoneColor(band));
    }
  };
  zone(top, yVeryHigh, GlucoseBand::VeryHigh);
  zone(yVeryHigh, yHigh, GlucoseBand::High);
  zone(yHigh, yLow, GlucoseBand::InRange);
  zone(yLow, yUrgentLow, GlucoseBand::Low);
  zone(yUrgentLow, bottom, GlucoseBand::UrgentLow);

  // The low and high lines, labelled with their values right of the graph.
  auto line = [&](int16_t threshold, const std::string &label, uint16_t color) {
    const int16_t y = graphRowFor(threshold, scale, top, bottom);
    canvas_->fillRect(left, y - 1, width, 2, color);
    canvas_->setFont(FONT_SMALL);
    canvas_->setTextColor(color);
    canvas_->setCursor(right + GRAPH_LABEL_GAP, y + 7);
    canvas_->print(label.c_str());
  };
  line(adjustable_.thresholds.high, highLabel, COLOR_YELLOW);
  line(adjustable_.thresholds.low, lowLabel, COLOR_ORANGE);

  canvas_->setFont(FONT_SMALL);
  canvas_->setTextColor(COLOR_MUTED);
  canvas_->setCursor(left + 6, top + 18);
  canvas_->print(display::graphWindowLabel(window_).c_str());

  // One dot per reading at its own time; nothing joins them, so a missing reading leaves a gap.
  const int64_t windowMs = display::graphWindowMs(window_);
  const int16_t dotRadius = display::graphDotRadius(window_);
  const int16_t dotsWidth = width - 2 * DOT_INSET;
  for (size_t i = 0; i < history.count; ++i) {
    const GlucoseReading &r = history.readings[i];
    int16_t x;
    if (!display::graphX(r.timestampMs, nowMs, windowMs, dotsWidth, x)) {
      continue;
    }
    x += left + DOT_INSET;
    const int16_t y = graphRowFor(display::valueInUnit(r, unit_), scale, top, bottom);
    if (i + 1 == history.count) {
      canvas_->drawCircle(x, y, RING_RADIUS, COLOR_WHITE);
      canvas_->drawCircle(x, y, RING_RADIUS - 1, COLOR_WHITE);
    } else {
      canvas_->fillCircle(x, y, dotRadius, COLOR_WHITE);
    }
  }
}

// Shows a frame drawn at no offset: moves it to the current drift offset, then sends it to the panel.
void GlucoseScreen::present(const std::string &key) {
  shownKey_ = key;
  shownOffset_ = display::driftOffset(minute_);
  shiftFrame(shownOffset_.dx, shownOffset_.dy);
  if (upsideDown_) {
    turnFrame();
  }
  flushFrame();
}

// Wraps text to at most `maxLines` lines; longer text ends with `...` on the last line.
std::vector<std::string> GlucoseScreen::limitedLines(const std::string &text, const uint8_t *font, size_t maxLines) {
  const int16_t maxWidth = WIDTH - 2 * MARGIN;
  auto width = [&](const std::string &s) { return textWidth(s, font); };
  std::vector<std::string> lines = wrapLines(text, width, maxWidth);
  if (lines.size() > maxLines) {
    lines.resize(maxLines);
    std::string &last = lines.back();
    while (!last.empty() && width(last + "...") > maxWidth) {
      last.pop_back();
    }
    last += "...";
  }
  return lines;
}

namespace {

Arduino_GFX *qrTarget = nullptr;  // the library's callback has no context pointer

void drawQr(esp_qrcode_handle_t code) {
  Arduino_GFX *gfx = qrTarget;
  const int size = esp_qrcode_get_size(code);
  const int module = QR_SIZE / (size + 2 * QR_MARGIN);
  const int side = module * (size + 2 * QR_MARGIN);
  const int left = (WIDTH - side) / 2;
  gfx->fillRect(left, QR_TOP, side, side, COLOR_WHITE);
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      if (esp_qrcode_get_module(code, x, y)) {
        gfx->fillRect(left + (x + QR_MARGIN) * module, QR_TOP + (y + QR_MARGIN) * module, module, module, COLOR_BLACK);
      }
    }
  }
}

}  // namespace

void GlucoseScreen::drawWebSetup() {
  const WebSetupView &v = webSetup_;
  if (v.qrText.empty()) {
    const int16_t y = drawWrapped(v.title, FONT_LARGE, LINE_LARGE, 56, toneColor(v.tone)) + 10;
    drawWrapped(display::printableName(v.message), FONT_MEDIUM, DETAIL_LINE + 4, y, COLOR_WHITE);
    return;
  }
  drawCentered("Scan with a phone", FONT_LARGE, LIST_TITLE_BASELINE, COLOR_WHITE);
  esp_qrcode_config_t config = ESP_QRCODE_CONFIG_DEFAULT();
  qrTarget = canvas_;
  config.display_func = drawQr;
  if (esp_qrcode_generate(&config, v.qrText.c_str()) != ESP_OK) {
    drawCentered("Join this Wi-Fi network:", FONT_MEDIUM, 180, COLOR_WHITE);
  }
  int16_t baseline = SETUP_TEXT_BASELINE;
  for (const std::string &line : {"Wi-Fi: " + v.name, "Password: " + v.password, "Then open " + v.address}) {
    drawCentered(line, FONT_SMALL, baseline, COLOR_MUTED);
    baseline += LINE_SMALL;
  }
}

std::string GlucoseScreen::fitted(const std::string &text, const uint8_t *font, int16_t width, bool keepEnd) {
  std::string shown = text;
  while (!shown.empty() && textWidth(keepEnd || shown.size() == text.size() ? shown : shown + "...", font) > width) {
    shown.erase(keepEnd ? 0 : shown.size() - 1, 1);
  }
  return keepEnd || shown.size() == text.size() ? shown : shown + "...";
}

// The test of a network, or its result.
void GlucoseScreen::drawJoin() {
  using State = ConfigMenu::JoinState;
  const State state = menu_.joinState();
  const char *title = state == State::Running ? "Connecting..." : state == State::Passed ? "Connected" : "Not connected";
  drawCentered(title, FONT_LARGE, MENU_TITLE_BASELINE, state == State::Failed ? COLOR_RED : COLOR_WHITE);
  int16_t y = drawWrapped(display::printableName(menu_.networkName()), FONT_LARGE, LINE_LARGE, 100, COLOR_WHITE) + 10;
  if (state == State::Passed) {
    drawWrapped("The network is saved.", FONT_MEDIUM, DETAIL_LINE + 4, y, COLOR_MUTED);
  } else if (state == State::Failed) {
    y = drawWrapped(menu_.joinReason(), FONT_MEDIUM, DETAIL_LINE + 4, y, COLOR_WHITE) + 10;
    drawWrapped("Save it without a test?", FONT_MEDIUM, DETAIL_LINE + 4, y, COLOR_MUTED);
  }
}

// Everything on a page of the menu but its buttons.
void GlucoseScreen::drawMenuHead(const std::vector<ConfigMenu::Group> &changed) {
  using Page = ConfigMenu::Page;
  using TextKind = ConfigMenu::TextKind;
  const Page page = menu_.page();
  const bool low = menu_.isList() || page == Page::Text;
  auto title = [&](const std::string &text, uint16_t color = COLOR_WHITE) {
    // Where the rows leave no other place, what went wrong takes the place of the title.
    if (!menu_.problem().empty()) {
      drawCentered(menu_.problem(), FONT_SMALL, LIST_TITLE_BASELINE, COLOR_RED);
    } else if (low && menu_.failed()) {
      drawCentered("Could not save", FONT_LARGE, LIST_TITLE_BASELINE, COLOR_RED);
    } else {
      drawCentered(text, FONT_LARGE, low ? LIST_TITLE_BASELINE : MENU_TITLE_BASELINE, color);
    }
  };
  switch (page) {
    case Page::Closed:
    case Page::Top: title("Settings"); break;
    case Page::PhoneSetup: drawWebSetup(); break;
    case Page::Group: title(ConfigMenu::name(menu_.group())); break;
    case Page::Editor: {
      title(ConfigMenu::name(menu_.edited()), itemColor(menu_.edited()));
      const display::MenuValue v = display::menuValue(menu_.edited(), menu_.editedValue(), unit_);
      // The font of large values has no letters, for `Off`.
      const bool digits = std::isdigit(static_cast<unsigned char>(v.value[0])) != 0;
      drawCentered(v.value, digits ? FONT_VALUE : FONT_HEADING, MENU_VALUE_BASELINE, COLOR_WHITE);
      if (!v.unit.empty()) {
        drawCentered(v.unit, FONT_MEDIUM, MENU_UNIT_BASELINE, COLOR_MUTED);
      }
      break;
    }
    case Page::Choices: title(ConfigMenu::name(menu_.edited())); break;
    case Page::ConfirmReset: {
      title("Reset settings?");
      const bool forgets = menu_.hasAddedNetworks();
      drawCentered(changed.empty() && !forgets ? "Nothing changed on the device" : "Back to dexcom-friend.cfg:", FONT_MEDIUM,
                   90, COLOR_MUTED);
      int16_t baseline = 132;
      for (ConfigMenu::Group group : changed) {
        drawCentered(ConfigMenu::name(group), FONT_LARGE, baseline, COLOR_WHITE);
        baseline += 36;
      }
      if (forgets) {
        drawCentered("Added Wi-Fi networks", FONT_LARGE, baseline, COLOR_WHITE);
      }
      break;
    }
    case Page::Wifi: title("Wi-Fi"); break;
    case Page::Found: title(menu_.isSearching() ? "Searching..." : "Choose a network"); break;
    case Page::Network: {
      title("Wi-Fi network");
      const int16_t y =
          drawWrapped(display::printableName(menu_.networkName()), FONT_LARGE, LINE_LARGE, 100, COLOR_WHITE) + 10;
      drawWrapped(menu_.isNetworkFromFile() ? "From dexcom-friend.cfg. It can only be removed there." : "Added on the device.",
                  FONT_MEDIUM, DETAIL_LINE + 4, y, COLOR_MUTED);
      break;
    }
    case Page::Join: drawJoin(); break;
    case Page::Text:
      title(menu_.textKind() == TextKind::NetworkName ? "Network name"
            : menu_.textKind() == TextKind::Password  ? "Password"
                                                      : "Time zone");
      drawCentered(fitted(display::printableName(menu_.shownText()) + "_", FONT_LARGE, WIDTH - 2 * MARGIN, true),
                   FONT_LARGE, TEXT_BASELINE, COLOR_WHITE);
      break;
  }
  if (menu_.failed() && !low) {
    const char *text = page == Page::ConfirmReset ? "Could not reset"
                       : page == Page::Network    ? "Could not forget"
                                                  : "Could not save";
    drawCentered(text, FONT_MEDIUM, MENU_MESSAGE_BASELINE, COLOR_RED);
  }
}

void GlucoseScreen::drawMenu() {
  if (!ready_) {
    return;
  }
  updateClock();
  using Page = ConfigMenu::Page;
  using Action = ConfigMenu::Action;
  const Page page = menu_.page();
  const bool confirm = page == Page::ConfirmReset;
  const std::vector<ConfigMenu::Button> buttons = menu_.buttons();
  const std::vector<ConfigMenu::Group> changed =
      confirm ? menu_.changedGroups() : std::vector<ConfigMenu::Group>();
  auto activeText = [&](ConfigMenu::Item item) {
    const display::MenuValue v = display::menuValue(item, ConfigMenu::valueOf(menu_.active(), item), unit_);
    return v.unit.empty() ? v.value : v.value + " " + v.unit;
  };

  std::string key = "menu|" + std::to_string(static_cast<int>(page)) + (menu_.failed() ? "|failed" : "");
  if (page == Page::Editor || page == Page::Choices) {
    key += "|" + std::to_string(static_cast<int>(menu_.edited())) + "|" + std::to_string(menu_.editedValue());
  }
  for (const ConfigMenu::Button &b : buttons) {
    if (b.action == Action::Edit) {
      key += "|" + std::to_string(static_cast<int>(b.item)) + "=" + activeText(b.item);
    }
  }
  for (ConfigMenu::Group group : changed) {
    key += "|" + std::to_string(static_cast<int>(group));
  }
  const bool forgets = confirm && menu_.hasAddedNetworks();
  if (forgets) {
    key += "|wifi";
  }
  if (page == Page::PhoneSetup) {
    key += "|" + webSetup_.qrText + "|" + webSetup_.title + "|" + webSetup_.message;
  }
  key += "|" + menu_.problem() + "|" + menu_.networkName() + (menu_.isSearching() ? "|searching" : "");
  if (page == Page::Text) {
    key += "|" + menu_.shownText();
  }
  if (page == Page::Join) {
    key += "|" + std::to_string(static_cast<int>(menu_.joinState())) + menu_.joinReason();
  }
  for (const ConfigMenu::Button &b : buttons) {
    key += "|" + std::to_string(static_cast<int>(b.action)) + ":" + std::to_string(b.choice) + b.label;
  }
  if (key == shownKey_) {
    return;
  }

  canvas_->fillScreen(COLOR_BLACK);
  drawMenuHead(changed);

  for (const ConfigMenu::Button &b : buttons) {
    const bool chosen = b.action == Action::Choose && b.choice == ConfigMenu::valueOf(menu_.active(), b.item);
    canvas_->fillRoundRect(b.x, b.y, b.width, b.height, 14, chosen ? COLOR_CHOSEN : COLOR_BUTTON);
    const int16_t centerX = b.x + b.width / 2;
    const int16_t centerY = b.y + b.height / 2;
    std::string label;
    switch (b.action) {
      case Action::Edit: {
        // The setting's name on the left and its value on the right.
        const std::string value = activeText(b.item);
        const int16_t space = WIDTH - 2 * MENU_TEXT_X - textWidth(ConfigMenu::name(b.item), FONT_LARGE) - 12;
        const uint8_t *valueFont = textWidth(value, FONT_LARGE) <= space ? FONT_LARGE : FONT_MEDIUM;
        const int16_t w = textWidth(value, valueFont);
        canvas_->setFont(FONT_LARGE);
        canvas_->setTextColor(itemColor(b.item));
        canvas_->setCursor(MENU_TEXT_X, centerY + 12);
        canvas_->print(ConfigMenu::name(b.item));
        canvas_->setFont(valueFont);
        canvas_->setCursor(WIDTH - MENU_TEXT_X - w, centerY + 12);
        canvas_->print(value.c_str());
        break;
      }
      case Action::Minus:
      case Action::Plus: {
        const uint16_t color = menu_.canStep(b.action) ? COLOR_WHITE : COLOR_MUTED;
        canvas_->fillRect(centerX - MENU_SIGN / 2, centerY - 3, MENU_SIGN, 6, color);
        if (b.action == Action::Plus) {
          canvas_->fillRect(centerX - 3, centerY - MENU_SIGN / 2, 6, MENU_SIGN, color);
        }
        break;
      }
      case Action::OpenGroup: label = ConfigMenu::name(b.group); break;
      case Action::Choose:
        label = b.item == ConfigMenu::Item::TimeZone && b.choice == ConfigMenu::OTHER_TIME_ZONE
                    ? "Other"
                    : display::menuValue(b.item, b.choice, unit_).value;
        break;
      case Action::More: label = "More"; break;
      case Action::OpenWifi: label = "Wi-Fi"; break;
      case Action::AddNetwork: label = "Add network"; break;
      case Action::OtherNetwork: label = "Other"; break;
      case Action::Forget: label = "Forget"; break;
      case Action::OpenNetwork:
      case Action::PickNetwork: label = display::printableName(b.label); break;
      case Action::Key: label = b.label; break;
      case Action::Back: label = "Back"; break;
      case Action::Cancel: label = "Cancel"; break;
      case Action::Save: label = "Save"; break;
      case Action::Reset: label = "Reset"; break;
      case Action::Close: label = "Close"; break;
      case Action::OpenSetup: label = "Phone setup"; break;
      case Action::None: break;
    }
    if (!label.empty()) {
      const int16_t space = b.width - 16;
      const uint8_t *font = textWidth(label, FONT_LARGE) <= space ? FONT_LARGE : FONT_MEDIUM;
      label = fitted(label, font, space);
      const int16_t w = textWidth(label, font);
      canvas_->setFont(font);
      canvas_->setTextColor(COLOR_WHITE);
      canvas_->setCursor(centerX - w / 2, centerY + 12);
      canvas_->print(label.c_str());
    }
  }
  present(key);
}

void GlucoseScreen::showStatus(const std::string &title, StatusTone titleTone, const std::vector<StatusLine> &lines) {
  if (!ready_) {
    return;
  }
  updateClock();
  std::string key = "status|" + title;
  for (const auto &line : lines) {
    key += "|" + std::to_string(static_cast<int>(line.tone)) + line.text;
  }
  if (key == shownKey_) {
    return;
  }
  canvas_->fillScreen(COLOR_BLACK);
  int16_t y = drawWrapped(title, FONT_LARGE, LINE_LARGE, 56, toneColor(titleTone)) + 6;
  for (const auto &line : lines) {
    y = drawWrapped(line.text, FONT_SMALL, LINE_SMALL, y, toneColor(line.tone)) + 8;
  }
  present(key);
}

void GlucoseScreen::showReading(const GlucoseScreenState &state) {
  if (!ready_) {
    return;
  }
  state_ = state;
  hasState_ = true;
  updateClock();
  dayPart_ = display::dayPart(state.clockSet, state.nowMs, hasZone_ ? &zone_ : nullptr, state.history,
                              adjustable_.nightStartMinute, adjustable_.nightEndMinute);
  const bool graphOnTop = display::graphOnTop(minute_);
  const std::string reminder = reminder_.update(state.clockSet, state.nowMs, state.history);
  // A reminder brings the display back from the idle timeout, but not one turned off by tapping.
  size_t restored;
  if (!reminder.empty() && idle_.isOff() && idle_.touched(millis(), restored)) {
    setBrightnessIndex(restored);
  }
  if (menu_.isOpen()) {
    drawMenu();
    return;
  }
  // Decide what to show first, so an unchanged screen is not redrawn.
  std::string headline;  // replaces the value when there is no current reading
  std::string detail;
  std::string valueText;
  uint16_t valueColor = COLOR_WHITE;
  std::string ageText;
  std::string note;

  if (!state.clockSet) {
    headline = "Waiting for the time";
    detail = "Readings appear once the clock is set";
  } else if (!state.hasReading) {
    headline = "No reading yet";
  } else {
    const int64_t age = state.reading.ageMs(state.nowMs);
    if (display::isStale(age)) {
      headline = "No recent data";
      detail = "Last reading " + display::formatAge(age);
    } else {
      const int16_t value = display::valueInUnit(state.reading, unit_);
      valueText = display::formatValue(value, unit_);
      valueColor = bandColor(display::bandFor(value, adjustable_.thresholds));
      ageText = display::formatAge(age);
      if (state.noNewerReading) {
        note = "Dexcom has no newer reading";
      }
    }
  }

  noEntry_ = display::showsNoEntry(state);
  noEntryVisible_ = blink_.update(millis(), noEntry_);
  const GlucoseTrend trend = valueText.empty() ? GlucoseTrend::None : state.reading.trend;
  // The clock follows the device's clock, so the key changes, and the screen is redrawn, every minute.
  const std::string clock =
      display::clockText(state.clockSet, state.nowMs, hasZone_ ? &zone_ : nullptr, state.history);
  // No graph before the clock is set: its time axis ends at the current time.
  const bool graph = state.clockSet && !state.history.empty();
  std::string key = "reading|" + headline + "|" + detail + "|" + valueText + "|" + std::to_string(valueColor) + "|" +
                    std::to_string(static_cast<int>(trend)) + "|" + clock + "|" + ageText + "|" + reminder + "|" + note + "|" + state.problem + "|" +
                    (state.problemIsFatal ? "!" : "") + (graphOnTop ? "|graph-on-top" : "") +
                    (noEntry_ ? (noEntryVisible_ ? "|no-entry" : "|no-entry-hidden") : "");
  if (graph) {
    // Dots move left as time passes, so the graph is redrawn each minute and whenever the readings change.
    key += "|graph|" + std::to_string(window_) + "|" + std::to_string(state.nowMs / 60000) + "|" + std::to_string(state.history.count) + "|" +
           std::to_string(state.history.readings[0].timestampMs) + "|" +
           std::to_string(state.history.newest().timestampMs);
  }
  if (key == shownKey_) {
    return;
  }

  // A connection problem takes the place of a note.
  const std::string statusText = state.problem.empty() ? note : state.problem;
  const uint16_t statusColor =
      !state.problem.empty() ? (state.problemIsFatal ? COLOR_RED : COLOR_YELLOW) : COLOR_MUTED;
  const size_t statusLines = reminder.empty() ? STATUS_LINES : STATUS_LINES_BELOW_REMINDER;
  const std::vector<std::string> status =
      statusText.empty() ? std::vector<std::string>() : limitedLines(statusText, FONT_SMALL, statusLines);
  const std::vector<std::string> details =
      detail.empty() ? std::vector<std::string>() : limitedLines(detail, FONT_MEDIUM, DETAIL_LINES);

  // Rows of the stack, measured from its top.
  int16_t valueBaseline = 0;
  int16_t ageBaseline = 0;
  int16_t clockBaseline = 0;  // the clock's own row, without a current value
  int16_t headlineBaseline = 0;
  int16_t detailBaseline = 0;
  int16_t height = 0;
  if (!valueText.empty()) {
    valueBaseline = VALUE_HEIGHT;
    ageBaseline = valueBaseline + AGE_GAP + HEADING_ASCENT;
    height = ageBaseline + HEADING_DESCENT;
  } else {
    clockBaseline = HEADING_ASCENT;
    headlineBaseline = clockBaseline + HEADING_DESCENT + CLOCK_ROW_GAP + HEADING_ASCENT;
    height = headlineBaseline + HEADING_DESCENT;
    if (!details.empty()) {
      detailBaseline = height + DETAIL_GAP + DETAIL_ASCENT;
      height = detailBaseline + static_cast<int16_t>(details.size() - 1) * DETAIL_LINE + DETAIL_DESCENT;
    }
  }
  // The status area: a reminder on its first line, then a problem or note.
  const int16_t reminderBaseline = height + REMINDER_GAP + DETAIL_ASCENT;
  const int16_t statusBaseline =
      reminder.empty() ? height + STATUS_GAP + STATUS_ASCENT : reminderBaseline + STATUS_LINE;
  if (!reminder.empty()) {
    height = reminderBaseline + DETAIL_DESCENT;
  }
  if (!status.empty()) {
    height = statusBaseline + static_cast<int16_t>(status.size() - 1) * STATUS_LINE + STATUS_DESCENT;
  }
  const int16_t top = graphOnTop ? HALF + CONTENT_GAP : HALF - CONTENT_GAP - height;
  const int16_t graphTop = graphOnTop ? 0 : HALF;

  canvas_->fillScreen(COLOR_BLACK);
  valueArea_ = {};
  if (!valueText.empty()) {
    // The font leaves up to 19 px before a digit, most before a `1`. Without taking that off, the value would run
    // into the gap before the arrow.
    int16_t valueLeft;
    const int16_t valueWidth = textWidth(valueText, FONT_VALUE, &valueLeft);
    // The sign keeps its space while it is hidden, so the value does not move.
    const int16_t trendWidth = noEntry_ ? ARROW_BOX : trendBoxWidth(trend);
    const int16_t total = valueWidth + (trendWidth > 0 ? ARROW_GAP + trendWidth : 0);
    const int16_t x = (WIDTH - total) / 2;
    valueArea_ = {x, top, total, VALUE_HEIGHT};
    canvas_->setFont(FONT_VALUE);
    canvas_->setTextColor(valueColor);
    canvas_->setCursor(x - valueLeft, top + valueBaseline);
    canvas_->print(valueText.c_str());
    const int16_t trendX = x + valueWidth + ARROW_GAP;
    const int16_t trendY = top + valueBaseline - VALUE_HEIGHT / 2;
    if (noEntryVisible_) {
      drawNoEntry(trendX, trendY);
    } else if (!noEntry_ && trendWidth > 0) {
      drawTrend(trend, trendX, trendY, valueColor);
    }
    // The age row: the clock, a gap and the age, centred together.
    const int16_t clockWidth = textWidth(clock, FONT_HEADING);
    const int16_t rowX = (WIDTH - (clockWidth + CLOCK_GAP + textWidth(ageText, FONT_HEADING))) / 2;
    canvas_->setFont(FONT_HEADING);
    canvas_->setTextColor(COLOR_MUTED);
    canvas_->setCursor(rowX, top + ageBaseline);
    canvas_->print(clock.c_str());
    canvas_->setTextColor(COLOR_WHITE);
    canvas_->setCursor(rowX + clockWidth + CLOCK_GAP, top + ageBaseline);
    canvas_->print(ageText.c_str());
  } else {
    drawCentered(clock, FONT_HEADING, top + clockBaseline, COLOR_MUTED);
    drawCentered(headline, FONT_HEADING, top + headlineBaseline, COLOR_WHITE);
    for (size_t n = 0; n < details.size(); ++n) {
      drawCentered(details[n], FONT_MEDIUM, top + detailBaseline + static_cast<int16_t>(n) * DETAIL_LINE, COLOR_MUTED);
    }
  }
  if (!reminder.empty()) {
    drawCentered(reminder, FONT_MEDIUM, top + reminderBaseline, valueColor);
  }
  canvas_->setFont(FONT_SMALL);
  canvas_->setTextColor(statusColor);
  for (size_t n = 0; n < status.size(); ++n) {
    canvas_->setCursor(MARGIN, top + statusBaseline + static_cast<int16_t>(n) * STATUS_LINE);
    canvas_->print(status[n].c_str());
  }
  shownGraphOnTop_ = graphOnTop;
  if (!reminder.empty()) {
    drawReminderButton(display::ReminderButton::Snooze, "Snooze", std::to_string(reminder_.snoozeMinutes()) + " min",
                       graphOnTop);
    drawReminderButton(display::ReminderButton::Ignore, "Ignore", "", graphOnTop);
  } else if (graph) {
    drawGraph(state.history, state.nowMs, graphTop + GRAPH_PAD, graphTop + HALF - GRAPH_PAD);
  }
  present(key);
}

#endif
