// Host tests for the configuration menu: pio test -e native
#include <unity.h>

#include "../../src/menu/menu.h"

namespace {

using Action = ConfigMenu::Action;
using Page = ConfigMenu::Page;
using Item = ConfigMenu::Item;
using Group = ConfigMenu::Group;
using Kind = ConfigMenu::Request::Kind;

// The defaults: 54, 70, 180, 250 mg/dL, or 3,0 3,9 10,0 13,9 mmol/L.
Settings::Adjustable defaults(GlucoseUnit unit = GlucoseUnit::MgDl) {
  Settings s;
  s.thresholds = Settings::defaultThresholds(unit);
  return s.adjustable();
}

// A file whose thresholds differ from the defaults.
Settings::Adjustable fileValues() {
  Settings::Adjustable file = defaults();
  file.thresholds = {50, 75, 170, 240};
  return file;
}

uint32_t now = 0;

ConfigMenu openMenu(const Settings::Adjustable &active = defaults(), GlucoseUnit unit = GlucoseUnit::MgDl) {
  now = 1000;
  ConfigMenu menu;
  menu.begin(unit, active, fileValues());
  menu.open(now);
  return menu;
}

ConfigMenu::Button findButton(const ConfigMenu &menu, const ConfigMenu::Button &wanted) {
  for (const auto &b : menu.buttons()) {
    if (b.action == wanted.action && b.group == wanted.group && b.item == wanted.item && b.choice == wanted.choice) {
      return b;
    }
  }
  TEST_FAIL_MESSAGE("no such button");
  return {};
}

ConfigMenu::Button find(const ConfigMenu &menu, Action action) {
  ConfigMenu::Button wanted;
  wanted.action = action;
  return findButton(menu, wanted);
}

ConfigMenu::Button find(const ConfigMenu &menu, Item item) {
  ConfigMenu::Button wanted;
  wanted.action = Action::Edit;
  wanted.item = item;
  return findButton(menu, wanted);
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

void tap(ConfigMenu &menu, Action action) { hold(menu, find(menu, action), 60); }

void tap(ConfigMenu &menu, Item item) { hold(menu, find(menu, item), 60); }

void tap(ConfigMenu &menu, Group group) {
  ConfigMenu::Button wanted;
  wanted.action = Action::OpenGroup;
  wanted.group = group;
  hold(menu, findButton(menu, wanted), 60);
}

void choose(ConfigMenu &menu, int choice) {
  ConfigMenu::Button wanted;
  wanted.action = Action::Choose;
  wanted.item = menu.edited();
  wanted.choice = static_cast<int16_t>(choice);
  hold(menu, findButton(menu, wanted), 60);
}

// A menu opened at the page of a group.
ConfigMenu openGroup(Group group, const Settings::Adjustable &active = defaults(),
                     GlucoseUnit unit = GlucoseUnit::MgDl) {
  ConfigMenu menu = openMenu(active, unit);
  tap(menu, group);
  return menu;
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

void test_top_page_lists_the_groups_and_closes() {
  ConfigMenu menu = openMenu();
  assertPage(Page::Top, menu);
  const auto buttons = menu.buttons();
  TEST_ASSERT_EQUAL(7, buttons.size());
  const char *names[] = {"Thresholds", "Reminders", "Display", "Night & idle"};
  for (size_t i = 0; i < 4; ++i) {
    TEST_ASSERT_EQUAL_STRING(names[i], ConfigMenu::name(buttons[i].group));
  }
  tap(menu, Action::Close);
  TEST_ASSERT_FALSE(menu.isOpen());
}

void test_group_pages_list_their_settings_and_go_back() {
  ConfigMenu menu = openMenu();
  const size_t counts[] = {4, 3, 2, 3};
  for (size_t i = 0; i < 4; ++i) {
    tap(menu, Settings::GROUPS[i]);
    assertPage(Page::Group, menu);
    TEST_ASSERT_EQUAL(counts[i] + 1, menu.buttons().size());
    tap(menu, Action::Back);
    assertPage(Page::Top, menu);
  }
  tap(menu, Group::Thresholds);
  const auto buttons = menu.buttons();
  const int16_t values[] = {250, 180, 70, 54};
  for (size_t i = 0; i < 4; ++i) {
    TEST_ASSERT_EQUAL(values[i], ConfigMenu::valueOf(menu.active(), buttons[i].item));
  }
}

// Scenario: change a threshold
void test_change_a_threshold() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::High);
  assertPage(Page::Editor, menu);
  TEST_ASSERT_EQUAL(180, menu.editedValue());
  tap(menu, Action::Plus);
  tap(menu, Action::Plus);
  tap(menu, Action::Save);
  const auto request = menu.takeRequest();
  assertRequest(Kind::Store, request);
  TEST_ASSERT_EQUAL(182, request.values.thresholds.high);
  TEST_ASSERT_EQUAL(250, request.values.thresholds.veryHigh);
  TEST_ASSERT_EQUAL(70, request.values.thresholds.low);
  TEST_ASSERT_EQUAL(54, request.values.thresholds.urgentLow);
  assertRequest(Kind::None, menu.takeRequest());
  menu.setActive(request.values);
  assertPage(Page::Group, menu);
  TEST_ASSERT_EQUAL(182, menu.active().thresholds.high);
}

// Scenario: cancel a change
void test_cancel_a_change() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::High);
  tap(menu, Action::Minus);
  TEST_ASSERT_EQUAL(179, menu.editedValue());
  tap(menu, Action::Cancel);
  assertPage(Page::Group, menu);
  assertRequest(Kind::None, menu.takeRequest());
  TEST_ASSERT_EQUAL(180, menu.active().thresholds.high);
}

