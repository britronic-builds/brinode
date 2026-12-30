// WifiDriver on top of the Arduino WiFi library.
#pragma once

#if defined(ESP_PLATFORM)

#include <atomic>

#include "net/wifi_manager.h"

namespace lpu {

class EspWifiDriver : public WifiDriver {
 public:
  // Switches the radio on.
  void begin(const char* hostName);

  void connect(const char* ssid, const char* password) override;
  void disconnect() override;
  bool connected() override { return hasAddress_; }
  Failure failure() override { return failure_; }
  void startAccessPoint(const char* ssid, const char* password) override;
  void stopAccessPoint() override;
  int accessPointClients() override;
  bool startScan() override;
  Scan scanState(WifiNetworkList& results) override;

 private:
  // Written by the event task of the network stack.
  std::atomic<bool> hasAddress_{false};
  std::atomic<Failure> failure_{Failure::None};
};

}  // namespace lpu

#endif  // ESP_PLATFORM
