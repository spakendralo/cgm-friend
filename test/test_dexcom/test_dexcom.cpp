// Host tests for the Dexcom Share protocol helpers: pio test -e native
#include <ArduinoJson.h>
#include <unity.h>

#include <string>

#include "../../src/dexcom/dexcom.h"

using Kind = DexcomError::Kind;

namespace {

const std::string UUID = "\"12345678-9abc-def0-1234-56789abcdef0\"";

void assertKind(Kind expected, const DexcomError &e) {
  TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(e.kind));
}

bool contains(const std::string &s, const std::string &part) {
  return s.find(part) != std::string::npos;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_region_servers_and_application_ids() {
  TEST_ASSERT_EQUAL_STRING("https://share2.dexcom.com/ShareWebServices/Services/",
                           dexcom::baseUrl(DexcomRegion::US));
  TEST_ASSERT_EQUAL_STRING("https://shareous1.dexcom.com/ShareWebServices/Services/",
                           dexcom::baseUrl(DexcomRegion::OUS));
  TEST_ASSERT_EQUAL_STRING("https://share.dexcom.jp/ShareWebServices/Services/", dexcom::baseUrl(DexcomRegion::JP));
  TEST_ASSERT_EQUAL_STRING("d89443d2-327c-4a6f-89e5-496bbb0317db", dexcom::applicationId(DexcomRegion::US));
  TEST_ASSERT_EQUAL_STRING("d89443d2-327c-4a6f-89e5-496bbb0317db", dexcom::applicationId(DexcomRegion::OUS));
  TEST_ASSERT_EQUAL_STRING("d8665ade-9673-4e27-9ff6-92db4ce13d13", dexcom::applicationId(DexcomRegion::JP));
  TEST_ASSERT_TRUE(dexcom::regionFrom(Settings::Region::JP) == DexcomRegion::JP);
}

void test_request_bodies_escape_values() {
  const std::string body = dexcom::authenticateBody("jane", "pa\"ss\\word", DexcomRegion::OUS);
  JsonDocument doc;
  TEST_ASSERT_TRUE(deserializeJson(doc, body) == DeserializationError::Ok);
  TEST_ASSERT_EQUAL_STRING("jane", doc["accountName"]);
  TEST_ASSERT_EQUAL_STRING("pa\"ss\\word", doc["password"]);
  TEST_ASSERT_EQUAL_STRING("d89443d2-327c-4a6f-89e5-496bbb0317db", doc["applicationId"]);

  const std::string login = dexcom::loginBody("12345678-9abc-def0-1234-56789abcdef0", "pw", DexcomRegion::JP);
  JsonDocument doc2;
  TEST_ASSERT_TRUE(deserializeJson(doc2, login) == DeserializationError::Ok);
  TEST_ASSERT_EQUAL_STRING("12345678-9abc-def0-1234-56789abcdef0", doc2["accountId"]);
  TEST_ASSERT_EQUAL_STRING("d8665ade-9673-4e27-9ff6-92db4ce13d13", doc2["applicationId"]);
}

void test_paths() {
  TEST_ASSERT_EQUAL_STRING("General/AuthenticatePublisherAccount", dexcom::authenticatePath().c_str());
  TEST_ASSERT_EQUAL_STRING("General/LoginPublisherAccountById", dexcom::loginPath().c_str());
  TEST_ASSERT_EQUAL_STRING("Publisher/ReadPublisherLatestGlucoseValues?sessionId=abc&minutes=1440&maxCount=72",
                           dexcom::readPath("abc").c_str());
}

void test_parse_id() {
  std::string id;
  TEST_ASSERT_TRUE(dexcom::parseId(UUID, id) == dexcom::IdResult::Ok);
  TEST_ASSERT_EQUAL_STRING("12345678-9abc-def0-1234-56789abcdef0", id.c_str());
  std::string untouched = "keep";
  TEST_ASSERT_TRUE(dexcom::parseId("\"00000000-0000-0000-0000-000000000000\"", untouched) ==
                   dexcom::IdResult::Default);
  TEST_ASSERT_EQUAL_STRING("keep", untouched.c_str());
  TEST_ASSERT_TRUE(dexcom::parseId("12345678-9abc-def0-1234-56789abcdef0", id) == dexcom::IdResult::Bad);
  TEST_ASSERT_TRUE(dexcom::parseId("\"not-a-uuid\"", id) == dexcom::IdResult::Bad);
  TEST_ASSERT_TRUE(dexcom::parseId("", id) == dexcom::IdResult::Bad);
  TEST_ASSERT_TRUE(dexcom::parseId("{\"Code\":\"x\"}", id) == dexcom::IdResult::Bad);
}

void test_parse_trend() {
  GlucoseTrend t;
  TEST_ASSERT_TRUE(dexcom::parseTrend("Flat", t));
  TEST_ASSERT_TRUE(t == GlucoseTrend::Flat);
  TEST_ASSERT_TRUE(dexcom::parseTrend("DoubleDown", t));
  TEST_ASSERT_TRUE(t == GlucoseTrend::DoubleDown);
  TEST_ASSERT_TRUE(dexcom::parseTrend("RateOutOfRange", t));
  TEST_ASSERT_TRUE(t == GlucoseTrend::RateOutOfRange);
  TEST_ASSERT_FALSE(dexcom::parseTrend("flat", t));
}

void test_parse_date() {
  int64_t ms = 0;
  TEST_ASSERT_TRUE(dexcom::parseDate("Date(1691455258000-0400)", ms));
  TEST_ASSERT_TRUE(ms == 1691455258000LL);
  TEST_ASSERT_TRUE(dexcom::parseDate("Date(1691455258000+0100)", ms));
  TEST_ASSERT_TRUE(ms == 1691455258000LL);  // the offset does not change the instant
  TEST_ASSERT_TRUE(dexcom::parseDate("/Date(1691455258000)/", ms));
  TEST_ASSERT_FALSE(dexcom::parseDate("2023-08-08T00:40:58", ms));
  TEST_ASSERT_FALSE(dexcom::parseDate("Date()", ms));
  TEST_ASSERT_FALSE(dexcom::parseDate("Date(1691455258000-04)", ms));
  TEST_ASSERT_FALSE(dexcom::parseDate("Date(1691455258000", ms));
}

void test_parse_date_offset() {
  int64_t ms = 0;
  bool hasOffset = false;
  int16_t offset = 0;
  TEST_ASSERT_TRUE(dexcom::parseDate("Date(1691455258000-0400)", ms, hasOffset, offset));
  TEST_ASSERT_TRUE(hasOffset);
  TEST_ASSERT_EQUAL(-240, offset);
  TEST_ASSERT_TRUE(dexcom::parseDate("Date(1691455258000+0100)", ms, hasOffset, offset));
  TEST_ASSERT_TRUE(hasOffset);
  TEST_ASSERT_EQUAL(60, offset);
  TEST_ASSERT_TRUE(dexcom::parseDate("Date(1691455258000+0530)", ms, hasOffset, offset));
  TEST_ASSERT_EQUAL(330, offset);
  TEST_ASSERT_TRUE(dexcom::parseDate("Date(1691455258000-0000)", ms, hasOffset, offset));
  TEST_ASSERT_TRUE(hasOffset);
  TEST_ASSERT_EQUAL(0, offset);
  TEST_ASSERT_TRUE(dexcom::parseDate("/Date(1691455258000)/", ms, hasOffset, offset));
  TEST_ASSERT_FALSE(hasOffset);
  // An impossible offset keeps the instant but gives no offset.
  TEST_ASSERT_TRUE(dexcom::parseDate("Date(1691455258000+2500)", ms, hasOffset, offset));
  TEST_ASSERT_FALSE(hasOffset);
  TEST_ASSERT_TRUE(ms == 1691455258000LL);
}

// Parses `body` and returns the newest reading, as the client shows it.
bool parseNewest(const char *body, GlucoseReading &r, bool &empty) {
  GlucoseHistory h;
  if (!dexcom::parseReadings(body, h, empty)) {
    return false;
  }
  if (!h.empty()) {
    r = h.newest();
  }
  return true;
}

void test_parse_latest_reading() {
  GlucoseReading r;
  bool empty = true;
  TEST_ASSERT_TRUE(parseNewest(
      R"j([{"WT":"Date(1691455258000)","ST":"Date(1691455258000)","DT":"Date(1691455258000-0400)",)j"
      R"j("Value":123,"Trend":"FortyFiveDown"}])j",
      r, empty));
  TEST_ASSERT_FALSE(empty);
  TEST_ASSERT_EQUAL(123, r.mgdl);
  TEST_ASSERT_TRUE(r.trend == GlucoseTrend::FortyFiveDown);
  TEST_ASSERT_TRUE(r.timestampMs == 1691455258000LL);
  TEST_ASSERT_TRUE(r.hasUtcOffset);
  TEST_ASSERT_EQUAL(-240, r.utcOffsetMinutes);
}

void test_parse_latest_empty_and_bad() {
  GlucoseReading r;
  bool empty = false;
  TEST_ASSERT_TRUE(parseNewest("[]", r, empty));
  TEST_ASSERT_TRUE(empty);
  TEST_ASSERT_FALSE(parseNewest("", r, empty));
  TEST_ASSERT_FALSE(parseNewest("{}", r, empty));
  TEST_ASSERT_FALSE(parseNewest(R"j([{"DT":"Date(1)","Trend":"Flat"}])j", r, empty));
  TEST_ASSERT_FALSE(parseNewest(R"j([{"Value":"123","DT":"Date(1)"}])j", r, empty));
  TEST_ASSERT_FALSE(parseNewest(R"([{"Value":123,"DT":"yesterday"}])", r, empty));
  TEST_ASSERT_FALSE(parseNewest(R"j([{"Value":0,"DT":"Date(1)"}])j", r, empty));
}

void test_parse_latest_trend_variants() {
  GlucoseReading r;
  bool empty;
  TEST_ASSERT_TRUE(parseNewest(R"j([{"Value":100,"DT":"Date(1)","Trend":4}])j", r, empty));
  TEST_ASSERT_TRUE(r.trend == GlucoseTrend::Flat);
  TEST_ASSERT_TRUE(parseNewest(R"j([{"Value":100,"DT":"Date(1)","Trend":"SomethingNew"}])j", r, empty));
  TEST_ASSERT_TRUE(r.trend == GlucoseTrend::None);
  TEST_ASSERT_EQUAL(100, r.mgdl);
}

void test_parse_several_readings_into_history() {
  GlucoseHistory h;
  bool empty = true;
  // Newest first, as Dexcom sends them.
  TEST_ASSERT_TRUE(dexcom::parseReadings(
      R"j([{"Value":130,"DT":"Date(1700000600000)","Trend":"Flat"},)j"
      R"j({"Value":120,"DT":"Date(1700000300000)","Trend":"Flat"},)j"
      R"j({"Value":110,"DT":"Date(1700000000000)","Trend":"Flat"}])j",
      h, empty));
  TEST_ASSERT_FALSE(empty);
  TEST_ASSERT_EQUAL(3, h.count);
  TEST_ASSERT_EQUAL(110, h.readings[0].mgdl);
  TEST_ASSERT_EQUAL(130, h.newest().mgdl);
}

void test_parse_skips_a_bad_older_reading_but_not_a_bad_newest() {
  GlucoseHistory h;
  bool empty;
  TEST_ASSERT_TRUE(dexcom::parseReadings(
      R"j([{"Value":130,"DT":"Date(1700000600000)"},{"Value":0,"DT":"Date(1700000300000)"},)j"
      R"j({"Value":110,"DT":"Date(1700000000000)"}])j",
      h, empty));
  TEST_ASSERT_EQUAL(2, h.count);
  TEST_ASSERT_EQUAL(130, h.newest().mgdl);

  h.clear();
  h.add(GlucoseReading{99, GlucoseTrend::Flat, 1});
  TEST_ASSERT_FALSE(dexcom::parseReadings(
      R"j([{"Value":0,"DT":"Date(1700000600000)"},{"Value":110,"DT":"Date(1700000000000)"}])j", h, empty));
  TEST_ASSERT_EQUAL(1, h.count);  // left unchanged on failure
  TEST_ASSERT_EQUAL(99, h.newest().mgdl);
}

// Scenario: wrong credentials. The error mentions password, region and follower.
void test_classify_wrong_password() {
  const DexcomError e = dexcom::classify(
      500, R"({"Code":"AccountPasswordInvalid","Message":"Publisher account password failed"})", DexcomRegion::OUS);
  assertKind(Kind::LoginRejected, e);
  TEST_ASSERT_TRUE(e.stopsLogin());
  TEST_ASSERT_TRUE(contains(e.reason, "password"));
  TEST_ASSERT_TRUE(contains(e.reason, "region (ous)"));
  TEST_ASSERT_TRUE(contains(e.reason, "follower"));
}

void test_classify_login_codes() {
  assertKind(Kind::AccountLocked,
             dexcom::classify(500, R"({"Code":"SSO_AuthenticateMaxAttemptsExceeded","Message":"x"})",
                              DexcomRegion::US));
  assertKind(Kind::LoginRejected,
             dexcom::classify(500, R"({"Code":"SSO_InternalError","Message":"Cannot Authenticate by AccountName"})",
                              DexcomRegion::US));
  assertKind(Kind::Server,
             dexcom::classify(500, R"({"Code":"SSO_InternalError","Message":"Something else"})", DexcomRegion::US));
  assertKind(Kind::LoginRejected,
             dexcom::classify(500, R"({"Code":"InvalidArgument","Message":"accountName is empty"})",
                              DexcomRegion::US));
  assertKind(Kind::LoginRejected,
             dexcom::classify(500, R"({"Code":"InvalidArgument","Message":"password is empty"})", DexcomRegion::US));
}

void test_classify_session_and_transport() {
  assertKind(Kind::SessionExpired,
             dexcom::classify(500, R"({"Code":"SessionIdNotFound","Message":"x"})", DexcomRegion::OUS));
  assertKind(Kind::SessionExpired,
             dexcom::classify(500, R"({"Code":"SessionNotValid","Message":"x"})", DexcomRegion::OUS));
  assertKind(Kind::Network, dexcom::classify(-1, "", DexcomRegion::OUS));
  assertKind(Kind::Server, dexcom::classify(503, "<html>busy</html>", DexcomRegion::OUS));
  assertKind(Kind::BadResponse, dexcom::classify(404, "not found", DexcomRegion::OUS));
  TEST_ASSERT_FALSE(dexcom::classify(-1, "", DexcomRegion::OUS).stopsLogin());
}

void test_classify_unknown_code_hides_message() {
  const DexcomError e = dexcom::classify(
      500, R"({"Code":"NewCode","Message":"account jane_doe password hunter2"})", DexcomRegion::OUS);
  assertKind(Kind::Server, e);
  TEST_ASSERT_TRUE(contains(e.reason, "NewCode"));
  TEST_ASSERT_FALSE(contains(e.reason, "hunter2"));
  TEST_ASSERT_FALSE(contains(e.reason, "jane_doe"));
}

// Scenario: no network. Each retry waits longer than the one before, up to 5 minutes.
void test_retry_delays_increase_to_five_minutes() {
  TEST_ASSERT_EQUAL_UINT32(15000, dexcom::retryDelayMs(1));
  TEST_ASSERT_EQUAL_UINT32(30000, dexcom::retryDelayMs(2));
  TEST_ASSERT_EQUAL_UINT32(60000, dexcom::retryDelayMs(3));
  TEST_ASSERT_EQUAL_UINT32(120000, dexcom::retryDelayMs(4));
  TEST_ASSERT_EQUAL_UINT32(240000, dexcom::retryDelayMs(5));
  TEST_ASSERT_EQUAL_UINT32(300000, dexcom::retryDelayMs(6));
  TEST_ASSERT_EQUAL_UINT32(300000, dexcom::retryDelayMs(1000));
}

void test_next_fetch_is_timed_from_the_reading() {
  const int64_t reading = 1700000000000LL;
  // Fetched 30 s after the reading: wait until 5 min 20 s after it.
  TEST_ASSERT_EQUAL_UINT32(290000, dexcom::nextFetchDelayMs(reading, reading + 30000));
  // Just before it is due: at least 10 s.
  TEST_ASSERT_EQUAL_UINT32(10000, dexcom::nextFetchDelayMs(reading, reading + 318000));
  // Overdue: ask again in 60 s.
  TEST_ASSERT_EQUAL_UINT32(60000, dexcom::nextFetchDelayMs(reading, reading + 400000));
  // Reading from the future (clock mismatch): normal interval.
  TEST_ASSERT_EQUAL_UINT32(320000, dexcom::nextFetchDelayMs(reading, reading - 600000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_region_servers_and_application_ids);
  RUN_TEST(test_request_bodies_escape_values);
  RUN_TEST(test_paths);
  RUN_TEST(test_parse_id);
  RUN_TEST(test_parse_trend);
  RUN_TEST(test_parse_date);
  RUN_TEST(test_parse_date_offset);
  RUN_TEST(test_parse_latest_reading);
  RUN_TEST(test_parse_latest_empty_and_bad);
  RUN_TEST(test_parse_latest_trend_variants);
  RUN_TEST(test_parse_several_readings_into_history);
  RUN_TEST(test_parse_skips_a_bad_older_reading_but_not_a_bad_newest);
  RUN_TEST(test_classify_wrong_password);
  RUN_TEST(test_classify_login_codes);
  RUN_TEST(test_classify_session_and_transport);
  RUN_TEST(test_classify_unknown_code_hides_message);
  RUN_TEST(test_retry_delays_increase_to_five_minutes);
  RUN_TEST(test_next_fetch_is_timed_from_the_reading);
  return UNITY_END();
}
