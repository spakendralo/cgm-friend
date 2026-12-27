#pragma once

#include <cstdint>
#include <string>

#include "../glucose/glucose.h"
#include "../settings/settings.h"

enum class DexcomRegion { US, OUS, JP };

struct DexcomError {
  enum class Kind {
    None,
    Network,         // no connection, DNS, TLS or timeout
    Server,          // Dexcom answered with an error it did not explain, or a 5xx
    BadResponse,     // the response did not have the expected format
    SessionExpired,  // the session must be renewed; handled inside the client
    LoginRejected,   // wrong password, region or no follower; logins stop until restart or another region
    AccountLocked,   // too many failed logins; logins stop until restart
    NoReadings,      // no readings in the last 24 hours
  };
  Kind kind = Kind::None;
  std::string reason;  // short and human-readable; never contains a password or session ID

  bool stopsLogin() const { return kind == Kind::LoginRejected || kind == Kind::AccountLocked; }
};

// What the client knows, as a snapshot for the main loop.
struct DexcomStatus {
  bool hasReading = false;
  GlucoseReading reading;        // the newest reading received, valid when hasReading
  GlucoseHistory history;        // the readings of the last successful fetch, newest last
  DexcomError error;             // the last failure, or kind None after a successful request
  bool noNewerReading = false;   // the last request worked, but Dexcom had nothing newer than `reading`
  bool loginStopped = false;     // a login was rejected; nothing more is sent until restart or another region
  uint32_t updates = 0;          // increases with every published change
};

// Request building, response parsing, error classification and timing. No network code, so it builds on the host.
namespace dexcom {

const char *baseUrl(DexcomRegion region);
const char *applicationId(DexcomRegion region);
const char *regionName(DexcomRegion region);
DexcomRegion regionFrom(Settings::Region region);

std::string authenticateBody(const std::string &username, const std::string &password, DexcomRegion region);
std::string loginBody(const std::string &accountId, const std::string &password, DexcomRegion region);
std::string authenticatePath();
std::string loginPath();
std::string readPath(const std::string &sessionId);

enum class IdResult { Ok, Default, Bad };

// Parses an account or session ID response: a JSON string holding a UUID. The all-zero UUID means a failed login.
IdResult parseId(const std::string &body, std::string &id);

bool parseTrend(const char *text, GlucoseTrend &trend);

// Parses `Date(1691455258000-0400)` into epoch milliseconds. The milliseconds are UTC; the offset does not change them.
bool parseDate(const char *text, int64_t &epochMs);

// The same, also returning the UTC offset in minutes when the text has one: `-0400` is -240.
bool parseDate(const char *text, int64_t &epochMs, bool &hasOffset, int16_t &offsetMinutes);

// Readings asked for with each fetch: enough for the 6-hour graph, whatever window it shows.
constexpr unsigned READ_COUNT = GlucoseHistory::CAPACITY;

// Parses a glucose read response, newest first, into `history`, which is replaced. Returns false when the format is
// unexpected or the newest reading is invalid; an invalid older reading is skipped.
// An empty array is valid and sets `empty`.
bool parseReadings(const std::string &body, GlucoseHistory &history, bool &empty);

// Classifies a failed request from its HTTP status and body. `httpStatus` below 0 is a transport error.
DexcomError classify(int httpStatus, const std::string &body, DexcomRegion region);

// Wait before the next attempt after `failures` failures in a row (1 or more): 15 s doubling to at most 5 min.
uint32_t retryDelayMs(unsigned failures);

// Wait before the next fetch after a successful one, timed from the newest reading's timestamp.
uint32_t nextFetchDelayMs(int64_t readingMs, int64_t nowMs);

}  // namespace dexcom

#ifdef ARDUINO

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <atomic>

// Logs in to Dexcom Share and keeps fetching the latest readings in a background task.
class DexcomShareClient {
 public:
  // Starts the background task. Requests begin once the clock has been set.
  void begin(const Settings &settings);

  // Logs in to another region at once, also after a rejected login. After begin().
  void setRegion(Settings::Region region) { wantedRegion_ = dexcom::regionFrom(region); }

  // Call from the main loop. Copies the task's newest status; returns true when it changed. Never blocks for long.
  bool poll();

  // The status as of the last poll().
  const DexcomStatus &latest() const { return snapshot_; }

  // False once the background task has recorded no heartbeat for `limitMs`. True before begin().
  bool isResponsive(uint32_t nowMs, uint32_t limitMs) const;

  // Test aid: the background task stops for good without a heartbeat, as if it were stuck.
  void simulateHang() { hangRequested_ = true; }

 private:
  static void taskEntry(void *self);
  void run();
  bool cycle(DexcomError &error, bool &gotNewer);
  bool ensureSession(DexcomError &error);
  bool readLatest(DexcomError &error, bool &gotNewer);
  int post(const std::string &url, const std::string &body, std::string &response);
  void publish(const DexcomError &error, bool gotNewer);

  std::string username_;
  std::string password_;
  DexcomRegion region_ = DexcomRegion::OUS;
  std::string accountId_;
  std::string sessionId_;
  bool stopped_ = false;
  bool hasReading_ = false;
  GlucoseReading lastReading_;
  GlucoseHistory history_;

  void beat() { heartbeatMs_ = millis(); }

  std::atomic<bool> started_{false};
  std::atomic<uint32_t> heartbeatMs_{0};
  std::atomic<bool> hangRequested_{false};
  std::atomic<DexcomRegion> wantedRegion_{DexcomRegion::OUS};  // `region_` belongs to the task

  SemaphoreHandle_t lock_ = nullptr;
  DexcomStatus shared_;    // written by the task, under lock_
  DexcomStatus snapshot_;  // read by the main loop
};

#endif