void test_save_without_a_change_stores_nothing() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::Low);
  tap(menu, Action::Save);
  assertPage(Page::Group, menu);
  assertRequest(Kind::None, menu.takeRequest());
}

// Scenario: value stops at its neighbour
void test_value_stops_at_neighbours_and_range() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::VeryLow);
  hold(menu, find(menu, Action::Plus), 5000);
  TEST_ASSERT_EQUAL(69, menu.editedValue());
  TEST_ASSERT_FALSE(menu.canStep(Action::Plus));
  hold(menu, find(menu, Action::Minus), 10000);
  TEST_ASSERT_EQUAL(40, menu.editedValue());
  tap(menu, Action::Cancel);
  tap(menu, Item::VeryHigh);
  hold(menu, find(menu, Action::Plus), 30000);
  TEST_ASSERT_EQUAL(400, menu.editedValue());

  menu = openGroup(Group::Thresholds, defaults(GlucoseUnit::MmolL), GlucoseUnit::MmolL);
  tap(menu, Item::VeryLow);
  tap(menu, Action::Minus);
  TEST_ASSERT_EQUAL(29, menu.editedValue());
  hold(menu, find(menu, Action::Minus), 5000);
  TEST_ASSERT_EQUAL(22, menu.editedValue());
  tap(menu, Action::Cancel);
  tap(menu, Item::VeryHigh);
  hold(menu, find(menu, Action::Plus), 15000);
  TEST_ASSERT_EQUAL(222, menu.editedValue());
}

// Scenario: hold to repeat
void test_hold_repeats() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::High);
  hold(menu, find(menu, Action::Plus), 1500);
  TEST_ASSERT_INT_WITHIN(1, 190, menu.editedValue());
}

void test_repeating_ends_when_the_finger_leaves_the_button() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::High);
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
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::High);
  const auto plus = find(menu, Action::Plus);
  menu.press(now, plus.x + 5, plus.y + 5, false);
  for (uint32_t t = 2000; t < 2100; t += 20) {
    menu.press(now + t, plus.x + 5, plus.y + 5, false);
  }
  TEST_ASSERT_EQUAL(181, menu.editedValue());
}

