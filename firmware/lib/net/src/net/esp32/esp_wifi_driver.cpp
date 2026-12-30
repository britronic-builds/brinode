#include "net/esp32/esp_wifi_driver.h"

#if defined(ESP_PLATFORM)

#include <WiFi.h>

namespace lpu {

namespace {

WifiDriver::Failure failureOf(uint8_t reason) {
  switch (reason) {
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
      return WifiDriver::Failure::WrongPassword;
    case WIFI_REASON_NO_AP_FOUND:
      return WifiDriver::Failure::NotFound;
    default:
      return WifiDriver::Failure::Other;
  }
}

}  // namespace

void EspWifiDriver::begin(const char* hostName) {
  // Runs in the event task: only sets flags, WifiManager polls them in the app loop.
  WiFi.onEvent([this](arduino_event_id_t event, arduino_event_info_t info) {
    switch (event) {
      case ARDUINO_EVENT_WIFI_STA_GOT_IP:
        hasAddress_ = true;
        break;
      case ARDUINO_EVENT_WIFI_STA_LOST_IP:
        hasAddress_ = false;
        break;
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        hasAddress_ = false;
        // Leaving is our own doing and no failure.
        if (info.wifi_sta_disconnected.reason != WIFI_REASON_ASSOC_LEAVE) {
          failure_ = failureOf(info.wifi_sta_disconnected.reason);
        }
        break;
      default:
        break;
    }
  });
  WiFi.persistent(false);  // our settings are the only place that stores passwords
  WiFi.setHostname(hostName);
  WiFi.setAutoReconnect(true);
  // Several access points may share one name. The default takes the first one found, even
  // if a stronger one follows; this looks at all channels, also when reconnecting.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.mode(WIFI_STA);
}

void EspWifiDriver::connect(const char* ssid, const char* password) {
  WiFi.disconnect();
  hasAddress_ = false;
  failure_ = Failure::None;
  WiFi.begin(ssid, password[0] ? password : nullptr);
}

void EspWifiDriver::disconnect() {
  WiFi.disconnect();
  hasAddress_ = false;
}

void EspWifiDriver::startAccessPoint(const char* ssid, const char* password) {
  WiFi.softAP(ssid, password);
}

void EspWifiDriver::stopAccessPoint() { WiFi.softAPdisconnect(true); }

int EspWifiDriver::accessPointClients() { return WiFi.softAPgetStationNum(); }

bool EspWifiDriver::startScan() { return WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING; }

WifiDriver::Scan EspWifiDriver::scanState(WifiNetworkList& results) {
  const int count = WiFi.scanComplete();
  if (count == WIFI_SCAN_RUNNING) return Scan::Running;
  if (count < 0) return Scan::Failed;
  for (int i = 0; i < count; ++i) {
    results.add(WiFi.SSID(i).c_str(), static_cast<int8_t>(WiFi.RSSI(i)),
                WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
  }
  WiFi.scanDelete();
  return Scan::Done;
}

}  // namespace lpu

#endif  // ESP_PLATFORM
