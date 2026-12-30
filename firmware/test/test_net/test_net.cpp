#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <unity.h>

#include <cstring>
#include <map>
#include <string>

#include "core/log.h"
#include "net/device_info.h"
#include "net/image_type.h"
#include "net/improv.h"
#include "net/log_cursor.h"
#include "net/message_assembler.h"
#include "net/same_origin.h"
#include "net/settings.h"
#include "net/shared_text.h"
#include "net/socket_probe.h"
#include "net/telnet_log.h"
#include "net/update_guard.h"
#include "net/web_file.h"
#include "net/wifi_manager.h"

using namespace lpu;

void setUp() {}
void tearDown() {}

namespace {

class MemoryStore : public KeyValueStore {
 public:
  bool getString(const char* key, char* out, size_t outSize) override {
    const auto found = values.find(key);
    if (found == values.end() || found->second.size() >= outSize) return false;
    snprintf(out, outSize, "%s", found->second.c_str());
    return true;
  }
  bool putString(const char* key, const char* value) override {
    TEST_ASSERT_LESS_OR_EQUAL(15, strlen(key));
    values[key] = value;
    return true;
  }
  bool remove(const char* key) override { return values.erase(key) > 0; }
  std::map<std::string, std::string> values;
};

constexpr uint8_t kMac[6] = {0x24, 0x0a, 0xc4, 0x01, 0x1a, 0x2b};

uint32_t randomState = 1;
uint32_t fakeRandom() { return randomState = randomState * 1664525u + 1013904223u; }

// ---- settings

void test_device_names() {
  TEST_ASSERT_TRUE(isValidDeviceName("train-1"));
  TEST_ASSERT_TRUE(isValidDeviceName("x"));
  TEST_ASSERT_TRUE(isValidDeviceName("abcdefghijklmnopqrstuvwx"));  // 24
  for (const char* bad : {"", "-train", "train-", "Train", "my train", "z\xC3\xBCg", "a.b",
                          "abcdefghijklmnopqrstuvwxy"}) {
    TEST_ASSERT_FALSE_MESSAGE(isValidDeviceName(bad), bad);
  }
  char name[kDeviceNameSize];
  TEST_ASSERT_TRUE(normalizeDeviceName("Arctic Express_2", name, sizeof(name)));
  TEST_ASSERT_EQUAL_STRING("arctic-express-2", name);
  TEST_ASSERT_FALSE(normalizeDeviceName("Z\xC3\xBCg", name, sizeof(name)));
  TEST_ASSERT_FALSE(normalizeDeviceName("abcdefghijklmnopqrstuvwxy", name, sizeof(name)));
}

void test_settings_first_start_and_reload() {
  MemoryStore store;
  NetSettings first(store);
  first.load(kMac);
  TEST_ASSERT_EQUAL_STRING("brinode-1a2b", first.deviceName());
  TEST_ASSERT_TRUE(isValidDeviceName(first.deviceName()));
  TEST_ASSERT_FALSE(first.hasWifi());
  first.ensurePasswords(fakeRandom);
  TEST_ASSERT_EQUAL(10, strlen(first.ownPassword()));
  TEST_ASSERT_EQUAL(12, strlen(first.updatePassword()));
  TEST_ASSERT_NULL(strstr(first.updatePassword(), first.ownPassword()));

  TEST_ASSERT_TRUE(first.setDeviceName("train"));
  TEST_ASSERT_FALSE(first.setDeviceName("Not valid"));
  first.setWifi("Home", "secret123");

  NetSettings second(store);
  second.load(kMac);
  second.ensurePasswords(fakeRandom);
  TEST_ASSERT_EQUAL_STRING("train", second.deviceName());
  TEST_ASSERT_EQUAL_STRING("Home", second.ssid());
  TEST_ASSERT_EQUAL_STRING("secret123", second.wifiPassword());
  TEST_ASSERT_EQUAL_STRING(first.ownPassword(), second.ownPassword());
  TEST_ASSERT_EQUAL_STRING(first.updatePassword(), second.updatePassword());

  store.values["name"] = "Bad Name";
  second.load(kMac);
  TEST_ASSERT_EQUAL_STRING("brinode-1a2b", second.deviceName());
}

void test_random_password_is_readable() {
  char password[200];
  randomPassword(password, sizeof(password), fakeRandom);
  TEST_ASSERT_EQUAL(199, strlen(password));
  // Safe in secrets.ini and on a command line, no characters that look alike.
  TEST_ASSERT_EQUAL(199, strspn(password, "abcdefghjkmnpqrstuvwxyz23456789"));
}

// ---- Wi-Fi

class FakeDriver : public WifiDriver {
 public:
  void connect(const char* s, const char* p) override {
    ssid = s;
    password = p;
    ++connects;
    linked = false;
  }
  void disconnect() override {
    ssid.clear();
    linked = false;
  }
  bool connected() override { return linked; }
  Failure failure() override { return reason; }
  void startAccessPoint(const char* s, const char*) override { accessPoint = s; }
  void stopAccessPoint() override { accessPoint.clear(); }
  int accessPointClients() override { return clients; }
  bool startScan() override {
    scan = Scan::Running;
    return scanPossible;
  }
  Scan scanState(WifiNetworkList& results) override {
    if (scan == Scan::Done) results.add("Home", -50, true);
    return scan;
  }

