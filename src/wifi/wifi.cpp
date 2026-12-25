#include "wifi.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_sntp.h>

namespace {

constexpr const char *NTP_SERVER = "pool.ntp.org";
// The spec requires a sync at least every 6 hours.
constexpr uint32_t NTP_SYNC_INTERVAL_MS = 3UL * 60 * 60 * 1000;
// The core retries most failures itself. This is the fallback for reasons it gives up on, and with several
// networks, the point at which another network is chosen.
constexpr uint32_t RETRY_INTERVAL_MS = 30UL * 1000;
// An active scan of all channels takes a few seconds. A scan that has not finished by then is given up.
constexpr uint32_t SCAN_TIMEOUT_MS = 10UL * 1000;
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

void WifiConnection::begin(const Settings &settings) {
  networks_ = settings.wifiNetworks;
  if (networks_.empty()) {
    return;
  }

  WiFi.onEvent(
      [this](arduino_event_id_t, arduino_event_info_t info) {
        const uint8_t reason = info.wifi_sta_disconnected.reason;
        const int index = current_;
        // Our own disconnect before a retry or scan is not a failure worth reporting.
        if (reason != WIFI_REASON_ASSOC_LEAVE && index >= 0) {
          lastFailure_ = static_cast<uint16_t>(((index + 1) << 8) | reason);
        }
      },
      ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  started_ = true;
  startAttempt();
}

void WifiConnection::startAttempt() {
  lastAttemptMs_ = millis();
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
  WiFi.begin(networks_[index].ssid.c_str(), networks_[index].password.c_str());
}

void WifiConnection::poll() {
  if (!started_) {
    return;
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
  if (millis() - lastAttemptMs_ >= RETRY_INTERVAL_MS) {
    startAttempt();
  }
}

bool WifiConnection::isConnected() const {
  return !scanning_ && WiFi.status() == WL_CONNECTED;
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
