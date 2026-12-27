// Host tests for Wi-Fi setup: pio test -e native
#include <unity.h>

#include "../../src/wifisetup/wifisetup.h"

namespace {

using namespace wifisetup;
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

Flow openFlow(uint32_t now = 0, size_t added = 1) {
  Flow flow;
  flow.begin(now, addedNetworks(added));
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

void test_malformed_forms_and_other_tokens_are_ignored() {
  for (const char *body : {"", "&", "=", "action=survey", "token=&action=survey", "token=other&action=survey",
                           "token=tok3n&action=other", "token=tok3n&action=add&ssid=a%2", "token=tok3n&action=add&ssid=%zz",
                           "token=tok3n&action=add&ssid=a%00b"}) {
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
  assertPhase(Phase::Connected, flow);
  TEST_ASSERT_TRUE(flow.network().password.empty());
  flow.poll(14999);
  TEST_ASSERT_TRUE(flow.isActive());
  flow.poll(15000);
  TEST_ASSERT_FALSE(flow.isActive());
}

void test_using_the_page_keeps_setup_open_after_a_success() {
  Flow flow = openFlow();
  flow.command(1000, add());
  flow.tested(true, "");
  flow.stored(5000, true);
  flow.command(6000, simple(Kind::Survey));
  assertPhase(Phase::Surveying, flow);
  flow.surveyed();
  flow.poll(60000);
  assertPhase(Phase::Ready, flow);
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
  flow.begin(0, {});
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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_qr_text);
  RUN_TEST(test_forms);
  RUN_TEST(test_malformed_forms_and_other_tokens_are_ignored);
  RUN_TEST(test_add_a_network);
  RUN_TEST(test_using_the_page_keeps_setup_open_after_a_success);
  RUN_TEST(test_failed_test_saves_nothing_until_asked);
  RUN_TEST(test_invalid_networks_are_refused_before_a_test);
  RUN_TEST(test_a_sixth_network_is_refused_but_a_known_one_can_change);
  RUN_TEST(test_forget_only_added_networks);
  RUN_TEST(test_commands_wait_for_a_running_one);
  RUN_TEST(test_setup_ends_after_10_minutes_without_use_also_across_a_wrap);
  RUN_TEST(test_access_point_that_does_not_open);
  RUN_TEST(test_page_escapes_names_and_never_has_a_password);
  RUN_TEST(test_page_offers_to_forget_only_added_networks);
  return UNITY_END();
}