  std::string ssid, password, accessPoint;
  int connects = 0;
  int clients = 0;
  bool linked = false;
  bool scanPossible = true;
  Failure reason = Failure::None;
  Scan scan = Scan::Done;
};

struct WifiFixture {
  explicit WifiFixture(bool known) {
    settings.load(kMac);
    settings.ensurePasswords(fakeRandom);
    if (known) settings.setWifi("Home", "secret123");
    wifi.begin(now);
  }
  void run(uint32_t ms) {
    for (const uint32_t end = now + ms; now != end;) wifi.update(now += 100);
  }
  // Close to the overflow of millis().
  uint32_t now = 0xFFFFFFFFu - 30295u;
  MemoryStore store;
  NetSettings settings{store};
  FakeDriver driver;
  WifiManager wifi{driver, settings};
};

void test_wifi_without_known_network() {
  WifiFixture f(false);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::AccessPoint);
  TEST_ASSERT_EQUAL_STRING("brinode-1a2b", f.driver.accessPoint.c_str());
  f.run(300000);
  TEST_ASSERT_EQUAL(0, f.driver.connects);

  f.settings.setDeviceName("train");
  f.wifi.nameChanged();
  TEST_ASSERT_EQUAL_STRING("train", f.driver.accessPoint.c_str());
}

void test_wifi_known_network() {
  WifiFixture f(true);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::Connecting);
  TEST_ASSERT_EQUAL_STRING("Home", f.driver.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("secret123", f.driver.password.c_str());
  f.run(3000);
  f.driver.linked = true;
  f.run(100);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::Online);
  TEST_ASSERT_TRUE(f.driver.accessPoint.empty());

  // Short loss: reconnects without opening the access point.
  f.driver.linked = false;
  f.run(5000);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::Connecting);
  f.driver.linked = true;
  f.run(100);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::Online);
}

void test_wifi_falls_back_to_access_point_and_returns() {
  WifiFixture f(true);
  f.run(WifiManager::kConnectTimeoutMs + 100);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::AccessPoint);
  TEST_ASSERT_FALSE(f.driver.accessPoint.empty());
  TEST_ASSERT_EQUAL(1, f.driver.connects);

  // Nobody is thrown out of the access point by a search.
  f.driver.clients = 1;
  f.run(5 * WifiManager::kRetryIntervalMs);
  TEST_ASSERT_EQUAL(1, f.driver.connects);

  f.driver.clients = 0;
  f.run(WifiManager::kRetryIntervalMs);
  TEST_ASSERT_EQUAL(2, f.driver.connects);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::AccessPoint);  // stays reachable meanwhile
  f.driver.linked = true;
  f.run(100);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::Online);
  TEST_ASSERT_TRUE(f.driver.accessPoint.empty());
}

void test_wifi_join_new_network() {
  WifiFixture f(false);
  f.wifi.join("Garden", "flowers99", f.now);
  TEST_ASSERT_TRUE(f.wifi.joinResult() == JoinResult::Pending);
  TEST_ASSERT_EQUAL_STRING("Garden", f.wifi.ssid());
  TEST_ASSERT_FALSE(f.settings.hasWifi());  // not before it works
  f.run(1000);
  f.driver.linked = true;
  f.run(100);
  TEST_ASSERT_TRUE(f.wifi.joinResult() == JoinResult::Joined);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::Online);
  TEST_ASSERT_EQUAL_STRING("Garden", f.settings.ssid());
  TEST_ASSERT_EQUAL_STRING("flowers99", f.settings.wifiPassword());
}

void test_wifi_failed_join_keeps_old_network() {
  WifiFixture f(true);
  f.driver.linked = true;
  f.run(100);
  f.wifi.join("Garden", "wrong-one", f.now);
  f.driver.reason = WifiDriver::Failure::WrongPassword;
  f.run(WifiManager::kConnectTimeoutMs);
  TEST_ASSERT_TRUE(f.wifi.joinResult() == JoinResult::WrongPassword);
  TEST_ASSERT_EQUAL_STRING("Home", f.settings.ssid());
  TEST_ASSERT_EQUAL_STRING("Home", f.driver.ssid.c_str());
  f.driver.linked = true;
  f.run(100);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::Online);
  TEST_ASSERT_TRUE(f.driver.accessPoint.empty());
}

