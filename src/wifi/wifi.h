#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "../settings/settings.h"

// Keeps the device on one of the configured Wi-Fi networks and its clock set over NTP.
class WifiConnection {
 public:
  // Starts connecting to a network from the settings. Does not wait for the connection.
  void begin(const Settings &settings);

  // Call from the main loop. Finishes a network scan, or starts a new attempt when the connection has been down too
  // long. Never blocks.
  void poll();

  bool isConnected() const;

  // True once the clock has been set over NTP since startup.
  bool isTimeSet() const;

  // Name of the network that is connected or being tried, or "" while the first scan runs.
  const char *networkName() const;

  // Short reason for the last lost or failed connection, or "" when there is none yet.
  const char *reason() const;

  // Name of the network that `reason()` happened on, or "" when there is no reason yet.
  const char *reasonNetwork() const;

 private:
  void startAttempt();
  void finishScan(int found);
  void join(int index);

  std::vector<Settings::WifiNetwork> networks_;
  bool started_ = false;
  bool scanning_ = false;
  bool ntpStarted_ = false;
  uint32_t lastAttemptMs_ = 0;
  // Index into `networks_` of the network being tried or connected, or -1 before the first one is chosen.
  // Read by the Wi-Fi event task.
  std::atomic<int> current_{-1};
  // The last failure, written by the Wi-Fi event task: reason in the low byte, network index + 1 above it.
  std::atomic<uint16_t> lastFailure_{0};
};
