#include "wifi.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_sntp.h>

#include <algorithm>

namespace {

constexpr const char *NTP_SERVER = "pool.ntp.org";
// The spec requires a sync at least every 6 hours.
constexpr uint32_t NTP_SYNC_INTERVAL_MS = 3UL * 60 * 60 * 1000;
// The core retries most failures itself. This is the fallback for reasons it gives up on, and with several
// networks, the point at which another network is chosen.
constexpr uint32_t RETRY_INTERVAL_MS = 30UL * 1000;
// An active scan of all channels takes a few seconds. A scan that has not finished by then is given up.
constexpr uint32_t SCAN_TIMEOUT_MS = 10UL * 1000;
constexpr uint32_t OFFLINE_AFTER_MS = 60UL * 1000;
constexpr uint32_t TEST_TIMEOUT_MS = 20UL * 1000;
constexpr size_t MAX_VISIBLE = 20;
// Set by the SNTP callback, which has no context pointer. The clock itself survives a reset, so its value
// alone cannot tell whether it was set since this startup.
std::atomic<bool> timeSynced{false};

void onTimeSync(struct timeval *) {
  timeSynced = true;
}

const char *reasonText(uint8_t reason) {
  switch (reason) {
    case 0: return "";
    case WIFI_REASON_NO_AP_FOUND: return "network not found";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_802_1X_AUTH_FAILED: return "wrong password?";
    case WIFI_REASON_BEACON_TIMEOUT: return "signal lost";
    case WIFI_REASON_ASSOC_FAIL:
    case WIFI_REASON_ASSOC_TOOMANY: return "router refused connection";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: return "unsupported security";
    default: return "connection lost";
  }
}

}  // namespace