void test_wifi_failed_first_join_keeps_access_point() {
  WifiFixture f(false);
  f.wifi.join("Garden", "wrong-one", f.now);
  f.driver.reason = WifiDriver::Failure::NotFound;
  f.run(WifiManager::kConnectTimeoutMs);
  TEST_ASSERT_TRUE(f.wifi.joinResult() == JoinResult::NotFound);
  TEST_ASSERT_TRUE(f.wifi.mode() == WifiMode::AccessPoint);
  TEST_ASSERT_FALSE(f.settings.hasWifi());
}

void test_wifi_scan_pauses_joining() {
  WifiFixture f(true);
  f.run(15000);
  f.wifi.startScan();
  TEST_ASSERT_TRUE(f.wifi.scanning());
  TEST_ASSERT_TRUE(f.driver.ssid.empty());  // the radio cannot do both
  f.run(10000);
  f.wifi.join("Garden", "flowers99", f.now);  // chosen from an older list
  TEST_ASSERT_EQUAL(1, f.driver.connects);
  f.driver.scan = WifiDriver::Scan::Done;
  f.run(100);
  TEST_ASSERT_FALSE(f.wifi.scanning());
  TEST_ASSERT_EQUAL(1, f.wifi.networks().count());
  TEST_ASSERT_EQUAL_STRING("Garden", f.driver.ssid.c_str());
  f.run(WifiManager::kConnectTimeoutMs - 200);  // the full time again
  TEST_ASSERT_TRUE(f.wifi.joinResult() == JoinResult::Pending);

  f.driver.scanPossible = false;
  f.wifi.startScan();
  TEST_ASSERT_FALSE(f.wifi.scanning());
  TEST_ASSERT_EQUAL_STRING("Garden", f.driver.ssid.c_str());
}

// ---- updates

void test_guard_normal_start() {
  MemoryStore store;
  UpdateGuard guard(store);
  guard.begin("app0", false, 0);
  TEST_ASSERT_TRUE(guard.outcome() == UpdateGuard::Outcome::None);
  TEST_ASSERT_TRUE(guard.update(1000000, WifiMode::AccessPoint) == UpdateGuard::Action::None);
}

void test_guard_confirms_in_network() {
  MemoryStore store;
  UpdateGuard(store).expect("app1", false);
  UpdateGuard guard(store);
  guard.begin("app1", true, 1000);
  TEST_ASSERT_TRUE(guard.update(5000, WifiMode::Connecting) == UpdateGuard::Action::None);
  TEST_ASSERT_TRUE(guard.update(6000, WifiMode::Online) == UpdateGuard::Action::None);
  TEST_ASSERT_TRUE(guard.update(12000, WifiMode::Connecting) == UpdateGuard::Action::None);
  TEST_ASSERT_TRUE(guard.update(20000, WifiMode::Online) == UpdateGuard::Action::None);
  TEST_ASSERT_TRUE(guard.update(29999, WifiMode::Online) == UpdateGuard::Action::None);
  TEST_ASSERT_TRUE(guard.update(30000, WifiMode::Online) == UpdateGuard::Action::Confirm);
  TEST_ASSERT_TRUE(guard.update(30010, WifiMode::Online) == UpdateGuard::Action::None);
  TEST_ASSERT_TRUE(guard.outcome() == UpdateGuard::Outcome::Confirmed);
  TEST_ASSERT_TRUE(store.values.empty());
}

void test_guard_rolls_back_without_network() {
  MemoryStore store;
  UpdateGuard(store).expect("app1", false);
  UpdateGuard guard(store);
  guard.begin("app1", true, 0);
  // The own access point does not count: the update came through the known network.
  TEST_ASSERT_TRUE(guard.update(UpdateGuard::kTimeoutMs - 1, WifiMode::AccessPoint) ==
                   UpdateGuard::Action::None);
  TEST_ASSERT_TRUE(guard.update(UpdateGuard::kTimeoutMs, WifiMode::AccessPoint) ==
                   UpdateGuard::Action::Rollback);
  TEST_ASSERT_TRUE(guard.update(UpdateGuard::kTimeoutMs + 10, WifiMode::AccessPoint) ==
                   UpdateGuard::Action::None);

  UpdateGuard previous(store);  // the old firmware after the restart
  previous.begin("app0", false, 0);
  TEST_ASSERT_TRUE(previous.outcome() == UpdateGuard::Outcome::RolledBack);
  UpdateGuard nextStart(store);
  nextStart.begin("app0", false, 0);
  TEST_ASSERT_TRUE(nextStart.outcome() == UpdateGuard::Outcome::None);
}

void test_guard_accepts_access_point_if_update_came_that_way() {
  MemoryStore store;
  UpdateGuard(store).expect("app1", true);
  UpdateGuard guard(store);
  guard.begin("app1", true, 0);
  guard.update(100, WifiMode::AccessPoint);
  TEST_ASSERT_TRUE(guard.update(100 + UpdateGuard::kSettleMs, WifiMode::AccessPoint) ==
                   UpdateGuard::Action::Confirm);
}

