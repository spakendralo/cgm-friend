// Host tests for the configuration menu: pio test -e native
#include <unity.h>

#include "../../src/menu/menu.h"

namespace {

using Action = ConfigMenu::Action;
using Page = ConfigMenu::Page;
using Threshold = ConfigMenu::Threshold;
using Kind = ConfigMenu::Request::Kind;

const Settings::Thresholds MGDL = Settings::defaultThresholds(GlucoseUnit::MgDl);   // 54, 70, 180, 250
const Settings::Thresholds MMOL = Settings::defaultThresholds(GlucoseUnit::MmolL);  // 3,0 3,9 10,0 13,9
const Settings::Thresholds FILE_MGDL = {50, 75, 170, 240};

uint32_t now = 0;

ConfigMenu openMenu(GlucoseUnit unit = GlucoseUnit::MgDl, const Settings::Thresholds &active = MGDL) {
  now = 1000;
  ConfigMenu menu;
  menu.begin(unit, active, FILE_MGDL);
  menu.open(now);
  return menu;
}

ConfigMenu::Button find(const ConfigMenu &menu, Action action, Threshold threshold = Threshold::VeryHigh) {
  for (const auto &b : menu.buttons()) {
    if (b.action == action && (action != Action::Edit || b.threshold == threshold)) {
      return b;
    }
  }
  TEST_FAIL_MESSAGE("no such button");
  return {};
}

// Holds the middle of a button for `ms`, polled every 20 ms, then lifts.
void hold(ConfigMenu &menu, const ConfigMenu::Button &b, uint32_t ms) {
  const int16_t x = b.x + b.width / 2;
  const int16_t y = b.y + b.height / 2;
  for (uint32_t t = 0; t <= ms; t += 20) {
    menu.press(now, x, y, false);
    now += 20;
  }
  menu.release(now, true);
}

void tap(ConfigMenu &menu, Action action, Threshold threshold = Threshold::VeryHigh) {
  hold(menu, find(menu, action, threshold), 60);
}

void assertPage(Page expected, const ConfigMenu &menu) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(menu.page()));
}

void assertRequest(Kind expected, const ConfigMenu::Request &request) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(request.kind));
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_list_shows_highest_first_and_closes() {
  ConfigMenu menu = openMenu();
  assertPage(Page::List, menu);
  const auto buttons = menu.buttons();
  TEST_ASSERT_EQUAL(6, buttons.size());
  const int16_t values[] = {250, 180, 70, 54};
  for (size_t i = 0; i < 4; ++i) {
    TEST_ASSERT_EQUAL(values[i], ConfigMenu::valueOf(menu.active(), buttons[i].threshold));
  }
  tap(menu, Action::Close);
  TEST_ASSERT_FALSE(menu.isOpen());
}

// Scenario: change a threshold
void test_change_a_threshold() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::High);
  assertPage(Page::Editor, menu);
  TEST_ASSERT_EQUAL(180, menu.editedValue());
  tap(menu, Action::Plus);
  tap(menu, Action::Plus);
  tap(menu, Action::Save);
  const auto request = menu.takeRequest();
  assertRequest(Kind::Store, request);
  TEST_ASSERT_EQUAL(182, request.thresholds.high);
  TEST_ASSERT_EQUAL(250, request.thresholds.veryHigh);
  TEST_ASSERT_EQUAL(70, request.thresholds.low);
  TEST_ASSERT_EQUAL(54, request.thresholds.urgentLow);
  assertRequest(Kind::None, menu.takeRequest());
  menu.setThresholds(request.thresholds);
  assertPage(Page::List, menu);
  TEST_ASSERT_EQUAL(182, menu.active().high);
}

// Scenario: cancel a change
void test_cancel_a_change() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::High);
  tap(menu, Action::Minus);
  TEST_ASSERT_EQUAL(179, menu.editedValue());
  tap(menu, Action::Cancel);
  assertPage(Page::List, menu);
  assertRequest(Kind::None, menu.takeRequest());
  TEST_ASSERT_EQUAL(180, menu.active().high);
}

void test_save_without_a_change_stores_nothing() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::Low);
  tap(menu, Action::Save);
  assertPage(Page::List, menu);
  assertRequest(Kind::None, menu.takeRequest());
}

