#include "net/esp32/esp_network.h"

#if defined(ESP_PLATFORM)

#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_system.h>

#include <cstdio>

#include "core/log.h"
#include "core/version.h"
#include "net/device_info.h"

namespace lpu {

namespace {
constexpr char kTag[] = "net";
constexpr char kKeyFileSystem[] = "fs_known";
constexpr uint16_t kArduinoOtaPort = 3232;
}  // namespace

const char* resetReasonName() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
      return "power on";
    case ESP_RST_EXT:
      return "reset pin";
    case ESP_RST_SW:
      return "restart by software";
    case ESP_RST_PANIC:
      return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return "watchdog";
    case ESP_RST_DEEPSLEEP:
      return "deep sleep";
    case ESP_RST_BROWNOUT:
      return "supply voltage too low";
    default:
      return "unknown";
  }
}

bool EspNetwork::begin(AppEventQueue& queue) {
  mountFileSystem();
  webFiles_ = LittleFS.exists("/www/index.html") || LittleFS.exists("/www/index.html.gz");

  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  settings_.load(mac);
  driver_.begin(settings_.deviceName());
  settings_.ensurePasswords(esp_random);
  bootId_ = esp_random();
  wifi_.begin(millis());

  announce();
  updater_.beginArduinoOta(settings_.updatePassword());
  web_.setSelfTestReport([](char* out, size_t size) {
    return static_cast<size_t>(snprintf(out, size, "Not run since the last start.\n"));
  });
  publishInfo(millis());
  web_.begin(queue, settings_.updatePassword());
  if (!telnet_.begin(kTelnetPort)) LOG_E(kTag, "Telnet port not available");
  LOG_I(kTag, "device name %s", settings_.deviceName());
  return true;
}

// Formats only until the file system has worked once on this device. A later failure must
// not delete stored programs; an image installed through /update repairs it.
void EspNetwork::mountFileSystem() {
  char known[4];
  const bool firstTime = !store_.getString(kKeyFileSystem, known, sizeof(known));
  if (!LittleFS.begin(firstTime)) {
    LOG_E(kTag, "file system not readable, install a file system image");
  } else if (firstTime) {
    store_.putString(kKeyFileSystem, "ok");
  }
}

void EspNetwork::announce() {
  if (mdnsRunning_) MDNS.end();
  mdnsRunning_ = MDNS.begin(settings_.deviceName());
  if (!mdnsRunning_) {
    LOG_E(kTag, "mDNS did not start");
    return;
  }
  MDNS.addService("http", "tcp", WebServer::kPort);
  MDNS.addService("telnet", "tcp", kTelnetPort);
  MDNS.enableArduino(kArduinoOtaPort, true);
}

void EspNetwork::update(uint32_t nowMs) {
  wifi_.update(nowMs);
  logAccessPoint();
  web_.update();
  telnet_.update();
  if (static_cast<int32_t>(nowMs - nextInfoMs_) >= 0) publishInfo(nowMs);
  updater_.update(nowMs, wifi_.mode());  // may take as long as an update
}

// Tells access points with the same name apart.
void EspNetwork::logAccessPoint() {
  if (wifi_.mode() == loggedMode_) return;
  loggedMode_ = wifi_.mode();
  if (loggedMode_ != WifiMode::Online) return;
  const NetworkStatus network = status();
  LOG_I(kTag, "access point %s, channel %u, %d dBm", network.accessPoint, network.channel,
        network.rssi);
}

void EspNetwork::publishInfo(uint32_t nowMs) {
  nextInfoMs_ = nowMs + kInfoIntervalMs;
  constexpr uint32_t kInternal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  const NetworkStatus network = status();
  DeviceInfo info;
  info.version = firmwareVersion();
  info.board = boardName_;
  info.name = network.name;
  info.bootId = bootId_;
  info.uptimeMs = nowMs;
  info.resetReason = resetReasonName();
  info.partition = Updater::runningPartition();
  info.lastUpdate = outcomeName(updater_.lastUpdate());
  info.updateProgress = updater_.progress();
  info.heapFree = heap_caps_get_free_size(kInternal);
  info.heapMinimum = heap_caps_get_minimum_free_size(kInternal);
  info.heapLargestBlock = heap_caps_get_largest_free_block(kInternal);
  info.psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  info.webFiles = webFiles_;
  info.wifiMode = network.mode;
  info.ssid = network.mode == WifiMode::AccessPoint ? network.name : network.ssid;
  info.ip = network.ip;
  info.rssi = network.rssi;
  info.accessPoint = network.accessPoint;
  info.channel = network.channel;
  web_.setInfo(info);
}

NetworkStatus EspNetwork::status() const {
  NetworkStatus status;
  status.mode = wifi_.mode();
  status.join = wifi_.joinResult();
  status.scanning = wifi_.scanning();
  snprintf(status.name, sizeof(status.name), "%s", settings_.deviceName());
  snprintf(status.ssid, sizeof(status.ssid), "%s", wifi_.ssid());
  snprintf(status.ownPassword, sizeof(status.ownPassword), "%s", settings_.ownPassword());
  snprintf(status.updatePassword, sizeof(status.updatePassword), "%s", settings_.updatePassword());
  if (status.mode == WifiMode::Online) {
    status.rssi = static_cast<int8_t>(WiFi.RSSI());
    status.channel = static_cast<uint8_t>(WiFi.channel());
    snprintf(status.accessPoint, sizeof(status.accessPoint), "%s", WiFi.BSSIDstr().c_str());
    snprintf(status.ip, sizeof(status.ip), "%s", WiFi.localIP().toString().c_str());
  } else if (status.mode == WifiMode::AccessPoint) {
    snprintf(status.ip, sizeof(status.ip), "%s", WiFi.softAPIP().toString().c_str());
  }
  return status;
}

void EspNetwork::join(const char* ssid, const char* password) {
  wifi_.join(ssid, password, millis());
}

bool EspNetwork::setDeviceName(const char* name) {
  char normalized[kDeviceNameSize];
  if (!normalizeDeviceName(name, normalized, sizeof(normalized))) return false;
  settings_.setDeviceName(normalized);
  WiFi.setHostname(normalized);  // for the router, from the next connection on
  announce();
  wifi_.nameChanged();
  LOG_I(kTag, "device name %s", normalized);
  return true;
}

}  // namespace lpu

#endif  // ESP_PLATFORM