void test_hold_and_timeout_survive_a_millis_wrap() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::High);
  now = UINT32_MAX - 700;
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
void test_reset_needs_confirmation_and_names_changed_groups() {
  Settings::Adjustable active = defaults();  // its thresholds differ from the file's
  active.nightStartMinute = 23 * 60;
  ConfigMenu menu = openMenu(active);
  tap(menu, Action::Reset);
  assertPage(Page::ConfirmReset, menu);
  const auto changed = menu.changedGroups();
  TEST_ASSERT_EQUAL(2, changed.size());
  TEST_ASSERT_EQUAL_STRING("Thresholds", ConfigMenu::name(changed[0]));
  TEST_ASSERT_EQUAL_STRING("Night & idle", ConfigMenu::name(changed[1]));
  assertRequest(Kind::None, menu.takeRequest());
  tap(menu, Action::Cancel);
  assertPage(Page::Top, menu);
  assertRequest(Kind::None, menu.takeRequest());
  tap(menu, Action::Reset);
  tap(menu, Action::Reset);
  assertRequest(Kind::Clear, menu.takeRequest());
  menu.setActive(fileValues());
  assertPage(Page::Top, menu);
  TEST_ASSERT_EQUAL(170, menu.active().thresholds.high);
  TEST_ASSERT_EQUAL(0, menu.changedGroups().size());
}

void test_failed_reset_stays_on_its_page() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::Reset);
  tap(menu, Action::Reset);
  assertRequest(Kind::Clear, menu.takeRequest());
  menu.requestFailed();
  assertPage(Page::ConfirmReset, menu);
  TEST_ASSERT_TRUE(menu.failed());
}

// Scenario: switch reminders off
void test_switch_reminders_off_keeps_the_limits() {
  ConfigMenu menu = openGroup(Group::Reminders);
  tap(menu, Item::RemindersOn);
  assertPage(Page::Choices, menu);
  TEST_ASSERT_EQUAL(3, menu.buttons().size());  // On, Off and Cancel
  choose(menu, 0);
  const auto request = menu.takeRequest();
  assertRequest(Kind::Store, request);
  TEST_ASSERT_TRUE(request.group == Group::Reminders);
  TEST_ASSERT_FALSE(request.values.remindersOn);
  TEST_ASSERT_EQUAL(120, request.values.highReminderMinutes);
  TEST_ASSERT_EQUAL(30, request.values.lowReminderMinutes);
  assertPage(Page::Choices, menu);  // until it is answered
  menu.setActive(request.values);
  assertPage(Page::Group, menu);
}

void test_choosing_the_active_choice_or_cancel_stores_nothing() {
  ConfigMenu menu = openGroup(Group::Display);
  tap(menu, Item::Brightness);
  choose(menu, static_cast<int>(Settings::Brightness::Low));
  assertPage(Page::Group, menu);
  tap(menu, Item::Rotation);
  tap(menu, Action::Cancel);
  assertPage(Page::Group, menu);
  assertRequest(Kind::None, menu.takeRequest());
}

void test_choose_brightness_and_rotation() {
  ConfigMenu menu = openGroup(Group::Display);
  tap(menu, Item::Brightness);
  choose(menu, static_cast<int>(Settings::Brightness::High));
  auto request = menu.takeRequest();
  TEST_ASSERT_TRUE(request.group == Group::Display);
  TEST_ASSERT_TRUE(request.values.brightness == Settings::Brightness::High);
  menu.setActive(request.values);
  tap(menu, Item::Rotation);
  choose(menu, static_cast<int>(Settings::Rotation::UpsideDown));
  request = menu.takeRequest();
  TEST_ASSERT_TRUE(request.values.rotation == Settings::Rotation::UpsideDown);
  TEST_ASSERT_TRUE(request.values.brightness == Settings::Brightness::High);
}

void test_failed_choice_stays_on_its_page() {
  ConfigMenu menu = openGroup(Group::Display);
  tap(menu, Item::Rotation);
  choose(menu, static_cast<int>(Settings::Rotation::Upright));
  assertRequest(Kind::Store, menu.takeRequest());
  menu.requestFailed();
  assertPage(Page::Choices, menu);
  TEST_ASSERT_TRUE(menu.failed());
  TEST_ASSERT_TRUE(menu.active().rotation == Settings::Rotation::Auto);
}

// Scenario: value between two steps
void test_reminder_limits_step_by_5_minutes_within_their_range() {
  Settings::Adjustable active = defaults();
  active.highReminderMinutes = 37;
  ConfigMenu menu = openGroup(Group::Reminders, active);
  tap(menu, Item::HighReminder);
  tap(menu, Action::Plus);
  TEST_ASSERT_EQUAL(40, menu.editedValue());
  tap(menu, Action::Cancel);
  tap(menu, Item::HighReminder);
  tap(menu, Action::Minus);
  TEST_ASSERT_EQUAL(35, menu.editedValue());
  hold(menu, find(menu, Action::Minus), 5000);
  TEST_ASSERT_EQUAL(0, menu.editedValue());
  TEST_ASSERT_FALSE(menu.canStep(Action::Minus));
  hold(menu, find(menu, Action::Plus), 10000);
  TEST_ASSERT_EQUAL(300, menu.editedValue());
  TEST_ASSERT_FALSE(menu.canStep(Action::Plus));
}

