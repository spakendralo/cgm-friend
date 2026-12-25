#include "wifi.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_sntp.h>

#include <atomic>

namespace {

constexpr const char *NTP_SERVER = "pool.ntp.org";
// The spec requires a sync at least every 6 hours.
constexpr uint32_t NTP_SYNC_INTERVAL_MS = 3UL * 60 * 60 * 1000;
// The core retries most failures itself. This is the fallback for reasons it gives up on.
constexpr uint32_t RETRY_INTERVAL_MS = 30UL * 1000;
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
  ssid_ = settings.wifiSsid;
  password_ = settings.wifiPassword;

  WiFi.onEvent(
      [this](arduino_event_id_t, arduino_event_info_t info) {
        const uint8_t reason = info.wifi_sta_disconnected.reason;
        // Our own disconnect before a retry is not a failure worth reporting.
        if (reason != WIFI_REASON_ASSOC_LEAVE) {
          lastReason_ = reason;
        }
      },
      ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  started_ = true;
  connect();
}

void WifiConnection::connect() {
  lastAttemptMs_ = millis();
  WiFi.begin(ssid_.c_str(), password_.c_str());
}

void WifiConnection::poll() {
  if (!started_) {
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
    connect();
  }
}

bool WifiConnection::isConnected() const {
  return WiFi.status() == WL_CONNECTED;
}

bool WifiConnection::isTimeSet() const {
  return timeSynced;
}

const char *WifiConnection::reason() const {
  return reasonText(lastReason_);
}