void test_image_type() {
  uint8_t data[16] = {0xE9, 0x06};
  TEST_ASSERT_TRUE(detectImageType(data, sizeof(data)) == ImageType::Firmware);
  TEST_ASSERT_TRUE(detectImageType(data, 15) == ImageType::Unknown);
  data[0] = 0;
  TEST_ASSERT_TRUE(detectImageType(data, sizeof(data)) == ImageType::Unknown);
  memcpy(data + 8, "littlefs", 8);
  TEST_ASSERT_TRUE(detectImageType(data, sizeof(data)) == ImageType::FileSystem);
}

void test_same_origin() {
  TEST_ASSERT_TRUE(isSameOrigin("", "train.local"));  // curl and scripts
  TEST_ASSERT_TRUE(isSameOrigin("http://train.local", "train.local"));
  TEST_ASSERT_TRUE(isSameOrigin("http://10.0.0.5:8080", "10.0.0.5:8080"));
  TEST_ASSERT_FALSE(isSameOrigin("http://evil.example", "train.local"));
  TEST_ASSERT_FALSE(isSameOrigin("http://train.local.evil.example", "train.local"));
  TEST_ASSERT_FALSE(isSameOrigin("null", "train.local"));
}

// ---- messages in pieces

void test_message_assembler() {
  using Assembler = MessageAssembler<2, 8>;
  using Result = Assembler::Result;
  Assembler assembler;
  uint32_t gone = 0;
  const auto add = [&](uint32_t client, bool starts, bool ends, const char* text) {
    return assembler.add(client, starts, ends, reinterpret_cast<const uint8_t*>(text), strlen(text),
                         [&](uint32_t id) { return id != gone; });
  };
  const auto text = [&] {
    return std::string(reinterpret_cast<const char*>(assembler.text()), assembler.length());
  };
  TEST_ASSERT_TRUE(add(1, true, true, "whole") == Result::Complete);
  TEST_ASSERT_EQUAL_STRING("whole", text().c_str());
  // Two clients at the same time, one message exactly as long as allowed.
  TEST_ASSERT_TRUE(add(1, true, false, "st") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(2, true, false, "1234") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(1, false, false, "o") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(2, false, true, "5678") == Result::Complete);
  TEST_ASSERT_EQUAL_STRING("12345678", text().c_str());
  TEST_ASSERT_TRUE(add(1, false, true, "p") == Result::Complete);
  TEST_ASSERT_EQUAL_STRING("stop", text().c_str());

  TEST_ASSERT_TRUE(add(1, true, true, "123456789") == Result::Rejected);
  TEST_ASSERT_TRUE(add(1, true, false, "12345") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(1, false, true, "6789") == Result::Rejected);
  TEST_ASSERT_TRUE(add(1, false, true, "x") == Result::Rejected);  // continues nothing
  TEST_ASSERT_TRUE(add(1, true, false, "x") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(1, true, true, "x") == Result::Rejected);  // the first one is lost

  // Clients that left in the middle of a message do not take the room of others.
  TEST_ASSERT_TRUE(add(1, true, false, "a") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(2, true, false, "b") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(3, true, true, "c") == Result::Rejected);
  gone = 1;
  TEST_ASSERT_TRUE(add(3, true, true, "c") == Result::Complete);
}

void test_message_assembler_long() {
  using Assembler = MessageAssembler<2, 4>;
  using Result = Assembler::Result;
  Assembler assembler;
  uint8_t buffer[10];
  assembler.setLongBuffer(buffer, sizeof(buffer));
  uint32_t gone = 0;
  const auto add = [&](uint32_t client, bool starts, bool ends, const char* text) {
    return assembler.add(client, starts, ends, reinterpret_cast<const uint8_t*>(text), strlen(text),
                         [&](uint32_t id) { return id != gone; });
  };
  const auto text = [&] {
    return std::string(reinterpret_cast<const char*>(assembler.text()), assembler.length());
  };
  TEST_ASSERT_TRUE(add(1, true, false, "123") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(1, false, false, "456") == Result::Incomplete);
  TEST_ASSERT_TRUE(add(2, true, true, "stop") == Result::Complete);  // short ones still work
  TEST_ASSERT_FALSE(assembler.isLong());
  TEST_ASSERT_EQUAL_STRING("stop", text().c_str());
  TEST_ASSERT_TRUE(add(1, false, true, "7890") == Result::Complete);
  TEST_ASSERT_TRUE(assembler.isLong());
  TEST_ASSERT_EQUAL_STRING("1234567890", text().c_str());
  // Not read yet.
  TEST_ASSERT_TRUE(add(2, true, true, "abcdef") == Result::Rejected);
  TEST_ASSERT_EQUAL_MEMORY("1234567890", buffer, 10);
  assembler.releaseLong();
  TEST_ASSERT_TRUE(add(2, true, true, "abcdef") == Result::Complete);
  assembler.releaseLong();
  // Rejected and abandoned messages give the buffer back.
  TEST_ASSERT_TRUE(add(1, true, true, "12345678901") == Result::Rejected);
  TEST_ASSERT_TRUE(add(1, true, false, "abcdef") == Result::Incomplete);
  gone = 1;
  TEST_ASSERT_TRUE(add(2, true, true, "abcdef") == Result::Complete);
  TEST_ASSERT_EQUAL_STRING("abcdef", text().c_str());
}

