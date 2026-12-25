#include "display.h"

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

namespace {

// A reading this far in the future is taken as a small clock difference and placed at now.
constexpr int64_t FUTURE_TOLERANCE_MS = 5LL * 60 * 1000;

bool inWindow(int64_t timestampMs, int64_t nowMs) {
  return timestampMs >= nowMs - GRAPH_WINDOW_MS && timestampMs <= nowMs + FUTURE_TOLERANCE_MS;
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

bool graphX(int64_t timestampMs, int64_t nowMs, int16_t width, int16_t &x) {
  if (!inWindow(timestampMs, nowMs) || width < 2) {
    return false;
  }
  const int64_t sinceStart = (timestampMs > nowMs ? nowMs : timestampMs) - (nowMs - GRAPH_WINDOW_MS);
  x = static_cast<int16_t>((sinceStart * (width - 1) + GRAPH_WINDOW_MS / 2) / GRAPH_WINDOW_MS);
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

}  // namespace display

#ifdef ARDUINO

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <TouchDrvCST.hpp>
#include <Wire.h>

#include <algorithm>
#include <cmath>
#include <functional>

// U8g2 font data, from the U8g2 library's C sources.
extern "C" {
extern const uint8_t u8g2_font_logisoso92_tn[];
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
constexpr int16_t WIDTH = 368;
constexpr int16_t HEIGHT = 448;
constexpr uint8_t COL_OFFSET = 16;

constexpr int16_t MARGIN = 16;
constexpr uint32_t TOUCH_POLL_MS = 20;

const uint8_t *const FONT_VALUE = u8g2_font_logisoso92_tn;
const uint8_t *const FONT_LARGE = u8g2_font_helvB24_tr;
const uint8_t *const FONT_MEDIUM = u8g2_font_helvR18_tr;
const uint8_t *const FONT_SMALL = u8g2_font_helvR14_tr;
constexpr int16_t LINE_LARGE = 32;
constexpr int16_t LINE_SMALL = 22;

// Layout of the glucose screen: value and age in the upper part, the graph below, the status line at the bottom.
constexpr int16_t VALUE_BASELINE = 112;
constexpr int16_t VALUE_HEIGHT = 92;
constexpr int16_t ARROW_GAP = 18;
constexpr int16_t ARROW_BOX = 70;
constexpr int16_t DOUBLE_ARROW_BOX = 104;
constexpr int16_t AGE_BASELINE = 156;
constexpr int16_t NOTE_BASELINE = 182;
constexpr int16_t HEADLINE_BASELINE = 100;
constexpr int16_t DETAIL_BASELINE = 140;
constexpr int16_t BOTTOM_MARGIN = 14;

// The graph. It reaches down to the status line, or close to the bottom edge when there is none.
constexpr int16_t GRAPH_TOP = 194;
constexpr int16_t GRAPH_BOTTOM_MAX = HEIGHT - 18;
constexpr int16_t GRAPH_SIDE = 8;          // the graph is wider than the text margins
constexpr int16_t GRAPH_LABEL_GAP = 4;     // between the graph and its threshold labels
constexpr int16_t STATUS_ASCENT = 15;      // height of FONT_SMALL above its baseline
constexpr int16_t STATUS_GAP = 10;         // between the graph and the status line
constexpr int16_t DOT_RADIUS = 3;
constexpr int16_t RING_RADIUS = 5;
constexpr int16_t DOT_INSET = RING_RADIUS + 1;  // keeps every dot and the ring inside the graph

constexpr uint16_t COLOR_BLACK = RGB565_BLACK;
constexpr uint16_t COLOR_WHITE = RGB565_WHITE;
constexpr uint16_t COLOR_MUTED = RGB565(150, 150, 150);
constexpr uint16_t COLOR_RED = RGB565(255, 40, 40);
constexpr uint16_t COLOR_ORANGE = RGB565(255, 140, 0);
constexpr uint16_t COLOR_GREEN = RGB565(40, 220, 60);
constexpr uint16_t COLOR_YELLOW = RGB565(255, 230, 0);
constexpr uint16_t COLOR_MAGENTA = RGB565(255, 60, 255);
constexpr uint16_t COLOR_CYAN = RGB565(80, 210, 255);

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

void GlucoseScreen::applySettings(const Settings &settings) {
  unit_ = settings.unit;
  thresholds_ = settings.thresholds;
  setBrightnessIndex(display::brightnessStart(settings.brightness));
  shownKey_.clear();
}

void GlucoseScreen::setBrightnessIndex(size_t index) {
  brightnessIndex_ = index;
  if (ready_) {
    panel_->setBrightness(display::BRIGHTNESS_LEVELS[index]);
  }
}

void GlucoseScreen::poll() {
  if (!touchReady_ || millis() - lastTouchPollMs_ < TOUCH_POLL_MS) {
    return;
  }
  lastTouchPollMs_ = millis();
  const bool pressed = touch.getTouchPoints().hasPoints();
  if (pressed && !wasPressed_) {
    setBrightnessIndex(display::nextBrightness(brightnessIndex_));
  }
  wasPressed_ = pressed;
}

int16_t GlucoseScreen::textWidth(const std::string &text, const uint8_t *font) {
  canvas_->setFont(font);
  canvas_->setTextSize(1);
  int16_t x1, y1;
  uint16_t w, h;
  canvas_->getTextBounds(text.c_str(), 0, 0, &x1, &y1, &w, &h);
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

int16_t GlucoseScreen::graphRowFor(int16_t value, const display::GraphScale &scale, int16_t bottom) {
  return GRAPH_TOP + DOT_INSET + display::graphY(value, scale, bottom - GRAPH_TOP - 2 * DOT_INSET);
}

void GlucoseScreen::drawGraph(const GlucoseHistory &history, int64_t nowMs, int16_t bottom) {
  const display::GraphScale scale = display::graphScale(unit_, thresholds_);
  const std::string highLabel = display::formatValue(thresholds_.high, unit_);
  const std::string lowLabel = display::formatValue(thresholds_.low, unit_);
  const int16_t labelWidth = std::max(textWidth(highLabel, FONT_SMALL), textWidth(lowLabel, FONT_SMALL));
  const int16_t left = GRAPH_SIDE;
  const int16_t right = WIDTH - GRAPH_SIDE - labelWidth - GRAPH_LABEL_GAP;
  const int16_t width = right - left;

  // A zone boundary at a threshold; a threshold beyond the scale puts it at the graph's edge.
  auto boundary = [&](int16_t threshold) -> int16_t {
    if (threshold >= scale.top) {
      return GRAPH_TOP;
    }
    if (threshold <= scale.bottom) {
      return bottom;
    }
    return graphRowFor(threshold, scale, bottom);
  };
  const int16_t yVeryHigh = boundary(thresholds_.veryHigh);
  const int16_t yHigh = boundary(thresholds_.high);
  const int16_t yLow = boundary(thresholds_.low);
  const int16_t yUrgentLow = boundary(thresholds_.urgentLow);
  auto zone = [&](int16_t from, int16_t to, GlucoseBand band) {
    if (to > from) {
      canvas_->fillRect(left, from, width, to - from, zoneColor(band));
    }
  };
  zone(GRAPH_TOP, yVeryHigh, GlucoseBand::VeryHigh);
  zone(yVeryHigh, yHigh, GlucoseBand::High);
  zone(yHigh, yLow, GlucoseBand::InRange);
  zone(yLow, yUrgentLow, GlucoseBand::Low);
  zone(yUrgentLow, bottom, GlucoseBand::UrgentLow);

  // The low and high lines, labelled with their values right of the graph.
  auto line = [&](int16_t threshold, const std::string &label, uint16_t color) {
    const int16_t y = graphRowFor(threshold, scale, bottom);
    canvas_->fillRect(left, y - 1, width, 2, color);
    canvas_->setFont(FONT_SMALL);
    canvas_->setTextColor(color);
    canvas_->setCursor(right + GRAPH_LABEL_GAP, y + 7);
    canvas_->print(label.c_str());
  };
  line(thresholds_.high, highLabel, COLOR_YELLOW);
  line(thresholds_.low, lowLabel, COLOR_ORANGE);

  canvas_->setFont(FONT_SMALL);
  canvas_->setTextColor(COLOR_MUTED);
  canvas_->setCursor(left + 6, GRAPH_TOP + 18);
  canvas_->print("3H");

  // One dot per reading at its own time; nothing joins them, so a missing reading leaves a gap.
  const int16_t dotsWidth = width - 2 * DOT_INSET;
  for (size_t i = 0; i < history.count; ++i) {
    const GlucoseReading &r = history.readings[i];
    int16_t x;
    if (!display::graphX(r.timestampMs, nowMs, dotsWidth, x)) {
      continue;
    }
    x += left + DOT_INSET;
    const int16_t y = graphRowFor(display::valueInUnit(r, unit_), scale, bottom);
    if (i + 1 == history.count) {
      canvas_->drawCircle(x, y, RING_RADIUS, COLOR_WHITE);
      canvas_->drawCircle(x, y, RING_RADIUS - 1, COLOR_WHITE);
    } else {
      canvas_->fillCircle(x, y, DOT_RADIUS, COLOR_WHITE);
    }
  }
}

void GlucoseScreen::flushIfChanged(const std::string &key) {
  shownKey_ = key;
  canvas_->flush();
}

void GlucoseScreen::showStatus(const std::string &title, StatusTone titleTone, const std::vector<StatusLine> &lines) {
  if (!ready_) {
    return;
  }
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
  flushIfChanged(key);
}

void GlucoseScreen::showReading(const GlucoseScreenState &state) {
  if (!ready_) {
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
      valueColor = bandColor(display::bandFor(value, thresholds_));
      ageText = display::formatAge(age);
      if (state.noNewerReading) {
        note = "Dexcom has no newer reading";
      }
    }
  }

  const GlucoseTrend trend = valueText.empty() ? GlucoseTrend::None : state.reading.trend;
  // No graph before the clock is set: its time axis ends at the current time.
  const bool graph = state.clockSet && !state.history.empty();
  std::string key = "reading|" + headline + "|" + detail + "|" + valueText + "|" + std::to_string(valueColor) + "|" +
                    std::to_string(static_cast<int>(trend)) + "|" + ageText + "|" + note + "|" + state.problem + "|" +
                    (state.problemIsFatal ? "!" : "");
  if (graph) {
    // Dots move left as time passes, so the graph is redrawn each minute and whenever the readings change.
    key += "|graph|" + std::to_string(state.nowMs / 60000) + "|" + std::to_string(state.history.count) + "|" +
           std::to_string(state.history.readings[0].timestampMs) + "|" +
           std::to_string(state.history.newest().timestampMs);
  }
  if (key == shownKey_) {
    return;
  }

  canvas_->fillScreen(COLOR_BLACK);
  if (!valueText.empty()) {
    const int16_t valueWidth = textWidth(valueText, FONT_VALUE);
    const int16_t trendWidth = trendBoxWidth(trend);
    const int16_t total = valueWidth + (trendWidth > 0 ? ARROW_GAP + trendWidth : 0);
    const int16_t x = (WIDTH - total) / 2;
    canvas_->setFont(FONT_VALUE);
    canvas_->setTextColor(valueColor);
    canvas_->setCursor(x, VALUE_BASELINE);
    canvas_->print(valueText.c_str());
    if (trendWidth > 0) {
      drawTrend(trend, x + valueWidth + ARROW_GAP, VALUE_BASELINE - VALUE_HEIGHT / 2, valueColor);
    }
    drawCentered(ageText, FONT_LARGE, AGE_BASELINE, COLOR_WHITE);
    if (!note.empty()) {
      drawCentered(note, FONT_SMALL, NOTE_BASELINE, COLOR_MUTED);
    }
  } else {
    drawCentered(headline, FONT_LARGE, HEADLINE_BASELINE, COLOR_WHITE);
    if (!detail.empty()) {
      drawCentered(detail, FONT_MEDIUM, DETAIL_BASELINE, COLOR_MUTED);
    }
  }
  // The status line sits at the bottom; the graph takes the space above it.
  int16_t graphBottom = GRAPH_BOTTOM_MAX;
  if (!state.problem.empty()) {
    const auto lines = wrapLines(
        state.problem, [&](const std::string &s) { return textWidth(s, FONT_SMALL); }, WIDTH - 2 * MARGIN);
    const int16_t top = HEIGHT - BOTTOM_MARGIN - static_cast<int16_t>(lines.size() - 1) * LINE_SMALL;
    drawWrapped(state.problem, FONT_SMALL, LINE_SMALL, top, state.problemIsFatal ? COLOR_RED : COLOR_YELLOW);
    graphBottom = top - STATUS_ASCENT - STATUS_GAP;
  }
  if (graph && graphBottom - GRAPH_TOP > 4 * DOT_INSET) {
    drawGraph(state.history, state.nowMs, graphBottom);
  }
  flushIfChanged(key);
}

#endif
