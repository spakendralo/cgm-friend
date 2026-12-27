#include "wifisetup.h"

#include <utility>

namespace wifisetup {

namespace {

int hexDigit(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

bool urlDecode(const std::string &text, std::string &out) {
  out.clear();
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '+') {
      out += ' ';
    } else if (text[i] != '%') {
      out += text[i];
    } else {
      const int high = i + 2 < text.size() ? hexDigit(text[i + 1]) : -1;
      const int low = i + 2 < text.size() ? hexDigit(text[i + 2]) : -1;
      if (high < 0 || low < 0 || (high == 0 && low == 0)) {
        return false;  // malformed, or a NUL, which no name or password has
      }
      out += static_cast<char>(high * 16 + low);
      i += 2;
    }
  }
  return true;
}

// The decoded value of a form field, or empty without one.
bool formField(const std::string &body, const std::string &name, std::string &value) {
  value.clear();
  size_t pos = 0;
  while (pos <= body.size()) {
    size_t end = body.find('&', pos);
    if (end == std::string::npos) {
      end = body.size();
    }
    const std::string field = body.substr(pos, end - pos);
    if (field.compare(0, name.size() + 1, name + "=") == 0) {
      return urlDecode(field.substr(name.size() + 1), value);
    }
    pos = end + 1;
  }
  return true;
}

std::string quoted(const std::string &ssid) {
  return "\"" + ssid + "\"";
}

}  // namespace

std::string escapeHtml(const std::string &text) {
  std::string out;
  for (char c : text) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c;
    }
  }
  return out;
}

std::string qrText(const std::string &name, const std::string &password) {
  auto escaped = [](const std::string &text) {
    std::string out;
    for (char c : text) {
      if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') {
        out += '\\';
      }
      out += c;
    }
    return out;
  };
  return "WIFI:T:WPA;S:" + escaped(name) + ";P:" + escaped(password) + ";;";
}

Command parseCommand(const std::string &body, const std::string &token) {
  Command command;
  std::string sent;
  std::string action;
  std::string ssid;
  std::string hidden;
  std::string password;
  if (!formField(body, "token", sent) || !formField(body, "action", action) || !formField(body, "ssid", ssid) ||
      !formField(body, "hidden", hidden) || !formField(body, "password", password) || token.empty() ||
      sent != token) {
    return command;
  }
  if (action == "add") {
    command.kind = Command::Kind::Add;
    command.network = {hidden.empty() ? ssid : hidden, password};
  } else if (action == "anyway") {
    command.kind = Command::Kind::SaveAnyway;
  } else if (action == "forget") {
    command.kind = Command::Kind::Forget;
    command.network.ssid = ssid;
  } else if (action == "survey") {
    command.kind = Command::Kind::Survey;
  }
  return command;
}

void Flow::begin(uint32_t nowMillis, const std::vector<Known> &known) {
  *this = Flow();
  phase_ = Phase::Starting;
  known_ = known;
  lastUseMs_ = nowMillis;
}

void Flow::opened(uint32_t nowMillis, bool ok) {
  if (phase_ != Phase::Starting) {
    return;
  }
  lastUseMs_ = nowMillis;
  phase_ = ok ? Phase::Ready : Phase::Broken;
  if (!ok) {
    say("The access point could not be opened. Close this and try again.", true);
  }
}

void Flow::say(const std::string &message, bool problem) {
  message_ = message;
  problem_ = problem;
}

bool Flow::isBusy() const {
  return phase_ == Phase::Surveying || phase_ == Phase::Testing || phase_ == Phase::Storing;
}

void Flow::store(Action action, const std::string &message) {
  phase_ = Phase::Storing;
  action_ = action;
  storing_ = action;
  say(message);
}