// ---- info

void test_info_json() {
  DeviceInfo info;
  info.version = {"0.1.0", "0a1b2c3d", "core2"};
  info.name = "train";
  info.bootId = 7;
  info.uptimeMs = 4000000000u;
  info.webFiles = true;
  info.wifiMode = WifiMode::Online;
  info.ssid = "My \"net\"\\\n";
  info.rssi = -61;
  info.accessPoint = "24:0A:C4:01:1A:2B";
  info.channel = 11;
  SharedText<kDeviceInfoJsonSize> shared;
  shared.write([&](char* out, size_t size) { return formatDeviceInfo(info, out, size); });
  std::string json;
  shared.read([&](const char* text, size_t length) { json.assign(text, length); });
  TEST_ASSERT_EQUAL_STRING(
      "{\"version\":\"0.1.0\",\"commit\":\"0a1b2c3d\",\"env\":\"core2\",\"board\":\"\","
      "\"name\":\"train\",\"bootId\":7,\"uptimeMs\":4000000000,\"resetReason\":\"\",\"partition\":"
      "\"\","
      "\"lastUpdate\":\"\",\"updateProgress\":-1,\"heapFree\":0,\"heapMinimum\":0,"
      "\"heapLargestBlock\":0,"
      "\"psramFree\":0,\"webFiles\":true,\"wifiMode\":\"client\","
      "\"ssid\":\"My "
      "\\\"net\\\"\\\\\\u000a\",\"ip\":\"\",\"rssi\":-61,\"bssid\":\"24:0A:C4:01:1A:2B\","
      "\"channel\":11}",
      json.c_str());

  char small[100];
  TEST_ASSERT_EQUAL(0, formatDeviceInfo(info, small, sizeof(small)));

  // The longest values that can occur must fit.
  const std::string control(kSsidSize - 1, '\x01');
  info.version = {"10.20.30-beta.11", "0a1b2c3d-dirty", "core-basic"};
  info.board = "Core Basic";
  info.name = "abcdefghijklmnopqrstuvwx";
  info.resetReason = "supply voltage too low";
  info.partition = "app0";
  info.lastUpdate = "onProbation";
  info.bootId = info.heapFree = info.heapMinimum = info.heapLargestBlock = info.psramFree =
      0xFFFFFFFFu;
  info.wifiMode = WifiMode::AccessPoint;
  info.ssid = control.c_str();
  info.ip = "255.255.255.255";
  char full[kDeviceInfoJsonSize];
  TEST_ASSERT_GREATER_THAN(0, formatDeviceInfo(info, full, sizeof(full)));
}

// ---- log streams

LogRecord storage[8];

void resetLog() { Logger::instance().begin(storage, 8, nullptr); }

void test_log_cursor() {
  resetLog();
  LogCursor cursor;
  char line[kLogLineSize];
  cursor.rewind();
  TEST_ASSERT_EQUAL(0, cursor.next(line, sizeof(line)));
  LOG_I("x", "one");
  LOG_I("x", "two");
  TEST_ASSERT_GREATER_THAN(0, cursor.next(line, sizeof(line)));
  TEST_ASSERT_NOT_NULL(strstr(line, "x: one"));
  for (int i = 0; i < 10; ++i) LOG_I("x", "line %d", i);
  const size_t length = cursor.next(line, sizeof(line));
  TEST_ASSERT_EQUAL(strlen(line), length);
  TEST_ASSERT_EQUAL_STRING("... 3 lines missed ...", line);
  cursor.next(line, sizeof(line));
  TEST_ASSERT_NOT_NULL(strstr(line, "x: line 2"));
}

uint16_t testPort() { return static_cast<uint16_t>(20000 + getpid() % 20000); }

int connectTo(uint16_t port, int receiveBuffer = 0) {
  const int client = socket(AF_INET, SOCK_STREAM, 0);
  if (receiveBuffer) {
    setsockopt(client, SOL_SOCKET, SO_RCVBUF, &receiveBuffer, sizeof(receiveBuffer));
  }
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(port);
  TEST_ASSERT_EQUAL(0, connect(client, reinterpret_cast<sockaddr*>(&address), sizeof(address)));
  return client;
}

std::string readAvailable(int client) {
  char buffer[4096];
  const ssize_t length = recv(client, buffer, sizeof(buffer), MSG_DONTWAIT);
  return length > 0 ? std::string(buffer, static_cast<size_t>(length)) : std::string();
}

