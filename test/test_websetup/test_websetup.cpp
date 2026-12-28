// Host tests for web setup: pio test -e native
#include <unity.h>

#include "../../src/websetup/websetup.h"

namespace {

using namespace websetup;
using Action = Flow::Action;
using Kind = Command::Kind;

constexpr const char *TOKEN = "tok3n";
const std::string PASSWORD = "hotel-secret";

Command add(const std::string &ssid = "Hotel", const std::string &password = PASSWORD) {
  Command c;
  c.kind = Kind::Add;
  c.network = {ssid, password};
  return c;
}

Command simple(Kind kind, const std::string &ssid = "") {
  Command c;
  c.kind = kind;
  c.network.ssid = ssid;
  return c;
}

std::vector<Known> addedNetworks(size_t count) {
  std::vector<Known> known = {{"Home", true}};
  for (size_t i = 0; i < count; ++i) {
    known.push_back({"Added" + std::to_string(i), false});
  }
  return known;
}

Command store(Settings::Group group, const std::vector<Settings::Field> &fields) {
  Command c;
  c.kind = Kind::Store;
  c.group = group;
  c.fields = fields;
  return c;
}

Command storeThresholds(const char *low, const char *high) {
  return store(Settings::Group::Thresholds, {{"urgent_low", "54"}, {"low", low}, {"high", high}, {"very_high", "250"}, {"unit", "mgdl"}});
}

Flow openFlow(uint32_t now = 0, size_t added = 1, const Device &device = Device()) {
  Flow flow;
  flow.begin(now, addedNetworks(added), device);
  flow.opened(now, true);
  return flow;
}

void assertPhase(Phase expected, const Flow &flow) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(flow.phase()));
}

void assertAction(Action expected, Flow &flow) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(flow.takeAction()));
}

bool contains(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

}  // namespace

void setUp() {}
void tearDown() {}

void test_qr_text() {
  TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:dexcom-friend-1234;P:abc234;;", qrText("dexcom-friend-1234", "abc234").c_str());
  TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:a\\;b\\:c;P:\\\\\\\";;", qrText("a;b:c", "\\\"").c_str());
}