void WifiConnection::begin(const Networks &networks) {
  networks_ = networks;
  WiFi.onEvent(
      [this](arduino_event_id_t, arduino_event_info_t info) {
        const uint8_t reason = info.wifi_sta_disconnected.reason;
        if (testing_) {
          if (reason != WIFI_REASON_ASSOC_LEAVE) {
            testReason_ = reason;
            ++testFailures_;
          }
          return;
        }
        const int index = current_;
        // Our own disconnect before a retry or scan is not a failure worth reporting.
        if (reason != WIFI_REASON_ASSOC_LEAVE && index >= 0) {
          lastFailure_ = static_cast<uint16_t>(((index + 1) << 8) | reason);
        }
      },
      ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.onEvent(
      [this](arduino_event_id_t, arduino_event_info_t) {
        if (testing_) {
          testGotIp_ = true;
        }
      },
      ARDUINO_EVENT_WIFI_STA_GOT_IP);

  // The core would otherwise keep a copy of the last network and its password in NVS, also after it is forgotten.
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  started_ = true;
  lastOnlineMs_ = millis();
  startAttempt();
}

void WifiConnection::startAttempt() {
  lastAttemptMs_ = millis();
  if (networks_.empty()) {
    return;
  }
  if (networks_.size() == 1) {
    join(0);
    return;
  }
  // A scan fails while the station is busy connecting, so stop the core's own retries first.
  WiFi.disconnect();
  scanning_ = WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING;
  if (!scanning_) {
    finishScan(0);
  }
}

void WifiConnection::finishScan(int found) {
  scanning_ = false;
  const int previous = current_;
  int best = -1;
  int32_t bestRssi = 0;
  for (int i = 0; i < found; ++i) {
    const String ssid = WiFi.SSID(i);
    const int32_t rssi = WiFi.RSSI(i);
    for (int n = 0; n < static_cast<int>(networks_.size()); ++n) {
      if (n == previous || ssid != networks_[n].ssid.c_str()) {
        continue;
      }
      if (best < 0 || rssi > bestRssi) {
        best = n;
        bestRssi = rssi;
      }
    }
  }
  if (best < 0 && previous >= 0) {
    // No other configured network is visible. Retry the previous one if the scan saw it.
    for (int i = 0; i < found && best < 0; ++i) {
      if (WiFi.SSID(i) == networks_[previous].ssid.c_str()) {
        best = previous;
      }
    }
  }
  WiFi.scanDelete();
  if (best < 0) {
    // None seen, for example hidden networks or a failed scan: go through them in listed order.
    best = (previous + 1) % static_cast<int>(networks_.size());
  }
  join(best);
}

void WifiConnection::join(int index) {
  current_ = index;
  joinedSsid_ = networks_[index].ssid;
  WiFi.begin(networks_[index].ssid.c_str(), networks_[index].password.c_str());
}

void WifiConnection::setNetworks(const Networks &networks) {
  int index = -1;
  for (size_t i = 0; i < networks.size(); ++i) {
    if (networks[i].ssid == joinedSsid_) {
      index = static_cast<int>(i);
    }
  }
  // Both refer to the old list.
  current_ = index;
  lastFailure_ = 0;
  if (scanning_) {
    scanning_ = false;
    WiFi.scanDelete();
  }
  networks_ = networks;
  if (!started_ || setupOpen_) {
    return;  // when setup closes, a connection to an unknown network is dropped
  }
  if (index < 0) {
    WiFi.disconnect();
    startAttempt();
  }
}

void WifiConnection::setSetupOpen(bool open) {
  if (!started_ || open == setupOpen_) {
    return;
  }
  setupOpen_ = open;
  WiFi.setAutoReconnect(!open);
  if (open) {
    test_ = Test::None;
    if (scanning_) {
      scanning_ = false;
      WiFi.scanDelete();
    }
    if (!isConnected()) {
      WiFi.disconnect();  // a scan fails while the station is busy connecting
    }
    return;
  }
  testing_ = false;
  test_ = Test::None;
  tested_ = Settings::WifiNetwork();
  if (surveying_) {
    surveying_ = false;
    WiFi.scanDelete();
  }
  visible_.clear();
  if (!isConnected() || current_ < 0) {
    WiFi.disconnect();
    startAttempt();
  }
}

void WifiConnection::startSurvey() {
  surveyStartMs_ = millis();
  surveying_ = WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING;
}

void WifiConnection::finishSurvey(int found) {
  surveying_ = false;
  std::vector<Visible> visible;
  for (int i = 0; i < found; ++i) {
    Visible v;
    v.ssid = WiFi.SSID(i).c_str();
    v.rssi = WiFi.RSSI(i);
    v.open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
    if (!v.ssid.empty()) {
      visible.push_back(v);
    }
  }
  WiFi.scanDelete();
  std::stable_sort(visible.begin(), visible.end(), [](const Visible &a, const Visible &b) { return a.rssi > b.rssi; });
  visible_.clear();
  for (const Visible &v : visible) {
    const bool known =
        std::any_of(visible_.begin(), visible_.end(), [&](const Visible &other) { return other.ssid == v.ssid; });
    if (!known && visible_.size() < MAX_VISIBLE) {
      visible_.push_back(v);
    }
  }
}

void WifiConnection::startTest(const Settings::WifiNetwork &network) {
  if (surveying_) {
    surveying_ = false;
    WiFi.scanDelete();
  }
  tested_ = network;
  joinedSsid_ = network.ssid;
  current_ = -1;
  testRetried_ = false;
  testGotIp_ = false;
  testFailures_ = 0;
  testReason_ = 0;
  testStartMs_ = millis();
  test_ = Test::Running;
  testing_ = true;
  WiFi.begin(tested_.ssid.c_str(), tested_.password.c_str());
}

void WifiConnection::pollTest() {
  if (testGotIp_) {
    test_ = Test::Passed;
  } else if (testFailures_ >= 2 || millis() - testStartMs_ >= TEST_TIMEOUT_MS) {
    test_ = Test::Failed;
    WiFi.disconnect();
  } else if (testFailures_ == 1 && !testRetried_) {
    testRetried_ = true;
    WiFi.begin(tested_.ssid.c_str(), tested_.password.c_str());
  }
  if (test_ != Test::Running) {
    testing_ = false;
    tested_ = Settings::WifiNetwork();
  }
}

const char *WifiConnection::testReason() const {
  // Joined but no IP address, or no answer at all.
  return testReason_ == 0 ? "no answer from the network" : reasonText(testReason_);
}

void WifiConnection::poll() {
  if (!started_) {
    return;
  }
  if (isConnected()) {
    lastOnlineMs_ = millis();
    offline_ = false;
  } else if (millis() - lastOnlineMs_ >= OFFLINE_AFTER_MS) {
    offline_ = true;  // kept until the next connection, so a `millis()` wrap does not matter
  }
  if (test_ == Test::Running) {
    pollTest();
    return;
  }
  if (surveying_) {
    const int16_t found = WiFi.scanComplete();
    if (found >= 0) {
      finishSurvey(found);
    } else if (found == WIFI_SCAN_FAILED || millis() - surveyStartMs_ >= SCAN_TIMEOUT_MS) {
      WiFi.scanDelete();
      surveying_ = false;
    }
  }
  if (scanning_) {
    const int16_t found = WiFi.scanComplete();
    if (found >= 0) {
      finishScan(found);
    } else if (found == WIFI_SCAN_FAILED || millis() - lastAttemptMs_ >= SCAN_TIMEOUT_MS) {
      WiFi.scanDelete();
      finishScan(0);
    }
    return;
  }
  if (isConnected()) {
    lastAttemptMs_ = millis();
    // NTP needs a network first. Once started, SNTP keeps re-syncing on its own interval and survives reconnects.
    if (!ntpStarted_) {
      ntpStarted_ = true;
      esp_sntp_set_sync_interval(NTP_SYNC_INTERVAL_MS);
      esp_sntp_set_time_sync_notification_cb(onTimeSync);
      configTime(0, 0, NTP_SERVER);
    }
    return;
  }
  if (!setupOpen_ && millis() - lastAttemptMs_ >= RETRY_INTERVAL_MS) {
    startAttempt();
  }
}

bool WifiConnection::isConnected() const {
  return !scanning_ && test_ != Test::Running && WiFi.status() == WL_CONNECTED;
}

bool WifiConnection::isTimeSet() const {
  return timeSynced;
}

const char *WifiConnection::networkName() const {
  const int index = current_;
  return index >= 0 ? networks_[index].ssid.c_str() : "";
}

const char *WifiConnection::reason() const {
  return reasonText(lastFailure_ & 0xFF);
}

const char *WifiConnection::reasonNetwork() const {
  const int index = (lastFailure_ >> 8) - 1;
  return index >= 0 ? networks_[index].ssid.c_str() : "";
}