void test_telnet_stream() {
  resetLog();
  TelnetLog telnet;
  TEST_ASSERT_TRUE(telnet.begin(testPort()));
  LOG_I("x", "before");
  const int first = connectTo(testPort());
  const int second = connectTo(testPort());
  for (int i = 0; i < 5; ++i) telnet.update();
  const int third = connectTo(testPort());  // one too many
  for (int i = 0; i < 5; ++i) telnet.update();
  TEST_ASSERT_EQUAL(2, telnet.clientCount());
  LOG_I("x", "after");
  telnet.update();
  usleep(1000);
  const std::string text = readAvailable(first);
  TEST_ASSERT_TRUE(text.find("I x: before\r\n") != std::string::npos);
  TEST_ASSERT_TRUE(text.find("I x: after\r\n") != std::string::npos);
  TEST_ASSERT_TRUE(readAvailable(second) == text);
  char byte;
  TEST_ASSERT_EQUAL(0, recv(third, &byte, 1, 0));

  send(first, "hello\r\n", 7, 0);  // ignored
  telnet.update();
  TEST_ASSERT_EQUAL(2, telnet.clientCount());
  close(first);
  usleep(1000);
  for (int i = 0; i < 3; ++i) telnet.update();
  TEST_ASSERT_EQUAL(1, telnet.clientCount());
  close(second);
  close(third);
}

// A viewer that does not read must neither block the app loop nor get broken lines.
void test_telnet_slow_client() {
  resetLog();
  TelnetLog telnet;
  TEST_ASSERT_TRUE(telnet.begin(testPort()));
  const int client = connectTo(testPort(), 2048);
  telnet.update();
  const std::string longText(150, 'y');
  for (int i = 0; i < 50000; ++i) {
    LOG_I("x", "%s", longText.c_str());
    if (i % 4 == 0) telnet.update();
  }
  std::string received;
  for (int idle = 0; idle < 5;) {
    const std::string part = readAvailable(client);
    received += part;
    idle = part.empty() ? idle + 1 : 0;
    telnet.update();
    if (part.empty()) usleep(2000);
  }
  TEST_ASSERT_TRUE(received.find("lines missed") != std::string::npos);
  size_t start = 0;
  for (size_t end; (end = received.find("\r\n", start)) != std::string::npos; start = end + 2) {
    const char first = received[start];
    TEST_ASSERT_TRUE(first == '[' || first == '.');
  }
  TEST_ASSERT_EQUAL(received.size(), start);
  close(client);
}

SocketProbe::State runProbe(SocketProbe& probe, TelnetLog& telnet) {
  SocketProbe::State state = SocketProbe::State::Connecting;
  for (int i = 0; i < 100; ++i) {
    telnet.update();
    state = probe.update();
    if (state == SocketProbe::State::Found || state == SocketProbe::State::Failed) break;
    usleep(500);
  }
  return state;
}

void test_probe_against_telnet() {
  resetLog();
  TelnetLog telnet;
  TEST_ASSERT_TRUE(telnet.begin(testPort()));
  for (int i = 0; i < 6; ++i) LOG_I("x", "some other line to fill the window %d", i);
  LOG_I("x", "needle 1");
  SocketProbe probe;
  TEST_ASSERT_TRUE(probe.begin(testPort(), "", "needle 1"));
  TEST_ASSERT_TRUE(runProbe(probe, telnet) == SocketProbe::State::Found);
  TEST_ASSERT_NOT_NULL(strstr(probe.firstLine(), "x: some other line"));

  TEST_ASSERT_TRUE(probe.begin(testPort(), "GET /\r\n", "not there"));
  TEST_ASSERT_TRUE(runProbe(probe, telnet) == SocketProbe::State::Waiting);
  telnet.end();
  TEST_ASSERT_TRUE(runProbe(probe, telnet) == SocketProbe::State::Failed);

  // Nobody listens any more.
  probe.begin(testPort(), "", "needle");
  TEST_ASSERT_TRUE(runProbe(probe, telnet) == SocketProbe::State::Failed);
}

}  // namespace

void test_web_file_turn() {
  WebFileTurn turn;
  const int first = 0, second = 0;
  TEST_ASSERT_TRUE(turn.take(&first));
  TEST_ASSERT_TRUE(turn.take(&first));
  TEST_ASSERT_FALSE(turn.take(&second));
  turn.release(&second);  // gave up while waiting
  TEST_ASSERT_FALSE(turn.take(&second));
  turn.release(&first);
  TEST_ASSERT_TRUE(turn.take(&second));
  TEST_ASSERT_FALSE(turn.take(&first));
}

void test_web_file_type() {
  TEST_ASSERT_EQUAL_STRING("text/html; charset=utf-8", webFileType("/www/index.html"));
  TEST_ASSERT_EQUAL_STRING("text/javascript; charset=utf-8", webFileType("/www/assets/a-B.1.js"));
  TEST_ASSERT_EQUAL_STRING("image/svg+xml", webFileType("/www/iconsets/x/train.svg"));
  TEST_ASSERT_EQUAL_STRING("application/octet-stream", webFileType("/www/LICENSE"));
}