void test_forms() {
  Command c = parseCommand("token=tok3n&action=add&ssid=My+Hotel&hidden=&password=a%26b%3D%25+%2B12", TOKEN);
  TEST_ASSERT_TRUE(c.kind == Kind::Add);
  TEST_ASSERT_EQUAL_STRING("My Hotel", c.network.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("a&b=% +12", c.network.password.c_str());
  c = parseCommand("token=tok3n&action=add&ssid=Hotel&hidden=Caf%C3%A9&password=", TOKEN);
  TEST_ASSERT_EQUAL_STRING("Caf\xC3\xA9", c.network.ssid.c_str());
  c = parseCommand("action=forget&ssid=Hotel&token=tok3n", TOKEN);
  TEST_ASSERT_TRUE(c.kind == Kind::Forget);
  TEST_ASSERT_EQUAL_STRING("Hotel", c.network.ssid.c_str());
  TEST_ASSERT_TRUE(parseCommand("token=tok3n&action=anyway", TOKEN).kind == Kind::SaveAnyway);
  TEST_ASSERT_TRUE(parseCommand("token=tok3n&action=survey", TOKEN).kind == Kind::Survey);
}

void test_settings_forms() {
  const Command c = parseCommand(
      "token=tok3n&action=store&group=night&night_start=21%3A30&night_end=07%3A00&idle_off_hours=0&low=1", TOKEN);
  TEST_ASSERT_TRUE(c.kind == Kind::Store && c.group == Settings::Group::NightIdle);
  TEST_ASSERT_EQUAL(3, c.fields.size());
  TEST_ASSERT_EQUAL_STRING("21:30", c.fields[0].value.c_str());
  // A field that is missing is left out, so that it is refused later.
  TEST_ASSERT_EQUAL(1, parseCommand("token=tok3n&action=store&group=display&rotation=0", TOKEN).fields.size());
  TEST_ASSERT_TRUE(parseCommand("token=tok3n&action=reset", TOKEN).kind == Kind::Reset);
  TEST_ASSERT_TRUE(parseCommand("token=tok3n&action=finish", TOKEN).kind == Kind::Finish);
}

void test_malformed_forms_and_other_tokens_are_ignored() {
  for (const char *body : {"", "&", "=", "action=survey", "token=&action=survey", "token=other&action=survey",
                           "token=tok3n&action=other", "token=tok3n&action=add&ssid=a%2", "token=tok3n&action=add&ssid=%zz",
                           "token=tok3n&action=add&ssid=a%00b", "token=tok3n&action=store",
                           "token=tok3n&action=store&group=other", "token=tok3n&action=store&group=display&rotation=%",
                           "token=other&action=reset"}) {
    TEST_ASSERT_TRUE_MESSAGE(parseCommand(body, TOKEN).kind == Kind::None, body);
  }
  TEST_ASSERT_TRUE(parseCommand("token=&action=survey", "").kind == Kind::None);
}

// Scenario: add a network
void test_add_a_network() {
  Flow flow = openFlow();
  flow.command(1000, add());
  assertPhase(Phase::Testing, flow);
  assertAction(Action::Test, flow);
  assertAction(Action::None, flow);
  TEST_ASSERT_EQUAL_STRING(PASSWORD.c_str(), flow.network().password.c_str());
  flow.tested(true, "");
  assertAction(Action::Save, flow);
  TEST_ASSERT_EQUAL_STRING("Hotel", flow.network().ssid.c_str());
  flow.stored(5000, true);
  assertPhase(Phase::Ready, flow);
  TEST_ASSERT_EQUAL_STRING("Connected to \"Hotel\" and saved.", flow.message().c_str());
  TEST_ASSERT_TRUE(flow.network().password.empty());
  flow.poll(5000 + IDLE_LIMIT_MS - 1);  // it stays open for other changes
  TEST_ASSERT_TRUE(flow.isActive());
  flow.poll(5000 + IDLE_LIMIT_MS);
  TEST_ASSERT_FALSE(flow.isActive());
}

// Scenario: change several settings
void test_change_several_settings() {
  Flow flow = openFlow();
  flow.command(1000, storeThresholds("70", "200"));
  assertPhase(Phase::Storing, flow);
  assertAction(Action::Store, flow);
  TEST_ASSERT_TRUE(flow.group() == Settings::Group::Thresholds);
  TEST_ASSERT_EQUAL(200, flow.values().thresholds.high);
  TEST_ASSERT_EQUAL(120, flow.values().highReminderMinutes);
  flow.setActive(flow.values());
  flow.stored(1100, true);
  assertPhase(Phase::Ready, flow);
  TEST_ASSERT_EQUAL_STRING("Thresholds saved.", flow.message().c_str());
  TEST_ASSERT_FALSE(flow.isProblem());

  flow.command(400000, store(Settings::Group::Reminders, {{"reminders", "off"},
                                                         {"high_reminder_minutes", "120"},
                                                         {"low_reminder_minutes", "30"},
                                                         {"reminder_volume", "quiet"}}));
  assertAction(Action::Store, flow);
  TEST_ASSERT_FALSE(flow.values().remindersOn);
  TEST_ASSERT_TRUE(flow.values().reminderVolume == Settings::ReminderVolume::Quiet);
  TEST_ASSERT_EQUAL(200, flow.values().thresholds.high);  // the earlier change is kept
  flow.setActive(flow.values());
  flow.stored(400000, true);
  flow.poll(400000 + IDLE_LIMIT_MS - 1);  // each change starts the 10 minutes again
  TEST_ASSERT_TRUE(flow.isActive());
}

// Scenario: invalid settings
void test_invalid_settings_are_refused_and_stay_as_typed() {
  Flow flow = openFlow();
  flow.command(1000, storeThresholds("'190", "180"));
  assertPhase(Phase::Ready, flow);
  assertAction(Action::None, flow);
  TEST_ASSERT_TRUE(flow.isProblem());
  const std::string page = renderPage(flow, {}, TOKEN, 1);
  TEST_ASSERT_TRUE(contains(page, "value='&#39;190'"));
  flow.command(1000, storeThresholds("190", "180"));
  assertAction(Action::None, flow);
  TEST_ASSERT_EQUAL_STRING("Thresholds not saved. High must be above Low.", flow.message().c_str());
  flow.command(1000, store(Settings::Group::Display, {{"rotation", "0"}}));
  assertAction(Action::None, flow);
  TEST_ASSERT_TRUE(flow.isProblem());
  TEST_ASSERT_FALSE(contains(renderPage(flow, {}, TOKEN, 1), "value='190'"));  // dropped by the next command
}

void test_unchanged_settings_are_not_stored() {
  Flow flow = openFlow();
  flow.command(1000, storeThresholds("70", "180"));
  assertAction(Action::None, flow);
  assertPhase(Phase::Ready, flow);
  TEST_ASSERT_FALSE(flow.isProblem());
}

void test_settings_that_could_not_be_stored_stay_as_typed() {
  Flow flow = openFlow();
  flow.command(1000, storeThresholds("70", "200"));
  flow.stored(1100, false);
  TEST_ASSERT_TRUE(flow.isProblem());
  TEST_ASSERT_EQUAL(180, flow.device().active.thresholds.high);
  TEST_ASSERT_TRUE(contains(renderPage(flow, {}, TOKEN, 1), "value='200'"));
}

// Scenario: reset on the phone
void test_reset_names_what_differs() {
  Flow flow = openFlow(0, 0);
  TEST_ASSERT_FALSE(contains(renderPage(flow, {}, TOKEN, 1), "value=reset"));
  Settings::Adjustable active = flow.device().active;
  active.idleOffHours = 1;
  flow.setActive(active);
  std::string page = renderPage(flow, {}, TOKEN, 1);
  TEST_ASSERT_TRUE(contains(page, "value=reset") && contains(page, "<li>Night &amp; idle</li>"));
  TEST_ASSERT_FALSE(contains(page, "<li>Thresholds</li>") || contains(page, "<li>Added"));
  flow.setKnown(addedNetworks(1));
  TEST_ASSERT_TRUE(contains(renderPage(flow, {}, TOKEN, 1), "<li>Added Wi-Fi networks"));
  flow.command(1000, simple(Kind::Reset));
  assertAction(Action::Clear, flow);
  flow.setKnown(addedNetworks(0));
  flow.setActive(flow.device().file);
  flow.stored(1100, true);
  assertPhase(Phase::Ready, flow);
  TEST_ASSERT_FALSE(flow.isProblem());
  TEST_ASSERT_TRUE(contains(renderPage(flow, {}, TOKEN, 1), "Nothing changed on the device"));
}

// Scenario: finish
void test_finish_shows_a_last_page_and_ends() {
  Flow flow = openFlow();
  flow.command(1000, simple(Kind::Finish));
  assertPhase(Phase::Finished, flow);
  TEST_ASSERT_FALSE(contains(renderPage(flow, {}, TOKEN, 1), "<form"));
  flow.command(1100, simple(Kind::Survey));
  assertAction(Action::None, flow);
  flow.poll(1000 + FINISH_DELAY_MS - 1);
  TEST_ASSERT_TRUE(flow.isActive());
  flow.poll(1000 + FINISH_DELAY_MS);
  TEST_ASSERT_FALSE(flow.isActive());
}

void test_page_shows_the_settings_in_effect_in_their_unit() {
  Device device;
  device.active.unit = GlucoseUnit::MmolL;
  device.active.thresholds = {30, 39, 100, 139};
  device.active.remindersOn = false;
  device.active.rotation = Settings::Rotation::UpsideDown;
  device.active.skin = Settings::Skin::Christmas;
  const std::string page = renderPage(openFlow(0, 1, device), {}, TOKEN, 1);
  for (const char *part : {"(mmol/L)", "name=low type=text required value='3,9'", "inputmode=decimal",
                           "<option value=off selected>", "<option value=low selected>", "<option value=180 selected>",
                           "name=skin", "<option value=christmas selected>", "name=reminder_volume", "<option value=normal selected>",
                           "name=high_reminder_minutes type=number required value='120' min=0 max=300",
                           "name=night_start type=time required value='22:00'",
                           "name=idle_off_hours type=number required value='6' min=0 max=99"}) {
    TEST_ASSERT_TRUE_MESSAGE(contains(page, part), part);
  }
}

void test_the_part_last_used_is_open() {
  Flow flow = openFlow();
  TEST_ASSERT_FALSE(contains(renderPage(flow, {}, TOKEN, 1), "<details open>"));
  flow.setKnown({});  // nothing can work without a network
  TEST_ASSERT_TRUE(contains(renderPage(flow, {}, TOKEN, 1), "<details open><summary>Wi-Fi"));
  flow.command(1000, storeThresholds("70", "180"));
  const std::string page = renderPage(flow, {}, TOKEN, 1);
  TEST_ASSERT_TRUE(contains(page, "<details open><summary>Thresholds"));
  TEST_ASSERT_FALSE(contains(page, "<details open><summary>Wi-Fi"));
}

// Scenario: wrong password
void test_failed_test_saves_nothing_until_asked() {
  Flow flow = openFlow();
  flow.command(1000, simple(Kind::SaveAnyway));  // nothing to save yet
  assertAction(Action::None, flow);
  flow.command(1000, add());
  flow.takeAction();
  flow.tested(false, "wrong password?");
  assertPhase(Phase::Ready, flow);
  assertAction(Action::None, flow);
  TEST_ASSERT_TRUE(flow.isProblem());
  TEST_ASSERT_EQUAL_STRING("Could not connect to \"Hotel\": wrong password?", flow.message().c_str());
  TEST_ASSERT_TRUE(contains(renderPage(flow, {}, TOKEN, 1), "value=anyway"));
  flow.command(2000, simple(Kind::SaveAnyway));
  assertAction(Action::Save, flow);
  TEST_ASSERT_EQUAL_STRING(PASSWORD.c_str(), flow.network().password.c_str());
  flow.stored(2100, false);
  TEST_ASSERT_TRUE(flow.isProblem() && flow.canSaveAnyway());
  flow.command(2200, simple(Kind::SaveAnyway));
  assertAction(Action::Save, flow);
  flow.stored(2300, true);
  assertPhase(Phase::Ready, flow);  // not tested, so setup stays open
  TEST_ASSERT_FALSE(flow.canSaveAnyway());
}

void test_invalid_networks_are_refused_before_a_test() {
  Flow flow = openFlow();
  for (const Command &c : {add(""), add(std::string(33, 'x')), add("Hotel", "short"), add("Hotel", std::string(65, 'x'))}) {
    flow.command(1000, c);
    assertPhase(Phase::Ready, flow);
    assertAction(Action::None, flow);
    TEST_ASSERT_TRUE(flow.isProblem());
    TEST_ASSERT_FALSE(flow.canSaveAnyway());
  }
}

void test_a_sixth_network_is_refused_but_a_known_one_can_change() {
  Flow flow = openFlow(0, 5);
  flow.command(1000, add());
  assertAction(Action::None, flow);
  TEST_ASSERT_TRUE(flow.isProblem());
  flow.command(1000, add("Added2"));
  assertAction(Action::Test, flow);
}

void test_forget_only_added_networks() {
  Flow flow = openFlow();
  flow.command(1000, simple(Kind::Forget, "Home"));
  assertAction(Action::None, flow);
  flow.command(1000, simple(Kind::Forget, "Added0"));
  assertAction(Action::Forget, flow);
  TEST_ASSERT_EQUAL_STRING("Added0", flow.network().ssid.c_str());
  flow.setKnown(addedNetworks(0));
  flow.stored(1100, true);
  assertPhase(Phase::Ready, flow);
}

void test_commands_wait_for_a_running_one() {
  Flow flow = openFlow();
  flow.command(1000, add());
  assertAction(Action::Test, flow);
  flow.command(1100, simple(Kind::Forget, "Added0"));
  assertAction(Action::None, flow);
  assertPhase(Phase::Testing, flow);
}

// Scenario: setup left open
void test_setup_ends_after_10_minutes_without_use_also_across_a_wrap() {
  const uint32_t start = 0xFFFFFFFFu - 1000;
  Flow flow = openFlow(start);
  flow.poll(start + IDLE_LIMIT_MS - 1);
  TEST_ASSERT_TRUE(flow.isActive());
  flow.phoneJoined(start + 60000);
  flow.poll(start + IDLE_LIMIT_MS);
  TEST_ASSERT_TRUE(flow.isActive());
  flow.poll(start + 60000 + IDLE_LIMIT_MS);
  TEST_ASSERT_FALSE(flow.isActive());
}

void test_access_point_that_does_not_open() {
  Flow flow;
  flow.begin(0, {}, {});
  assertPhase(Phase::Starting, flow);
  flow.opened(100, false);
  assertPhase(Phase::Broken, flow);
  TEST_ASSERT_TRUE(flow.isProblem());
}

void test_page_escapes_names_and_never_has_a_password() {
  const std::string evil = "'><script>alert(1)</script>&\"";
  Flow flow = openFlow();
  flow.setKnown({{evil, false}, {evil, true}});
  std::vector<WifiConnection::Visible> visible(1);
  visible[0].ssid = evil;
  flow.command(1000, add(evil));
  const std::string busy = renderPage(flow, visible, TOKEN, 7);
  flow.tested(false, "wrong password?");
  const std::string page = renderPage(flow, visible, TOKEN, 8);
  for (const std::string &p : {busy, page}) {
    TEST_ASSERT_FALSE(contains(p, "<script>alert"));
    TEST_ASSERT_FALSE(contains(p, PASSWORD));
    TEST_ASSERT_TRUE(contains(p, "&#39;&gt;&lt;script&gt;alert(1)"));
  }
  TEST_ASSERT_TRUE(contains(busy, "t!=='7'"));
  TEST_ASSERT_TRUE(contains(page, "value='tok3n'"));
}

void test_page_offers_to_forget_only_added_networks() {
  Flow flow = openFlow(0, 0);
  TEST_ASSERT_FALSE(contains(renderPage(flow, {}, TOKEN, 1), "value=forget"));
  TEST_ASSERT_TRUE(contains(renderPage(flow, {}, TOKEN, 1), "settings file"));
  flow.setKnown(addedNetworks(1));
  TEST_ASSERT_TRUE(contains(renderPage(flow, {}, TOKEN, 1), "value=forget"));
}

void test_time_zone_forms() {
  const std::string form = "token=tok3n&action=store&group=time&dexcom_region=us&timezone=auto&timezone_typed=";
  Command c = parseCommand(form, TOKEN);
  TEST_ASSERT_TRUE(c.group == Settings::Group::Time);
  TEST_ASSERT_EQUAL(1, c.fields.size());  // the region is only in the settings file
  TEST_ASSERT_EQUAL_STRING("auto", c.fields[0].value.c_str());
  c = parseCommand(form + "%3C%2B03%3E-3", TOKEN);  // a typed one counts
  TEST_ASSERT_EQUAL_STRING("<+03>-3", c.fields[0].value.c_str());
  Flow flow = openFlow();
  flow.command(1000, c);
  assertAction(Action::Store, flow);
  flow.setActive(flow.values());
  flow.stored(1100, true);
  const std::string page = renderPage(flow, {}, TOKEN, 1);
  TEST_ASSERT_TRUE(contains(page, "<option value='&lt;+03&gt;-3' selected>"));
  TEST_ASSERT_FALSE(contains(page, "dexcom_region"));
}

void test_a_changed_unit_converts_on_the_page() {
  Flow flow = openFlow();
  Command c = storeThresholds("70", "200");
  c.fields.back().value = "mmol";
  flow.command(1000, c);
  assertAction(Action::Store, flow);
  TEST_ASSERT_EQUAL(111, flow.values().thresholds.high);
}

void test_the_page_never_offers_the_dexcom_credentials() {
  const std::string page = renderPage(openFlow(), {}, TOKEN, 1);
  TEST_ASSERT_FALSE(contains(page, "dexcom_username") || contains(page, "dexcom_password"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_qr_text);
  RUN_TEST(test_forms);
  RUN_TEST(test_malformed_forms_and_other_tokens_are_ignored);
  RUN_TEST(test_add_a_network);
  RUN_TEST(test_settings_forms);
  RUN_TEST(test_change_several_settings);
  RUN_TEST(test_invalid_settings_are_refused_and_stay_as_typed);
  RUN_TEST(test_unchanged_settings_are_not_stored);
  RUN_TEST(test_settings_that_could_not_be_stored_stay_as_typed);
  RUN_TEST(test_reset_names_what_differs);
  RUN_TEST(test_finish_shows_a_last_page_and_ends);
  RUN_TEST(test_page_shows_the_settings_in_effect_in_their_unit);
  RUN_TEST(test_the_part_last_used_is_open);
  RUN_TEST(test_failed_test_saves_nothing_until_asked);
  RUN_TEST(test_invalid_networks_are_refused_before_a_test);
  RUN_TEST(test_a_sixth_network_is_refused_but_a_known_one_can_change);
  RUN_TEST(test_forget_only_added_networks);
  RUN_TEST(test_commands_wait_for_a_running_one);
  RUN_TEST(test_setup_ends_after_10_minutes_without_use_also_across_a_wrap);
  RUN_TEST(test_access_point_that_does_not_open);
  RUN_TEST(test_page_escapes_names_and_never_has_a_password);
  RUN_TEST(test_page_offers_to_forget_only_added_networks);
  RUN_TEST(test_time_zone_forms);
  RUN_TEST(test_a_changed_unit_converts_on_the_page);
  RUN_TEST(test_the_page_never_offers_the_dexcom_credentials);
  return UNITY_END();
}