void test_idle_timeout_steps_by_an_hour_within_its_range() {
  ConfigMenu menu = openGroup(Group::NightIdle);
  tap(menu, Item::IdleOff);
  tap(menu, Action::Plus);
  TEST_ASSERT_EQUAL(7, menu.editedValue());
  hold(menu, find(menu, Action::Minus), 3000);
  TEST_ASSERT_EQUAL(0, menu.editedValue());
  hold(menu, find(menu, Action::Plus), 15000);
  TEST_ASSERT_EQUAL(99, menu.editedValue());
  tap(menu, Action::Save);
  const auto request = menu.takeRequest();
  TEST_ASSERT_TRUE(request.group == Group::NightIdle);
  TEST_ASSERT_EQUAL(99, request.values.idleOffHours);
}

// Scenario: night times differ
void test_night_times_skip_each_other_and_cross_midnight() {
  Settings::Adjustable active = defaults();
  active.nightStartMinute = 22 * 60;
  active.nightEndMinute = 22 * 60 + 30;
  ConfigMenu menu = openGroup(Group::NightIdle, active);
  tap(menu, Item::NightStart);
  tap(menu, Action::Plus);
  tap(menu, Action::Plus);
  TEST_ASSERT_EQUAL(22 * 60 + 45, menu.editedValue());
  tap(menu, Action::Minus);
  TEST_ASSERT_EQUAL(22 * 60 + 15, menu.editedValue());
  tap(menu, Action::Cancel);

  active.nightStartMinute = 23 * 60 + 50;
  active.nightEndMinute = 0;
  menu = openGroup(Group::NightIdle, active);
  tap(menu, Item::NightStart);
  tap(menu, Action::Plus);
  TEST_ASSERT_EQUAL(15, menu.editedValue());  // midnight is taken by the end of the night
  tap(menu, Action::Minus);
  TEST_ASSERT_EQUAL(23 * 60 + 45, menu.editedValue());
}

void test_failed_request_stays_on_its_page() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::High);
  tap(menu, Action::Plus);
  tap(menu, Action::Save);
  assertRequest(Kind::Store, menu.takeRequest());
  menu.requestFailed();
  assertPage(Page::Editor, menu);
  TEST_ASSERT_TRUE(menu.failed());
  TEST_ASSERT_EQUAL(181, menu.editedValue());
  TEST_ASSERT_EQUAL(180, menu.active().thresholds.high);
  tap(menu, Action::Save);  // another try
  TEST_ASSERT_FALSE(menu.failed());
  assertRequest(Kind::Store, menu.takeRequest());
}

// Scenario: menu left open
void test_timeout_drops_an_unsaved_change() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  tap(menu, Item::High);
  tap(menu, Action::Plus);
  const uint32_t last = now;
  menu.poll(last + 59999);
  assertPage(Page::Editor, menu);
  menu.poll(last + 60000);
  TEST_ASSERT_FALSE(menu.isOpen());
  assertRequest(Kind::None, menu.takeRequest());
  menu.open(last + 60000);
  TEST_ASSERT_EQUAL(180, menu.active().thresholds.high);
}

void test_other_touches_do_nothing_but_restart_the_timeout() {
  ConfigMenu menu = openGroup(Group::Thresholds);
  const auto row = find(menu, Item::High);
  // A swipe or two fingers, from the display's judgement of the touch.
  menu.press(50000, row.x + 5, row.y + 5, false);
  menu.release(50100, false);
  assertPage(Page::Group, menu);
  // It ends on another row.
  menu.press(50200, row.x + 5, row.y + 5, false);
  menu.press(50300, row.x + 5, row.y + 5 + row.height + 8, false);
  menu.release(50400, true);
  assertPage(Page::Group, menu);
  // Beside the buttons.
  menu.press(50500, 100, 10, false);
  menu.release(50600, true);
  assertPage(Page::Group, menu);
  menu.poll(50600 + 59999);
  TEST_ASSERT_TRUE(menu.isOpen());

  tap(menu, Item::High);
  const auto plus = find(menu, Action::Plus);
  menu.press(now, plus.x + 5, plus.y + 5, true);
  menu.press(now + 2000, plus.x + 5, plus.y + 5, true);
  menu.release(now + 2020, false);
  TEST_ASSERT_EQUAL(180, menu.editedValue());
}