void test_web_file_list() {
  static const uint8_t data[] = {1, 2, 3};
  WebFileList files;
  TEST_ASSERT_NULL(files.find("/"));
  TEST_ASSERT_TRUE(files.add("/index.html.gz", data, 3, 7));
  TEST_ASSERT_TRUE(files.add("/index.html", nullptr, 9, 8));
  TEST_ASSERT_TRUE(files.add("/iconsets/x/a.svg", nullptr, 5, 9));

  const WebFile* start = files.find("/");
  TEST_ASSERT_NOT_NULL(start);
  TEST_ASSERT_TRUE(start == files.find("/index.html"));
  TEST_ASSERT_TRUE(start->gzip && start->data == data);
  TEST_ASSERT_EQUAL(3, start->size);
  TEST_ASSERT_EQUAL(7, start->tag);
  TEST_ASSERT_EQUAL_STRING("/index.html", start->path);

  const WebFile* icon = files.find("/iconsets/x/a.svg");
  TEST_ASSERT_NOT_NULL(icon);
  TEST_ASSERT_FALSE(icon->gzip);
  TEST_ASSERT_NULL(files.find("/iconsets/x"));
  TEST_ASSERT_NULL(files.find("/index.html.gz"));
  TEST_ASSERT_NULL(files.find(""));
}

// ---- Wi-Fi over USB (Improv)

class FakeNetwork : public NetworkControl {
 public:
  NetworkStatus status() const override { return state; }
  void startScan() override { state.scanning = true; }
  const WifiNetworkList& networks() const override { return list; }
  void join(const char* ssid, const char* password) override {
    joined = std::string(ssid) + "/" + password;
    state.join = JoinResult::Pending;
  }
  bool setDeviceName(const char*) override { return false; }

  NetworkStatus state;
  WifiNetworkList list;
  std::string joined;
};

std::string improvOut;
void writeImprov(const uint8_t* data, size_t size) {
  improvOut.append(reinterpret_cast<const char*>(data), size);
}

std::string improvPacket(uint8_t type, const std::string& data) {
  std::string packet = "IMPROV\x01";
  packet += static_cast<char>(type);
  packet += static_cast<char>(data.size());
  packet += data;
  uint8_t sum = 0;
  for (char c : packet) sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(c));
  return packet + static_cast<char>(sum);
}

std::string improvText(const std::string& text) { return static_cast<char>(text.size()) + text; }

std::string improvCommand(uint8_t command, const std::string& data = "") {
  return improvPacket(3, static_cast<char>(command) + improvText(data));
}

// Expected output: packets on lines of their own.
std::string improvLine(uint8_t type, const std::string& data) {
  return "\n" + improvPacket(type, data) + "\n";
}

std::string improvResult(uint8_t command, const std::string& texts) {
  return improvLine(4, static_cast<char>(command) + improvText(texts));
}

struct ImprovFixture {
  ImprovFixture() { improvOut.clear(); }
  // Returns the bytes that are left for the text commands.
  std::string send(const std::string& bytes) {
    improvOut.clear();
    std::string rest;
    for (char c : bytes) {
      if (!improv.receive(static_cast<uint8_t>(c))) rest += c;
    }
    return rest;
  }
  FakeNetwork network;
  ImprovSerial improv{network, "1.2.3", "esp32", writeImprov};
};

void assertImprovOut(const std::string& expected) {
  TEST_ASSERT_EQUAL(expected.size(), improvOut.size());
  TEST_ASSERT_EQUAL_MEMORY(expected.data(), improvOut.data(), expected.size());
}

void test_improv_state_and_info() {
  ImprovFixture f;
  strcpy(f.network.state.name, "brinode-1a2b");
  f.network.state.mode = WifiMode::AccessPoint;
  f.send(improvCommand(2));
  assertImprovOut(improvLine(1, "\x02"));

  f.send(improvCommand(3));
  assertImprovOut(improvResult(3, improvText("BriNode") + improvText("1.2.3") +
                                      improvText("esp32") + improvText("brinode-1a2b")));

  f.network.state.mode = WifiMode::Online;
  strcpy(f.network.state.ip, "10.0.0.7");
  f.send(improvCommand(2));
  assertImprovOut(improvLine(1, "\x04") + improvResult(2, improvText("http://10.0.0.7/")));
}

void test_improv_leaves_text_commands_alone() {
  ImprovFixture f;
  TEST_ASSERT_EQUAL_STRING("info\n", f.send("info\n").c_str());
  TEST_ASSERT_EQUAL_STRING("\ninfo\n", f.send(improvCommand(2) + "\ninfo\n").c_str());
  // A packet that breaks off and starts again
  f.send("IMPIMPROV" + improvCommand(2));
  assertImprovOut(improvLine(1, "\x02"));
}

