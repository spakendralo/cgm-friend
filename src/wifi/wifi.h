#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "../settings/settings.h"

// Keeps the device on one of the known Wi-Fi networks and its clock set over NTP.
class WifiConnection {
 public:
  using Networks = std::vector<Settings::WifiNetwork>;

  // A network in range. The name comes from its router and can hold any characters.
  struct Visible {
    std::string ssid;
    int32_t rssi = 0;
    bool open = false;
  };

  enum class Test { None, Running, Passed, Failed };

  // Starts connecting to one of the networks, of which there may be none. Does not wait for the connection.
  void begin(const Networks &networks);

  // Changes the known networks. A connection to one that is no longer known is dropped.
  void setNetworks(const Networks &networks);

  // While Wi-Fi setup is open, the connection is kept, but no attempts are made on their own: they would move the radio
  // to other channels and drop the phone from the access point.
  void setSetupOpen(bool open);

  // The next three are for Wi-Fi setup, while it is open. A survey lists the networks in range, strongest first and each
  // name once. It has finished when isSurveying() is false.
  void startSurvey();
  bool isSurveying() const { return surveying_; }
  const std::vector<Visible> &survey() const { return visible_; }

  // Joins a network to see whether that works, for at most 20 s. It stays connected when the test passes.
  void startTest(const Settings::WifiNetwork &network);
  Test test() const { return test_; }
  // Why the test failed.
  const char *testReason() const;

  // Call from the main loop. Finishes a network scan, or starts a new attempt when the connection has been down too
  // long. Never blocks.
  void poll();

  bool isConnected() const;

  // Without a connection for at least a minute.
  bool isOffline() const { return offline_; }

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
  void finishSurvey(int found);
  void pollTest();

  Networks networks_;
  std::string joinedSsid_;  // the network last joined or tried, which may not be in `networks_`
  bool started_ = false;
  bool scanning_ = false;
  bool ntpStarted_ = false;
  uint32_t lastAttemptMs_ = 0;
  bool offline_ = false;
  uint32_t lastOnlineMs_ = 0;

  bool setupOpen_ = false;
  bool surveying_ = false;
  uint32_t surveyStartMs_ = 0;
  std::vector<Visible> visible_;
  Test test_ = Test::None;
  Settings::WifiNetwork tested_;
  bool testRetried_ = false;
  uint32_t testStartMs_ = 0;
  // Written by the Wi-Fi event task while a test runs.
  std::atomic<bool> testing_{false};
  std::atomic<bool> testGotIp_{false};
  std::atomic<uint8_t> testFailures_{0};
  std::atomic<uint8_t> testReason_{0};
  // Index into `networks_` of the network being tried or connected, or -1 before the first one is chosen.
  // Read by the Wi-Fi event task.
  std::atomic<int> current_{-1};
  // The last failure, written by the Wi-Fi event task: reason in the low byte, network index + 1 above it.
  std::atomic<uint16_t> lastFailure_{0};
};