std::vector<ConfigMenu::Network> networks(size_t count, bool fromFile = false) {
  std::vector<ConfigMenu::Network> all;
  for (size_t i = 0; i < count; ++i) {
    ConfigMenu::Network n;
    n.ssid = "Net" + std::to_string(i);
    n.fromFile = fromFile;
    all.push_back(n);
  }
  return all;
}

void openNetwork(ConfigMenu &menu, int index) {
  ConfigMenu::Button wanted;
  wanted.action = Action::OpenNetwork;
  wanted.choice = static_cast<int16_t>(index);
  hold(menu, findButton(menu, wanted), 60);
}

// The indexes of the listed networks, such as `01234`.
std::string listed(const ConfigMenu &menu) {
  std::string all;
  for (const auto &b : menu.buttons()) {
    if (b.action == Action::OpenNetwork) {
      all += std::to_string(b.choice);
    }
  }
  return all;
}

// Scenario: forget an added network
void test_forget_an_added_network() {
  ConfigMenu menu = openMenu();
  menu.setNetworks(networks(2));
  tap(menu, Action::OpenWifi);
  openNetwork(menu, 1);
  assertPage(Page::WifiNetwork, menu);
  tap(menu, Action::Cancel);
  assertPage(Page::Wifi, menu);
  openNetwork(menu, 1);
  tap(menu, Action::Forget);
  const auto request = menu.takeRequest();
  assertRequest(Kind::Forget, request);
  TEST_ASSERT_EQUAL_STRING("Net1", request.ssid.c_str());
  menu.requestFailed();
  assertPage(Page::WifiNetwork, menu);
  TEST_ASSERT_TRUE(menu.failed());
  tap(menu, Action::Forget);
  assertRequest(Kind::Forget, menu.takeRequest());
  menu.setNetworks(networks(1));
  assertPage(Page::Wifi, menu);
  TEST_ASSERT_EQUAL_STRING("0", listed(menu).c_str());
  tap(menu, Action::Back);
  assertPage(Page::Top, menu);
}

void test_reset_counts_only_added_networks() {
  ConfigMenu menu = openMenu();
  TEST_ASSERT_FALSE(menu.hasAddedNetworks());
  menu.setNetworks(networks(2, true));
  TEST_ASSERT_FALSE(menu.hasAddedNetworks());
  auto mixed = networks(2, true);
  mixed[1].fromFile = false;
  menu.setNetworks(mixed);
  TEST_ASSERT_TRUE(menu.hasAddedNetworks());
  tap(menu, Action::Reset);
  tap(menu, Action::Reset);
  assertRequest(Kind::Clear, menu.takeRequest());
  menu.setNetworks(networks(1, true));  // as main does before it gives the settings back
  assertPage(Page::ConfirmReset, menu);
  menu.setActive(fileValues());
  assertPage(Page::Top, menu);
  TEST_ASSERT_FALSE(menu.hasAddedNetworks());
}

void test_a_network_of_the_file_cannot_be_forgotten() {
  ConfigMenu menu = openMenu();
  menu.setNetworks(networks(1, true));
  tap(menu, Action::OpenWifi);
  openNetwork(menu, 0);
  TEST_ASSERT_EQUAL(1, menu.buttons().size());
  tap(menu, Action::Back);
  assertPage(Page::Wifi, menu);
}

void test_many_networks_are_split_over_pages() {
  ConfigMenu menu = openMenu();
  menu.setNetworks(networks(5));
  tap(menu, Action::OpenWifi);
  TEST_ASSERT_EQUAL_STRING("01234", listed(menu).c_str());
  menu.setNetworks(networks(10));
  for (const char *expected : {"0123", "4567", "89", "0123"}) {
    TEST_ASSERT_EQUAL_STRING(expected, listed(menu).c_str());
    tap(menu, Action::More);
  }
}