void Flow::command(uint32_t nowMillis, const Command &command) {
  if ((phase_ != Phase::Ready && phase_ != Phase::Connected) || command.kind == Command::Kind::None) {
    return;
  }
  lastUseMs_ = nowMillis;
  phase_ = Phase::Ready;
  if (command.kind == Command::Kind::SaveAnyway) {
    if (canSaveAnyway_) {
      canSaveAnyway_ = false;
      store(Action::Save, "Saving " + quoted(network_.ssid) + "...");
    }
    return;
  }
  canSaveAnyway_ = false;
  passed_ = false;
  network_ = command.network;
  size_t added = 0;
  bool isAdded = false;
  for (const Known &k : known_) {
    if (!k.fromFile) {
      ++added;
      isAdded = isAdded || k.ssid == network_.ssid;
    }
  }
  switch (command.kind) {
    case Command::Kind::Add: {
      const char *wrongName = Settings::ssidProblem(network_.ssid);
      const char *wrongPassword = Settings::wifiPasswordProblem(network_.password);
      if (wrongName != nullptr) {
        say(std::string("The network name ") + wrongName + ".", true);
      } else if (wrongPassword != nullptr) {
        say(std::string("The password ") + wrongPassword + ".", true);
      } else if (!isAdded && added >= Settings::MAX_ADDED_NETWORKS) {
        say(std::to_string(added) + " networks are already added. Forget one of them first.", true);
      } else {
        phase_ = Phase::Testing;
        action_ = Action::Test;
        say("Connecting to " + quoted(network_.ssid) + "...");
      }
      break;
    }
    case Command::Kind::Forget:
      if (isAdded) {
        store(Action::Forget, "Forgetting " + quoted(network_.ssid) + "...");
      }
      break;
    case Command::Kind::Survey:
      phase_ = Phase::Surveying;
      action_ = Action::Survey;
      say("Looking for networks...");
      break;
    case Command::Kind::SaveAnyway:
    case Command::Kind::None: break;
  }
}

void Flow::surveyed() {
  if (phase_ == Phase::Surveying) {
    phase_ = Phase::Ready;
    say("");
  }
}

void Flow::tested(bool passed, const std::string &reason) {
  if (phase_ != Phase::Testing) {
    return;
  }
  if (passed) {
    passed_ = true;
    store(Action::Save, "Connected. Saving " + quoted(network_.ssid) + "...");
    return;
  }
  phase_ = Phase::Ready;
  canSaveAnyway_ = true;
  say("Could not connect to " + quoted(network_.ssid) + ": " + reason, true);
}

void Flow::stored(uint32_t nowMillis, bool ok) {
  if (phase_ != Phase::Storing) {
    return;
  }
  lastUseMs_ = nowMillis;
  phase_ = Phase::Ready;
  const std::string name = quoted(network_.ssid);
  if (storing_ == Action::Forget) {
    say(ok ? "Forgot " + name + "." : "Could not forget " + name + ".", !ok);
  } else if (!ok) {
    canSaveAnyway_ = true;
    say("Could not save " + name + ".", true);
    return;  // the network is still needed for another try
  } else if (passed_) {
    phase_ = Phase::Connected;
    connectedMs_ = nowMillis;
    say("Connected to " + name + " and saved.");
  } else {
    say("Saved " + name + " without a test.");
  }
  network_ = Settings::WifiNetwork();
}

void Flow::phoneJoined(uint32_t nowMillis) {
  lastUseMs_ = nowMillis;
}

void Flow::poll(uint32_t nowMillis) {
  if (phase_ == Phase::Connected && nowMillis - connectedMs_ >= CLOSE_AFTER_SUCCESS_MS) {
    end();
  } else if ((phase_ == Phase::Ready || phase_ == Phase::Broken) && nowMillis - lastUseMs_ >= IDLE_LIMIT_MS) {
    end();
  }
}

void Flow::end() {
  *this = Flow();  // also drops a password that was not saved
}

Flow::Action Flow::takeAction() {
  const Action action = action_;
  action_ = Action::None;
  return action;
}