// Scenario: value stops at its neighbour
void test_value_stops_at_neighbours_and_range() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::VeryLow);
  hold(menu, find(menu, Action::Plus), 5000);
  TEST_ASSERT_EQUAL(69, menu.editedValue());
  TEST_ASSERT_FALSE(menu.canStep(Action::Plus));
  hold(menu, find(menu, Action::Minus), 10000);
  TEST_ASSERT_EQUAL(40, menu.editedValue());
  tap(menu, Action::Cancel);
  tap(menu, Action::Edit, Threshold::VeryHigh);
  hold(menu, find(menu, Action::Plus), 30000);
  TEST_ASSERT_EQUAL(400, menu.editedValue());

  menu = openMenu(GlucoseUnit::MmolL, MMOL);
  tap(menu, Action::Edit, Threshold::VeryLow);
  tap(menu, Action::Minus);
  TEST_ASSERT_EQUAL(29, menu.editedValue());
  hold(menu, find(menu, Action::Minus), 5000);
  TEST_ASSERT_EQUAL(22, menu.editedValue());
  tap(menu, Action::Cancel);
  tap(menu, Action::Edit, Threshold::VeryHigh);
  hold(menu, find(menu, Action::Plus), 15000);
  TEST_ASSERT_EQUAL(222, menu.editedValue());
}

// Scenario: hold to repeat
void test_hold_repeats() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::High);
  hold(menu, find(menu, Action::Plus), 1500);
  TEST_ASSERT_INT_WITHIN(1, 190, menu.editedValue());
}

void test_repeating_ends_when_the_finger_leaves_the_button() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::High);
  const auto plus = find(menu, Action::Plus);
  const int16_t x = plus.x + 20;
  const int16_t y = plus.y + 20;
  menu.press(now, x, y, false);
  menu.press(now + 500, x, y, false);
  TEST_ASSERT_EQUAL(181, menu.editedValue());
  menu.press(now + 600, x, plus.y - 20, false);
  menu.press(now + 2000, x, y, false);
  menu.release(now + 2020, true);
  TEST_ASSERT_EQUAL(181, menu.editedValue());
}

void test_a_stall_does_not_cause_a_burst() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::High);
  const auto plus = find(menu, Action::Plus);
  menu.press(now, plus.x + 5, plus.y + 5, false);
  for (uint32_t t = 2000; t < 2100; t += 20) {
    menu.press(now + t, plus.x + 5, plus.y + 5, false);
  }
  TEST_ASSERT_EQUAL(181, menu.editedValue());
}

void test_hold_and_timeout_survive_a_millis_wrap() {
  ConfigMenu menu = openMenu();
  now = UINT32_MAX - 700;
  menu.open(now);
  tap(menu, Action::Edit, Threshold::High);
  hold(menu, find(menu, Action::Plus), 1500);
  TEST_ASSERT_INT_WITHIN(1, 190, menu.editedValue());

  now = UINT32_MAX - 1000;
  menu.open(now);
  menu.poll(now + 59999);
  TEST_ASSERT_TRUE(menu.isOpen());
  menu.poll(now + 60000);
  TEST_ASSERT_FALSE(menu.isOpen());
}

// Scenario: reset needs confirmation
void test_reset_needs_confirmation() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Reset);
  assertPage(Page::ConfirmReset, menu);
  assertRequest(Kind::None, menu.takeRequest());
  tap(menu, Action::Cancel);
  assertPage(Page::List, menu);
  assertRequest(Kind::None, menu.takeRequest());
  tap(menu, Action::Reset);
  tap(menu, Action::Reset);
  assertRequest(Kind::Clear, menu.takeRequest());
  menu.setThresholds(menu.fileThresholds());
  assertPage(Page::List, menu);
  TEST_ASSERT_EQUAL(170, menu.active().high);
}

