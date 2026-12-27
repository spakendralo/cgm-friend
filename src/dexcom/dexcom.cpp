#include "dexcom.h"

#include <ArduinoJson.h>

#include <cstring>

namespace {

constexpr const char *DEFAULT_UUID = "00000000-0000-0000-0000-000000000000";
constexpr const char *AUTHENTICATE_ENDPOINT = "General/AuthenticatePublisherAccount";
constexpr const char *LOGIN_ID_ENDPOINT = "General/LoginPublisherAccountById";
constexpr const char *READ_ENDPOINT = "Publisher/ReadPublisherLatestGlucoseValues";

constexpr int64_t READING_INTERVAL_MS = 5LL * 60 * 1000;
// Dexcom needs a little time after the sensor reading before it is available on Share.
constexpr int64_t FETCH_MARGIN_MS = 20LL * 1000;
constexpr int64_t MIN_FETCH_DELAY_MS = 10LL * 1000;
constexpr uint32_t NO_NEWER_RETRY_MS = 60UL * 1000;
constexpr uint32_t FIRST_RETRY_MS = 15UL * 1000;
constexpr uint32_t MAX_RETRY_MS = 5UL * 60 * 1000;

struct TrendName {
  const char *name;
  GlucoseTrend trend;
};

constexpr TrendName TREND_NAMES[] = {
    {"None", GlucoseTrend::None},
    {"DoubleUp", GlucoseTrend::DoubleUp},
    {"SingleUp", GlucoseTrend::SingleUp},
    {"FortyFiveUp", GlucoseTrend::FortyFiveUp},
    {"Flat", GlucoseTrend::Flat},
    {"FortyFiveDown", GlucoseTrend::FortyFiveDown},
    {"SingleDown", GlucoseTrend::SingleDown},
    {"DoubleDown", GlucoseTrend::DoubleDown},
    {"NotComputable", GlucoseTrend::NotComputable},
    {"RateOutOfRange", GlucoseTrend::RateOutOfRange},
};

bool isHex(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool isUuid(const char *s) {
  if (std::strlen(s) != 36) {
    return false;
  }
  for (size_t i = 0; i < 36; ++i) {
    const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    if (dash ? s[i] != '-' : !isHex(s[i])) {
      return false;
    }
  }
  return true;
}

DexcomError error(DexcomError::Kind kind, std::string reason) {
  DexcomError e;
  e.kind = kind;
  e.reason = std::move(reason);
  return e;
}

DexcomError loginRejected(DexcomRegion region) {
  return error(DexcomError::Kind::LoginRejected,
               std::string("login rejected: check the password, the region (") + dexcom::regionName(region) +
                   ") and that sharing has at least one follower");
}

std::string serialize(const JsonDocument &doc) {
  std::string out;
  serializeJson(doc, out);
  return out;
}

}  // namespace

namespace dexcom {

const char *baseUrl(DexcomRegion region) {
  switch (region) {
    case DexcomRegion::US: return "https://share2.dexcom.com/ShareWebServices/Services/";
    case DexcomRegion::OUS: return "https://shareous1.dexcom.com/ShareWebServices/Services/";
    case DexcomRegion::JP: return "https://share.dexcom.jp/ShareWebServices/Services/";
  }
  return "";
}

const char *applicationId(DexcomRegion region) {
  return region == DexcomRegion::JP ? "d8665ade-9673-4e27-9ff6-92db4ce13d13"
                                    : "d89443d2-327c-4a6f-89e5-496bbb0317db";
}

const char *regionName(DexcomRegion region) {
  switch (region) {
    case DexcomRegion::US: return "us";
    case DexcomRegion::OUS: return "ous";
    case DexcomRegion::JP: return "jp";
  }
  return "";
}

DexcomRegion regionFrom(Settings::Region region) {
  switch (region) {
    case Settings::Region::US: return DexcomRegion::US;
    case Settings::Region::OUS: return DexcomRegion::OUS;
    case Settings::Region::JP: return DexcomRegion::JP;
  }
  return DexcomRegion::OUS;
}

std::string authenticateBody(const std::string &username, const std::string &password, DexcomRegion region) {
  JsonDocument doc;
  doc["accountName"] = username;
  doc["password"] = password;
  doc["applicationId"] = applicationId(region);
  return serialize(doc);
}

std::string loginBody(const std::string &accountId, const std::string &password, DexcomRegion region) {
  JsonDocument doc;
  doc["accountId"] = accountId;
  doc["password"] = password;
  doc["applicationId"] = applicationId(region);
  return serialize(doc);
}

std::string readPath(const std::string &sessionId) {
  return std::string(READ_ENDPOINT) + "?sessionId=" + sessionId + "&minutes=1440&maxCount=" + std::to_string(READ_COUNT);
}

std::string authenticatePath() {
  return AUTHENTICATE_ENDPOINT;
}

std::string loginPath() {
  return LOGIN_ID_ENDPOINT;
}

IdResult parseId(const std::string &body, std::string &id) {
  JsonDocument doc;
  if (deserializeJson(doc, body) != DeserializationError::Ok || !doc.is<const char *>()) {
    return IdResult::Bad;
  }
  const char *value = doc.as<const char *>();
  if (!isUuid(value)) {
    return IdResult::Bad;
  }
  if (std::strcmp(value, DEFAULT_UUID) == 0) {
    return IdResult::Default;
  }
  id = value;
  return IdResult::Ok;
}

bool parseTrend(const char *text, GlucoseTrend &trend) {
  for (const auto &entry : TREND_NAMES) {
    if (std::strcmp(text, entry.name) == 0) {
      trend = entry.trend;
      return true;
    }
  }
  return false;
}

bool parseDate(const char *text, int64_t &epochMs) {
  bool hasOffset;
  int16_t offsetMinutes;
  return parseDate(text, epochMs, hasOffset, offsetMinutes);
}

bool parseDate(const char *text, int64_t &epochMs, bool &hasOffset, int16_t &offsetMinutes) {
  const char *p = std::strstr(text, "Date(");
  if (p == nullptr) {
    return false;
  }
  p += 5;
  int64_t value = 0;
  int digits = 0;
  while (*p >= '0' && *p <= '9') {
    if (++digits > 15) {
      return false;
    }
    value = value * 10 + (*p - '0');
    ++p;
  }
  if (digits == 0) {
    return false;
  }
  // An optional UTC offset such as `-0400`; it describes local time and does not change the instant.
  bool offsetFound = false;
  int offset = 0;
  if (*p == '+' || *p == '-') {
    const int sign = *p == '-' ? -1 : 1;
    ++p;
    int digits4[4];
    for (int i = 0; i < 4; ++i, ++p) {
      if (*p < '0' || *p > '9') {
        return false;
      }
      digits4[i] = *p - '0';
    }
    const int hours = digits4[0] * 10 + digits4[1];
    const int minutes = digits4[2] * 10 + digits4[3];
    // An impossible offset keeps the reading, whose instant is still valid, but gives no known offset.
    if (hours <= 14 && minutes <= 59) {
      offsetFound = true;
      offset = sign * (hours * 60 + minutes);
    }
  }
  if (*p != ')') {
    return false;
  }
  epochMs = value;
  hasOffset = offsetFound;
  offsetMinutes = static_cast<int16_t>(offset);
  return true;
}

namespace {

bool parseReading(JsonObjectConst entry, GlucoseReading &reading) {
  if (entry.isNull() || !entry["Value"].is<int>() || !entry["DT"].is<const char *>()) {
    return false;
  }
  const int value = entry["Value"].as<int>();
  if (value <= 0 || value > 1000) {
    return false;
  }
  GlucoseReading parsed;
  parsed.mgdl = static_cast<uint16_t>(value);
  if (!parseDate(entry["DT"].as<const char *>(), parsed.timestampMs, parsed.hasUtcOffset,
                 parsed.utcOffsetMinutes)) {
    return false;
  }
  // An unknown trend name keeps the value, which is still valid, and shows no arrow.
  parsed.trend = GlucoseTrend::None;
  if (entry["Trend"].is<const char *>()) {
    parseTrend(entry["Trend"].as<const char *>(), parsed.trend);
  } else if (entry["Trend"].is<int>()) {
    // Older API versions sent the trend as a number in the same order.
    const int index = entry["Trend"].as<int>();
    if (index >= 0 && index < static_cast<int>(sizeof(TREND_NAMES) / sizeof(TREND_NAMES[0]))) {
      parsed.trend = TREND_NAMES[index].trend;
    }
  }
  reading = parsed;
  return true;
}

}  // namespace

bool parseReadings(const std::string &body, GlucoseHistory &history, bool &empty) {
  JsonDocument doc;
  if (deserializeJson(doc, body) != DeserializationError::Ok || !doc.is<JsonArrayConst>()) {
    return false;
  }
  JsonArrayConst readings = doc.as<JsonArrayConst>();
  empty = readings.size() == 0;
  GlucoseHistory parsed;
  bool first = true;
  for (JsonObjectConst entry : readings) {
    GlucoseReading reading;
    if (parseReading(entry, reading)) {
      parsed.add(reading);
    } else if (first) {
      // The newest reading is the one shown as the value, so its format must be right.
      return false;
    }
    first = false;
  }
  history = parsed;
  return true;
}

DexcomError classify(int httpStatus, const std::string &body, DexcomRegion region) {
  using Kind = DexcomError::Kind;
  if (httpStatus < 0) {
    return error(Kind::Network, "cannot reach Dexcom (network or TLS error " + std::to_string(httpStatus) + ")");
  }
  JsonDocument doc;
  const bool parsed = deserializeJson(doc, body) == DeserializationError::Ok && doc["Code"].is<const char *>();
  if (!parsed) {
    if (httpStatus >= 500) {
      return error(Kind::Server, "Dexcom server error " + std::to_string(httpStatus));
    }
    return error(Kind::BadResponse, "unexpected response from Dexcom (HTTP " + std::to_string(httpStatus) + ")");
  }
  const std::string code = doc["Code"].as<const char *>();
  const std::string message = doc["Message"].is<const char *>() ? doc["Message"].as<const char *>() : "";

  if (code == "SessionIdNotFound" || code == "SessionNotValid") {
    return error(Kind::SessionExpired, "session expired");
  }
  if (code == "AccountPasswordInvalid") {
    return loginRejected(region);
  }
  if (code == "SSO_AuthenticateMaxAttemptsExceeded") {
    return error(Kind::AccountLocked, "Dexcom locked the account after too many failed logins");
  }
  if (code == "SSO_InternalError" && message.find("Cannot Authenticate by") != std::string::npos) {
    return loginRejected(region);
  }
  if (code == "InvalidArgument" &&
      (message.find("accountName") != std::string::npos || message.find("password") != std::string::npos)) {
    return loginRejected(region);
  }
  // Only the code is shown: messages can echo request fields.
  return error(Kind::Server, "Dexcom error " + code.substr(0, 40));
}

uint32_t retryDelayMs(unsigned failures) {
  uint32_t delay = FIRST_RETRY_MS;
  for (unsigned i = 1; i < failures && delay < MAX_RETRY_MS; ++i) {
    delay *= 2;
  }
  return delay < MAX_RETRY_MS ? delay : MAX_RETRY_MS;
}

uint32_t nextFetchDelayMs(int64_t readingMs, int64_t nowMs) {
  const int64_t wait = readingMs + READING_INTERVAL_MS + FETCH_MARGIN_MS - nowMs;
  if (wait <= 0) {
    // The next reading is overdue: ask again soon, but not in a tight loop.
    return NO_NEWER_RETRY_MS;
  }
  if (wait < MIN_FETCH_DELAY_MS) {
    return static_cast<uint32_t>(MIN_FETCH_DELAY_MS);
  }
  if (wait > READING_INTERVAL_MS + FETCH_MARGIN_MS) {
    // A reading timestamp in the future means a clock mismatch; fall back to the normal interval.
    return static_cast<uint32_t>(READING_INTERVAL_MS + FETCH_MARGIN_MS);
  }
  return static_cast<uint32_t>(wait);
}

}  // namespace dexcom

#ifdef ARDUINO

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>

#include <ctime>

namespace {

// Google Trust Services roots R1 to R4, valid until 2036-06-22. As of 2026-12-25 every Share server's chain ends at
// GTS Root R4. Exported from the macOS system root store and checked against the live servers.
constexpr const char *GTS_ROOTS =
    // GTS Root R1
    "-----BEGIN CERTIFICATE-----\n"
    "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\n"
    "bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c\n"
    "-----END CERTIFICATE-----\n"
    // GTS Root R2
    "-----BEGIN CERTIFICATE-----\n"
    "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\n"
    "6WLAYv7YTVWW4tAR+kg0Eeye7QUd5MjWHYbL\n"
    "-----END CERTIFICATE-----\n"
    // GTS Root R3
    "-----BEGIN CERTIFICATE-----\n"
    "MIICCTCCAY6gAwIBAgINAgPluILrIPglJ209ZjAKBggqhkjOPQQDAzBHMQswCQYD\n"
    "VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG\n"
    "A1UEAxMLR1RTIFJvb3QgUjMwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw\n"
    "WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz\n"
    "IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjMwdjAQBgcqhkjOPQIBBgUrgQQAIgNi\n"
    "AAQfTzOHMymKoYTey8chWEGJ6ladK0uFxh1MJ7x/JlFyb+Kf1qPKzEUURout736G\n"
    "jOyxfi//qXGdGIRFBEFVbivqJn+7kAHjSxm65FSWRQmx1WyRRK2EE46ajA2ADDL2\n"
    "4CejQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW\n"
    "BBTB8Sa6oC2uhYHP0/EqEr24Cmf9vDAKBggqhkjOPQQDAwNpADBmAjEA9uEglRR7\n"
    "VKOQFhG/hMjqb2sXnh5GmCCbn9MN2azTL818+FsuVbu/3ZL3pAzcMeGiAjEA/Jdm\n"
    "ZuVDFhOD3cffL74UOO0BzrEXGhF16b0DjyZ+hOXJYKaV11RZt+cRLInUue4X\n"
    "-----END CERTIFICATE-----\n"
    // GTS Root R4
    "-----BEGIN CERTIFICATE-----\n"
    "MIICCTCCAY6gAwIBAgINAgPlwGjvYxqccpBQUjAKBggqhkjOPQQDAzBHMQswCQYD\n"
    "VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG\n"
    "A1UEAxMLR1RTIFJvb3QgUjQwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw\n"
    "WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz\n"
    "IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjQwdjAQBgcqhkjOPQIBBgUrgQQAIgNi\n"
    "AATzdHOnaItgrkO4NcWBMHtLSZ37wWHO5t5GvWvVYRg1rkDdc/eJkTBa6zzuhXyi\n"
    "QHY7qca4R9gq55KRanPpsXI5nymfopjTX15YhmUPoYRlBtHci8nHc8iMai/lxKvR\n"
    "HYqjQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW\n"
    "BBSATNbrdP9JNqPV2Py1PsVq8JQdjDAKBggqhkjOPQQDAwNpADBmAjEA6ED/g94D\n"
    "9J+uHXqnLrmvT/aDHQ4thQEd0dlq7A/Cr8deVl5c1RxYIigL9zC2L7F8AjEA8GE8\n"
    "p/SgguMh1YQdc4acLa/KNJvxn7kjNuK8YAOdgLOaVsjh4rsUecrNIdSUtUlD\n"
    "-----END CERTIFICATE-----\n";

// Any time before this means the clock still runs from its 1970 power-up value.
constexpr time_t CLOCK_SET_AFTER = 1735689600;  // 2025-01-01T00:00:00Z
constexpr uint32_t NO_READINGS_RETRY_MS = 5UL * 60 * 1000;
constexpr uint32_t HTTP_TIMEOUT_MS = 15000;
constexpr uint32_t TASK_STACK_BYTES = 16 * 1024;
constexpr BaseType_t TASK_CORE = 0;

}  // namespace

void DexcomShareClient::begin(const Settings &settings) {
  username_ = settings.dexcomUsername;
  password_ = settings.dexcomPassword;
  region_ = dexcom::regionFrom(settings.dexcomRegion);
  wantedRegion_ = region_;
  lock_ = xSemaphoreCreateMutex();
  beat();
  started_ = true;
  xTaskCreatePinnedToCore(taskEntry, "dexcom", TASK_STACK_BYTES, this, 1, nullptr, TASK_CORE);
}

bool DexcomShareClient::poll() {
  if (lock_ == nullptr || xSemaphoreTake(lock_, pdMS_TO_TICKS(5)) != pdTRUE) {
    return false;
  }
  const bool changed = shared_.updates != snapshot_.updates;
  if (changed) {
    snapshot_ = shared_;
  }
  xSemaphoreGive(lock_);
  return changed;
}

bool DexcomShareClient::isResponsive(uint32_t nowMs, uint32_t limitMs) const {
  return !started_ || nowMs - heartbeatMs_ < limitMs;
}

void DexcomShareClient::taskEntry(void *self) {
  static_cast<DexcomShareClient *>(self)->run();
}

void DexcomShareClient::run() {
  unsigned failures = 0;
  uint32_t waitMs = 0;
  uint32_t lastAttemptMs = millis();
  for (;;) {
    if (hangRequested_) {
      Serial.println("Dexcom: hanging on purpose (test)");
      for (;;) {
        vTaskDelay(portMAX_DELAY);
      }
    }
    beat();
    const DexcomRegion wanted = wantedRegion_;
    if (wanted != region_) {
      region_ = wanted;
      accountId_.clear();
      sessionId_.clear();
      stopped_ = false;
      failures = 0;
      waitMs = 0;
      Serial.printf("Dexcom: region changed to %s\n", dexcom::regionName(region_));
      publish(DexcomError(), true);  // the earlier error no longer applies
    }
    if (stopped_) {
      // A rejected login: nothing more is sent until restart or another region. The heartbeat goes on.
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    if (time(nullptr) < CLOCK_SET_AFTER || millis() - lastAttemptMs < waitMs) {
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }

    DexcomError err;
    bool gotNewer = false;
    const bool ok = cycle(err, gotNewer);
    lastAttemptMs = millis();

    if (ok) {
      failures = 0;
      waitMs = dexcom::nextFetchDelayMs(lastReading_.timestampMs, static_cast<int64_t>(time(nullptr)) * 1000);
    } else if (err.kind == DexcomError::Kind::NoReadings) {
      failures = 0;
      waitMs = NO_READINGS_RETRY_MS;
    } else if (err.stopsLogin()) {
      stopped_ = true;
    } else {
      ++failures;
      waitMs = dexcom::retryDelayMs(failures);
    }

    if (ok) {
      Serial.printf("Dexcom: %s reading %u mg/dL, next fetch in %lu s\n", gotNewer ? "new" : "no newer",
                    lastReading_.mgdl, static_cast<unsigned long>(waitMs / 1000));
    } else if (stopped_) {
      Serial.printf("Dexcom: %s; no more logins until restart\n", err.reason.c_str());
    } else {
      Serial.printf("Dexcom: %s, next try in %lu s\n", err.reason.c_str(), static_cast<unsigned long>(waitMs / 1000));
    }
    publish(err, gotNewer);
  }
}

bool DexcomShareClient::cycle(DexcomError &error, bool &gotNewer) {
  if (!ensureSession(error)) {
    return false;
  }
  if (readLatest(error, gotNewer)) {
    return true;
  }
  if (error.kind != DexcomError::Kind::SessionExpired) {
    return false;
  }
  // The session expired: log in again and retry the read once.
  sessionId_.clear();
  if (!ensureSession(error) || readLatest(error, gotNewer)) {
    return error.kind == DexcomError::Kind::None;
  }
  if (error.kind == DexcomError::Kind::SessionExpired) {
    error.kind = DexcomError::Kind::Server;
    error.reason = "Dexcom rejected a new session";
  }
  return false;
}

bool DexcomShareClient::ensureSession(DexcomError &error) {
  if (!sessionId_.empty()) {
    return true;
  }
  const std::string base = dexcom::baseUrl(region_);
  std::string response;

  if (accountId_.empty()) {
    const int status = post(base + dexcom::authenticatePath(),
                            dexcom::authenticateBody(username_, password_, region_), response);
    if (status != 200) {
      error = dexcom::classify(status, response, region_);
      return false;
    }
    switch (dexcom::parseId(response, accountId_)) {
      case dexcom::IdResult::Ok: break;
      case dexcom::IdResult::Default: error = loginRejected(region_); return false;
      case dexcom::IdResult::Bad: error = ::error(DexcomError::Kind::BadResponse, "unexpected login response");
                                  return false;
    }
  }

  const int status = post(base + dexcom::loginPath(), dexcom::loginBody(accountId_, password_, region_), response);
  if (status == 200) {
    switch (dexcom::parseId(response, sessionId_)) {
      case dexcom::IdResult::Ok: error = DexcomError(); return true;
      case dexcom::IdResult::Default: error = loginRejected(region_); break;
      case dexcom::IdResult::Bad: error = ::error(DexcomError::Kind::BadResponse, "unexpected login response");
                                  break;
    }
  } else {
    error = dexcom::classify(status, response, region_);
  }
  // Start from the username again next time, in case the account ID is no longer accepted.
  accountId_.clear();
  return false;
}

bool DexcomShareClient::readLatest(DexcomError &error, bool &gotNewer) {
  std::string response;
  const int status = post(std::string(dexcom::baseUrl(region_)) + dexcom::readPath(sessionId_), "{}", response);
  if (status != 200) {
    error = dexcom::classify(status, response, region_);
    return false;
  }
  GlucoseHistory history;
  bool empty = false;
  if (!dexcom::parseReadings(response, history, empty)) {
    error = ::error(DexcomError::Kind::BadResponse, "unexpected glucose response");
    return false;
  }
  if (empty) {
    error = ::error(DexcomError::Kind::NoReadings, "no readings in the last 24 hours");
    return false;
  }
  const GlucoseReading &reading = history.newest();
  gotNewer = !hasReading_ || reading.timestampMs > lastReading_.timestampMs;
  if (gotNewer) {
    lastReading_ = reading;
    hasReading_ = true;
  }
  history_ = history;
  error = DexcomError();
  return true;
}

int DexcomShareClient::post(const std::string &url, const std::string &body, std::string &response) {
  beat();
  response.clear();
  NetworkClientSecure client;
  client.setCACert(GTS_ROOTS);
  client.setHandshakeTimeout(HTTP_TIMEOUT_MS / 1000);

  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  if (!http.begin(client, url.c_str())) {
    return HTTPC_ERROR_CONNECTION_REFUSED;
  }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Accept", "application/json");
  // HTTPClient takes a non-const pointer but only reads the body.
  const int status = http.POST(reinterpret_cast<uint8_t *>(const_cast<char *>(body.data())), body.size());
  if (status > 0) {
    response = http.getString().c_str();
  }
  http.end();
  beat();
  return status;
}

void DexcomShareClient::publish(const DexcomError &error, bool gotNewer) {
  xSemaphoreTake(lock_, portMAX_DELAY);
  shared_.hasReading = hasReading_;
  shared_.reading = lastReading_;
  shared_.history = history_;
  shared_.error = error;
  shared_.noNewerReading = error.kind == DexcomError::Kind::None && !gotNewer;
  shared_.loginStopped = stopped_;
  ++shared_.updates;
  xSemaphoreGive(lock_);
}

#endif