std::string renderPage(const Flow &flow, const std::vector<WifiConnection::Visible> &visible, const std::string &token,
                       uint32_t version) {
  std::string page =
      "<!doctype html><html lang=en><head><meta charset=utf-8>"
      "<meta name=viewport content='width=device-width,initial-scale=1'><title>dexcom-friend Wi-Fi</title><style>"
      "body{font:17px system-ui,sans-serif;max-width:30em;margin:0 auto;padding:16px;background:#111;color:#eee}"
      "h1{font-size:22px}h2{font-size:18px;margin-top:28px}label{display:block;margin:14px 0 4px}"
      "select,input[type=text],input[type=password]{width:100%;box-sizing:border-box;font:inherit;padding:10px;"
      "background:#222;color:#eee;border:1px solid #666;border-radius:8px}"
      "button{font:inherit;padding:10px 16px;border:0;border-radius:8px;background:#06c;color:#fff;margin-top:14px}"
      "button.minor{background:#444}.known{display:flex;justify-content:space-between;align-items:center;gap:12px;"
      "padding:6px 0;border-bottom:1px solid #333;overflow-wrap:anywhere}.known button{margin:0}"
      ".note{padding:12px;border-radius:8px;background:#143}.note.problem{background:#622}.muted{color:#aaa}"
      "</style></head><body><h1>dexcom-friend Wi-Fi</h1>";
  if (!flow.message().empty()) {
    page += std::string("<p role=status class='note") + (flow.isProblem() ? " problem" : "") + "'>" +
            escapeHtml(flow.message()) + "</p>";
  }
  // The start of a form with its hidden fields.
  auto form = [&](const char *action) {
    return "<form method=post action=/><input type=hidden name=token value='" + escapeHtml(token) +
           "'><input type=hidden name=action value=" + action + ">";
  };

  if (flow.isBusy()) {
    page +=
        "<p>The result also appears on the device's screen. If this page stops working, join the device's Wi-Fi "
        "again.</p><script>setInterval(function(){fetch('/state',{cache:'no-store'}).then(function(r){return r.text()})"
        ".then(function(t){if(t!=='" +
        std::to_string(version) + "')location.replace('/')}).catch(function(){})},1500)</script></body></html>";
    return page;
  }
  if (flow.canSaveAnyway()) {
    page += form("anyway") + "<button class=minor>Save " + escapeHtml(flow.network().ssid) + " anyway</button></form>";
  }

  page += "<h2>Add a network</h2>" + form("add") + "<label for=ssid>Network</label><select id=ssid name=ssid>";
  for (const WifiConnection::Visible &v : visible) {
    const std::string name = escapeHtml(v.ssid);
    page += "<option value='" + name + "'" + (v.ssid == flow.network().ssid ? " selected" : "") + ">" + name +
            (v.open ? " (open)" : "") + "</option>";
  }
  page += std::string(visible.empty() ? "<option value=''>No network found</option>" : "") +
          "</select><label for=hidden>Or the name of a network that is not listed</label>"
          "<input type=text id=hidden name=hidden maxlength=32 autocapitalize=off autocorrect=off spellcheck=false>"
          "<label for=password>Password</label>"
          "<input type=password id=password name=password maxlength=64 autocomplete=off>"
          "<label><input type=checkbox onclick=\"document.getElementById('password').type="
          "this.checked?'text':'password'\"> Show password</label>"
          "<button>Connect and save</button></form>" +
          form("survey") + "<button class=minor>Look for networks again</button></form>";

  page += "<h2>Known networks</h2>";
  for (const Known &k : flow.known()) {
    const std::string name = escapeHtml(k.ssid);
    page += "<div class=known><span>" + name + "</span>";
    if (k.fromFile) {
      page += "<span class=muted>settings file</span>";
    } else {
      page += form("forget") + "<input type=hidden name=ssid value='" + name + "'><button class=minor>Forget</button></form>";
    }
    page += "</div>";
  }
  if (flow.known().empty()) {
    page += "<p class=muted>None yet.</p>";
  }
  return page + "</body></html>";
}

}  // namespace wifisetup

#ifdef ARDUINO

#include <Arduino.h>
#include <DNSServer.h>
#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_random.h>
#include <lwip/sockets.h>

#include <atomic>
#include <cstring>
#include <mutex>