void test_failed_request_stays_on_its_page() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::High);
  tap(menu, Action::Plus);
  tap(menu, Action::Save);
  assertRequest(Kind::Store, menu.takeRequest());
  menu.requestFailed();
  assertPage(Page::Editor, menu);
  TEST_ASSERT_TRUE(menu.failed());
  TEST_ASSERT_EQUAL(181, menu.editedValue());
  TEST_ASSERT_EQUAL(180, menu.active().high);
  tap(menu, Action::Save);  // another try
  TEST_ASSERT_FALSE(menu.failed());
  assertRequest(Kind::Store, menu.takeRequest());
}

// Scenario: menu left open
void test_timeout_drops_an_unsaved_change() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Edit, Threshold::High);
  tap(menu, Action::Plus);
  const uint32_t last = now;
  menu.poll(last + 59999);
  assertPage(Page::Editor, menu);
  menu.poll(last + 60000);
  TEST_ASSERT_FALSE(menu.isOpen());
  assertRequest(Kind::None, menu.takeRequest());
  menu.open(last + 60000);
  TEST_ASSERT_EQUAL(180, menu.active().high);
}

void test_other_touches_do_nothing_but_restart_the_timeout() {
  ConfigMenu menu = openMenu();
  const auto row = find(menu, Action::Edit, Threshold::High);
  // A swipe or two fingers, from the display's judgement of the touch.
  menu.press(50000, row.x + 5, row.y + 5, false);
  menu.release(50100, false);
  assertPage(Page::List, menu);
  // It ends on another row.
  menu.press(50200, row.x + 5, row.y + 5, false);
  menu.press(50300, row.x + 5, row.y + 5 + row.height + 8, false);
  menu.release(50400, true);
  assertPage(Page::List, menu);
  // Beside the buttons.
  menu.press(50500, 100, 10, false);
  menu.release(50600, true);
  assertPage(Page::List, menu);
  menu.poll(50600 + 59999);
  TEST_ASSERT_TRUE(menu.isOpen());

  tap(menu, Action::Edit, Threshold::High);
  const auto plus = find(menu, Action::Plus);
  menu.press(now, plus.x + 5, plus.y + 5, true);
  menu.press(now + 2000, plus.x + 5, plus.y + 5, true);
  menu.release(now + 2020, false);
  TEST_ASSERT_EQUAL(180, menu.editedValue());
}

void test_buttons_are_large_apart_and_inside_the_panel_at_every_drift() {
  ConfigMenu menu = openMenu();
  for (int page = 0; page < 3; ++page) {
    if (page == 1) {
      tap(menu, Action::Edit, Threshold::High);
    }
    if (page == 2) {
      tap(menu, Action::Cancel);
      tap(menu, Action::Reset);
    }
    const auto all = menu.buttons();
    for (size_t i = 0; i < all.size(); ++i) {
      const auto &a = all[i];
      TEST_ASSERT_TRUE(a.width >= 160 && a.height >= 60);
      TEST_ASSERT_TRUE(a.x >= 4 && a.x + a.width <= 364 && a.y >= 4 && a.y + a.height <= 444);
      for (size_t j = i + 1; j < all.size(); ++j) {
        const auto &b = all[j];
        TEST_ASSERT_TRUE(a.x + a.width + 8 <= b.x || b.x + b.width + 8 <= a.x || a.y + a.height + 8 <= b.y ||
                         b.y + b.height + 8 <= a.y);
      }
    }
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_list_shows_highest_first_and_closes);
  RUN_TEST(test_change_a_threshold);
  RUN_TEST(test_cancel_a_change);
  RUN_TEST(test_save_without_a_change_stores_nothing);
  RUN_TEST(test_value_stops_at_neighbours_and_range);
  RUN_TEST(test_hold_repeats);
  RUN_TEST(test_repeating_ends_when_the_finger_leaves_the_button);
  RUN_TEST(test_a_stall_does_not_cause_a_burst);
  RUN_TEST(test_hold_and_timeout_survive_a_millis_wrap);
  RUN_TEST(test_reset_needs_confirmation);
  RUN_TEST(test_failed_request_stays_on_its_page);
  RUN_TEST(test_timeout_drops_an_unsaved_change);
  RUN_TEST(test_other_touches_do_nothing_but_restart_the_timeout);
  RUN_TEST(test_buttons_are_large_apart_and_inside_the_panel_at_every_drift);
  return UNITY_END();
}