void test_improv_joins() {
  ImprovFixture f;
  f.network.state.mode = WifiMode::AccessPoint;
  // A password may contain anything, also a line break.
  TEST_ASSERT_EQUAL(0,
                    f.send(improvCommand(1, improvText("home") + improvText("se\ncret 1"))).size());
  TEST_ASSERT_EQUAL_STRING("home/se\ncret 1", f.network.joined.c_str());
  assertImprovOut(improvLine(1, "\x03"));

  improvOut.clear();
  f.improv.update();
  TEST_ASSERT_EQUAL(0, improvOut.size());
  f.network.state.join = JoinResult::Joined;
  f.network.state.mode = WifiMode::Online;
  strcpy(f.network.state.ip, "10.0.0.7");
  f.improv.update();
  assertImprovOut(improvLine(1, "\x04") + improvResult(1, improvText("http://10.0.0.7/")));
  improvOut.clear();
  f.improv.update();
  TEST_ASSERT_EQUAL(0, improvOut.size());
}

void test_improv_cannot_join() {
  ImprovFixture f;
  f.network.state.mode = WifiMode::AccessPoint;
  f.send(improvCommand(1, improvText(std::string(32, 'n')) + improvText(std::string(63, 'p'))));
  TEST_ASSERT_EQUAL(32 + 1 + 63, f.network.joined.size());
  improvOut.clear();
  f.network.state.join = JoinResult::WrongPassword;
  f.improv.update();
  assertImprovOut(improvLine(2, "\x03") + improvLine(1, "\x02"));
}

void test_improv_scan() {
  ImprovFixture f;
  f.network.list.add("home", -50, true);
  f.network.list.add("cafe", -70, false);
  f.send(improvCommand(4));
  f.improv.update();
  TEST_ASSERT_EQUAL(0, improvOut.size());
  f.network.state.scanning = false;
  for (int i = 0; i < 5; ++i) f.improv.update();
  assertImprovOut(improvResult(4, improvText("home") + improvText("-50") + improvText("YES")) +
                  improvResult(4, improvText("cafe") + improvText("-70") + improvText("NO")) +
                  improvResult(4, ""));
}

void test_improv_rejects_bad_packets() {
  ImprovFixture f;
  const std::string invalid = improvLine(2, "\x01");
  std::string broken = improvCommand(2);
  broken.back() = static_cast<char>(broken.back() + 1);
  f.send(broken);
  assertImprovOut(invalid);
  for (const std::string& data :
       {std::string(), improvText(""), improvText("") + improvText("x"), improvText("home"),
        std::string("\x20home"), improvText("home") + "\x09short",
        improvText("home") + improvText(std::string(64, 'p'))}) {
    f.send(improvCommand(1, data));
    TEST_ASSERT_EQUAL_STRING("", f.network.joined.c_str());
    assertImprovOut(invalid);
  }
  f.send("IMPROV\x01\x03\xff");  // longer than any command
  assertImprovOut(invalid);
  f.send(improvCommand(7));
  assertImprovOut(improvLine(2, "\x02"));
  f.send(improvCommand(2));
  assertImprovOut(improvLine(1, "\x02"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_web_file_list);
  RUN_TEST(test_improv_state_and_info);
  RUN_TEST(test_improv_leaves_text_commands_alone);
  RUN_TEST(test_improv_joins);
  RUN_TEST(test_improv_cannot_join);
  RUN_TEST(test_improv_scan);
  RUN_TEST(test_improv_rejects_bad_packets);
  RUN_TEST(test_web_file_turn);
  RUN_TEST(test_web_file_type);
  RUN_TEST(test_device_names);
  RUN_TEST(test_settings_first_start_and_reload);
  RUN_TEST(test_random_password_is_readable);
  RUN_TEST(test_wifi_without_known_network);
  RUN_TEST(test_wifi_known_network);
  RUN_TEST(test_wifi_falls_back_to_access_point_and_returns);
  RUN_TEST(test_wifi_join_new_network);
  RUN_TEST(test_wifi_failed_join_keeps_old_network);
  RUN_TEST(test_wifi_failed_first_join_keeps_access_point);
  RUN_TEST(test_wifi_scan_pauses_joining);
  RUN_TEST(test_guard_normal_start);
  RUN_TEST(test_guard_confirms_in_network);
  RUN_TEST(test_guard_rolls_back_without_network);
  RUN_TEST(test_guard_accepts_access_point_if_update_came_that_way);
  RUN_TEST(test_image_type);
  RUN_TEST(test_same_origin);
  RUN_TEST(test_message_assembler);
  RUN_TEST(test_message_assembler_long);
  RUN_TEST(test_info_json);
  RUN_TEST(test_log_cursor);
  RUN_TEST(test_telnet_stream);
  RUN_TEST(test_telnet_slow_client);
  RUN_TEST(test_probe_against_telnet);
  return UNITY_END();
}
