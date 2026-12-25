#pragma once

#include <cstdint>
#include <string>

#include "../settings/settings.h"

// Keeps the device on the configured Wi-Fi network and its clock set over NTP.
class WifiConnection {
 public:
  // Starts connecting to the network from the settings. Does not wait for the connection.
  void begin(const Settings &settings);

  // Call from the main loop. Starts a new attempt when the connection has been down too long. Never blocks.
  void poll();

  bool isConnected() const;

  // True once the clock has been set over NTP since startup.
  bool isTimeSet() const;

  // Short reason for the last lost or failed connection, or "" when there is none yet.
  const char *reason() const;

 private:
  void connect();

  std::string ssid_;
  std::string password_;
  bool started_ = false;
  bool ntpStarted_ = false;
  uint32_t lastAttemptMs_ = 0;
  volatile uint8_t lastReason_ = 0;
};