namespace {

constexpr size_t FORM_MAX_BYTES = 1024;  // the longest valid form is about 700 bytes
constexpr int MAX_PHONES = 2;
constexpr uint32_t STOP_TASK_STACK = 3072;

DNSServer dns;
httpd_handle_t server = nullptr;
std::atomic<bool> stopping{false};  // an earlier server is still shutting down

// Shared with the server's task.
std::mutex sharedMutex;
std::string sharedPage;
std::string sharedToken;
uint32_t sharedVersion = 0;
wifisetup::Command sharedCommand;  // submitted, not yet taken by the main loop

std::string randomText(size_t length, const char *alphabet) {
  const size_t count = strlen(alphabet);
  std::string text;
  for (size_t i = 0; i < length; ++i) {
    text += alphabet[esp_random() % count];
  }
  return text;
}

// Closes connections that do not come from the access point's subnet. Without this, the page could also be opened from
// the network the device is connected to. An address of this subnet cannot be faked from there: the answers to it go to
// the access point.
esp_err_t onOpen(httpd_handle_t, int fd) {
  sockaddr_storage peer{};
  socklen_t length = sizeof(peer);
  if (getpeername(fd, reinterpret_cast<sockaddr *>(&peer), &length) != 0) {
    return ESP_FAIL;
  }
  uint8_t address[4] = {};
  if (peer.ss_family == AF_INET) {
    memcpy(address, &reinterpret_cast<sockaddr_in *>(&peer)->sin_addr, 4);
#if CONFIG_LWIP_IPV6
  } else if (peer.ss_family == AF_INET6) {
    // The server's socket takes both; IPv4 peers have the form ::ffff:a.b.c.d.
    const auto *bytes = reinterpret_cast<const uint8_t *>(&reinterpret_cast<sockaddr_in6 *>(&peer)->sin6_addr);
    static const uint8_t MAPPED[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    if (memcmp(bytes, MAPPED, sizeof(MAPPED)) != 0) {
      return ESP_FAIL;
    }
    memcpy(address, bytes + 12, 4);
#endif
  }
  IPAddress own;
  own.fromString(wifisetup::ADDRESS);
  const bool local = address[0] == own[0] && address[1] == own[1] && address[2] == own[2];
  return local ? ESP_OK : ESP_FAIL;
}

esp_err_t sendRedirect(httpd_req_t *request, const char *status, const char *target) {
  httpd_resp_set_status(request, status);
  httpd_resp_set_hdr(request, "Location", target);
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  return httpd_resp_send(request, nullptr, 0);
}

esp_err_t onGet(httpd_req_t *request) {
  const bool state = strcmp(request->uri, "/state") == 0;
  if (!state && strcmp(request->uri, "/") != 0) {
    // Also the addresses phones use to check for a login page, which makes them open this one.
    return sendRedirect(request, "302 Found", "http://10.77.7.1/");
  }
  std::string body;
  {
    std::lock_guard<std::mutex> lock(sharedMutex);
    body = state ? std::to_string(sharedVersion) : sharedPage;
  }
  httpd_resp_set_type(request, state ? "text/plain" : "text/html; charset=utf-8");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  return httpd_resp_send(request, body.data(), static_cast<ssize_t>(body.size()));
}

esp_err_t onPost(httpd_req_t *request) {
  if (request->content_len > FORM_MAX_BYTES) {
    return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Too long");
  }
  std::string body(request->content_len, '\0');
  size_t read = 0;
  while (read < body.size()) {
    const int n = httpd_req_recv(request, &body[read], body.size() - read);
    if (n <= 0) {
      return ESP_FAIL;
    }
    read += static_cast<size_t>(n);
  }
  uint32_t before;
  {
    std::lock_guard<std::mutex> lock(sharedMutex);
    const wifisetup::Command command = wifisetup::parseCommand(body, sharedToken);
    before = sharedVersion;
    if (command.kind != wifisetup::Command::Kind::None) {
      sharedCommand = command;
    }
  }
  // The main loop takes the command within a few passes. Wait for the new page, so the redirect does not show the old.
  for (int i = 0; i < 50; ++i) {
    vTaskDelay(pdMS_TO_TICKS(20));
    std::lock_guard<std::mutex> lock(sharedMutex);
    if (sharedVersion != before) {
      break;
    }
  }
  return sendRedirect(request, "303 See Other", "/");
}

bool startServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.stack_size = 8192;
  config.max_req_hdr_len = 2048;
  config.max_open_sockets = 4;
  config.lru_purge_enable = true;
  config.recv_wait_timeout = 2;
  config.send_wait_timeout = 2;
  config.uri_match_fn = httpd_uri_match_wildcard;
  config.open_fn = onOpen;
  if (httpd_start(&server, &config) != ESP_OK) {
    server = nullptr;
    return false;
  }
  httpd_uri_t get = {};
  get.uri = "/*";
  get.method = HTTP_GET;
  get.handler = onGet;
  httpd_uri_t post = {};
  post.uri = "/";
  post.method = HTTP_POST;
  post.handler = onPost;
  return httpd_register_uri_handler(server, &get) == ESP_OK && httpd_register_uri_handler(server, &post) == ESP_OK;
}

// httpd_stop() waits for a running request, which can take seconds, so it runs in a task of its own.
void stopServer() {
  if (server == nullptr) {
    return;
  }
  httpd_handle_t old = server;
  server = nullptr;
  stopping = true;
  const auto stop = [](void *handle) {
    httpd_stop(handle);
    stopping = false;
    vTaskDelete(nullptr);
  };
  if (xTaskCreate(stop, "setup-stop", STOP_TASK_STACK, old, 1, nullptr) != pdPASS) {
    httpd_stop(old);
    stopping = false;
  }
}

}  // namespace

void WifiSetup::start(const std::vector<wifisetup::Known> &known) {
  if (isActive()) {
    return;
  }
  flow_.begin(millis(), known);
  request_ = Request();
  // Without letters and digits that look alike.
  name_ = "dexcom-friend-" + randomText(4, "0123456789");
  password_ = randomText(10, "abcdefghjkmnpqrstuvwxyz23456789");
  token_ = randomText(20, "abcdefghjkmnpqrstuvwxyz23456789");
  opened_ = false;
  phones_ = 0;
  Serial.println("Wi-Fi setup: starting");
  wifi_.setSetupOpen(true);
  wifi_.startSurvey();
}