void test_wifi_setup_page() {
  ConfigMenu menu = openMenu();
  tap(menu, Action::OpenWifi);
  tap(menu, Action::Add);
  assertPage(Page::WifiSetup, menu);
  assertRequest(Kind::StartSetup, menu.takeRequest());
  menu.poll(now + 10 * ConfigMenu::TIMEOUT_MS);
  assertPage(Page::WifiSetup, menu);
  tap(menu, Action::Close);
  TEST_ASSERT_FALSE(menu.isOpen());
  assertRequest(Kind::StopSetup, menu.takeRequest());

  menu.openSetup(now);
  assertPage(Page::WifiSetup, menu);
  assertRequest(Kind::None, menu.takeRequest());
  menu.endSetup();
  TEST_ASSERT_FALSE(menu.isOpen());
  assertRequest(Kind::None, menu.takeRequest());
  menu.open(now);
  menu.endSetup();  // another page stays open
  assertPage(Page::Top, menu);
}

void assertButtonsFit(const ConfigMenu &menu) {
  const auto all = menu.buttons();
  TEST_ASSERT_TRUE(all.size() > 0);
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

void test_buttons_are_large_apart_and_inside_the_panel_at_every_drift() {
  ConfigMenu menu = openMenu();
  assertButtonsFit(menu);
  for (Group group : Settings::GROUPS) {
    tap(menu, group);
    assertButtonsFit(menu);
    for (Item item : ConfigMenu::items(group)) {
      tap(menu, item);
      assertButtonsFit(menu);
      tap(menu, Action::Cancel);
    }
    tap(menu, Action::Back);
  }
  tap(menu, Action::Reset);
  assertButtonsFit(menu);
  tap(menu, Action::Cancel);
  menu.setNetworks(networks(10));
  tap(menu, Action::OpenWifi);
  assertButtonsFit(menu);
  openNetwork(menu, 0);
  assertButtonsFit(menu);
  menu.setNetworks(networks(5));
  assertButtonsFit(menu);
  tap(menu, Action::Add);
  assertButtonsFit(menu);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_top_page_lists_the_groups_and_closes);
  RUN_TEST(test_group_pages_list_their_settings_and_go_back);
  RUN_TEST(test_change_a_threshold);
  RUN_TEST(test_cancel_a_change);
  RUN_TEST(test_save_without_a_change_stores_nothing);
  RUN_TEST(test_value_stops_at_neighbours_and_range);
  RUN_TEST(test_hold_repeats);
  RUN_TEST(test_repeating_ends_when_the_finger_leaves_the_button);
  RUN_TEST(test_a_stall_does_not_cause_a_burst);
  RUN_TEST(test_hold_and_timeout_survive_a_millis_wrap);
  RUN_TEST(test_reset_needs_confirmation_and_names_changed_groups);
  RUN_TEST(test_failed_reset_stays_on_its_page);
  RUN_TEST(test_switch_reminders_off_keeps_the_limits);
  RUN_TEST(test_choosing_the_active_choice_or_cancel_stores_nothing);
  RUN_TEST(test_choose_brightness_and_rotation);
  RUN_TEST(test_failed_choice_stays_on_its_page);
  RUN_TEST(test_reminder_limits_step_by_5_minutes_within_their_range);
  RUN_TEST(test_idle_timeout_steps_by_an_hour_within_its_range);
  RUN_TEST(test_night_times_skip_each_other_and_cross_midnight);
  RUN_TEST(test_failed_request_stays_on_its_page);
  RUN_TEST(test_timeout_drops_an_unsaved_change);
  RUN_TEST(test_other_touches_do_nothing_but_restart_the_timeout);
  RUN_TEST(test_forget_an_added_network);
  RUN_TEST(test_reset_counts_only_added_networks);
  RUN_TEST(test_a_network_of_the_file_cannot_be_forgotten);
  RUN_TEST(test_many_networks_are_split_over_pages);
  RUN_TEST(test_wifi_setup_page);
  RUN_TEST(test_buttons_are_large_apart_and_inside_the_panel_at_every_drift);
  return UNITY_END();
}