bool WifiSetup::open() {
  IPAddress address;
  address.fromString(wifisetup::ADDRESS);
  if (!WiFi.mode(WIFI_AP_STA) || !WiFi.softAPConfig(address, address, IPAddress(255, 255, 255, 0),
                                                      IPAddress(), address)) {
    return false;
  }
  // The radio has one channel: with a connection, the access point has to be on the same one.
  const int channel = wifi_.isConnected() ? WiFi.channel() : 1;
  return WiFi.softAP(name_.c_str(), password_.c_str(), channel, 0, MAX_PHONES) && dns.start(53, "*", address) &&
         startServer();
}

void WifiSetup::close() {
  if (!isActive()) {
    return;
  }
  flow_.end();
  request_ = Request();
  dns.stop();
  stopServer();
  WiFi.AP.end();  // softAPdisconnect() would first replace it by an open one
  {
    std::lock_guard<std::mutex> lock(sharedMutex);
    sharedPage.clear();
    sharedToken.clear();
    sharedCommand = wifisetup::Command();
  }
  password_.clear();
  opened_ = false;
  Serial.println("Wi-Fi setup: closed");
  wifi_.setSetupOpen(false);
}

void WifiSetup::publish() {
  const std::string page = wifisetup::renderPage(flow_, wifi_.survey(), token_, version_ + 1);
  std::lock_guard<std::mutex> lock(sharedMutex);
  sharedVersion = ++version_;
  sharedPage = page;
  sharedToken = token_;
}

void WifiSetup::poll() {
  using wifisetup::Phase;
  if (!isActive()) {
    return;
  }
  const uint32_t now = millis();
  if (!opened_) {
    if (flow_.phase() == Phase::Starting && !wifi_.isSurveying() && !stopping) {
      opened_ = open();
      if (!opened_) {
        Serial.println("Wi-Fi setup: the access point could not be opened");
      }
      flow_.opened(now, opened_);
      publish();
    }
  } else {
    const uint8_t phones = WiFi.softAPgetStationNum();
    if (phones > phones_) {
      flow_.phoneJoined(now);
    }
    phones_ = phones;

    bool changed = false;
    wifisetup::Command command;
    {
      std::lock_guard<std::mutex> lock(sharedMutex);
      std::swap(command, sharedCommand);
    }
    if (command.kind != wifisetup::Command::Kind::None) {
      flow_.command(now, command);
      changed = true;
    }
    if (flow_.phase() == Phase::Surveying && surveyStarted_ && !wifi_.isSurveying()) {
      surveyStarted_ = false;
      flow_.surveyed();
      changed = true;
    }
    if (flow_.phase() == Phase::Testing && wifi_.test() != WifiConnection::Test::Running &&
        wifi_.test() != WifiConnection::Test::None) {
      const bool passed = wifi_.test() == WifiConnection::Test::Passed;
      // A result of an earlier test is not taken for this one: the test starts below, in the pass of its command.
      if (command.kind == wifisetup::Command::Kind::None) {
        flow_.tested(passed, wifi_.testReason());
        changed = true;
      }
    }
    switch (flow_.takeAction()) {
      case wifisetup::Flow::Action::None: break;
      case wifisetup::Flow::Action::Survey:
        wifi_.startSurvey();
        surveyStarted_ = true;
        break;
      case wifisetup::Flow::Action::Test: wifi_.startTest(flow_.network()); break;
      case wifisetup::Flow::Action::Save: request_ = {Request::Kind::Save, flow_.network()}; break;
      case wifisetup::Flow::Action::Forget: request_ = {Request::Kind::Forget, flow_.network()}; break;
    }
    if (changed) {
      publish();
    }
  }
  flow_.poll(now);
  if (!flow_.isActive()) {
    // The time is up. close() does nothing for an ended flow, so hand it one that is not.
    flow_.begin(now, {});
    close();
  }
}

WifiSetup::Request WifiSetup::takeRequest() {
  Request request;
  std::swap(request, request_);
  return request;
}

void WifiSetup::stored(bool ok, const std::vector<wifisetup::Known> &known) {
  flow_.setKnown(known);
  flow_.stored(millis(), ok);
  publish();
}

WifiSetup::View WifiSetup::view() const {
  View view;
  view.phase = flow_.phase();
  view.phoneJoined = phones_ > 0;
  view.name = name_;
  view.password = password_;
  view.message = flow_.message();
  view.problem = flow_.isProblem();
  return view;
}

#endif
