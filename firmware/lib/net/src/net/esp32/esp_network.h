// The network side of the firmware: Wi-Fi, mDNS, web server, updates and log streams.
#pragma once

#if defined(ESP_PLATFORM)

#include "core/network.h"
#include "net/esp32/esp_wifi_driver.h"
#include "net/esp32/updater.h"
#include "net/esp32/web_server.h"
#include "net/net_service.h"
#include "net/settings.h"
#include "net/telnet_log.h"
#include "net/wifi_manager.h"
#include "storage/key_value_store.h"

namespace lpu {

class EspNetwork : public NetService, public NetworkControl {
 public:
  static constexpr uint16_t kTelnetPort = 23;

  explicit EspNetwork(KeyValueStore& store) : store_(store), settings_(store), updater_(store) {}

  // Before everything else: supervises a firmware that was just installed.
  void beginUpdater(uint32_t nowMs) { updater_.begin(nowMs); }
  void setUpdateListener(UpdateListener& listener) { updater_.setListener(listener); }

  // `boardName` must stay valid.
  void setBoardName(const char* boardName) { boardName_ = boardName; }
  // Messages of the editors on /ws; the listener before begin().
  void setMessageListener(MessageListener& listener) { web_.setMessageListener(listener); }
  MessageChannel& messageChannel() { return web_.messageChannel(); }
  // For /diag; see SharedText::write() for `write`.
  template <typename Write>
  void setSelfTestReport(Write write) {
    web_.setSelfTestReport(write);
  }

  // NetService
  bool begin(AppEventQueue& queue) override;
  void onEvent(const AppEvent& event) override { web_.onEvent(event); }
  void update(uint32_t nowMs) override;

  // NetworkControl
  NetworkStatus status() const override;
  void startScan() override { wifi_.startScan(); }
  const WifiNetworkList& networks() const override { return wifi_.networks(); }
  void join(const char* ssid, const char* password) override;
  bool setDeviceName(const char* name) override;

  // For the self-test.
  bool mdnsRunning() const { return mdnsRunning_; }
  UpdateGuard::Outcome lastUpdate() const { return updater_.lastUpdate(); }

 private:
  static constexpr uint32_t kInfoIntervalMs = 1000;

  void mountFileSystem();
  void logAccessPoint();
  void announce();
  void publishInfo(uint32_t nowMs);

  KeyValueStore& store_;
  NetSettings settings_;
  EspWifiDriver driver_;
  WifiManager wifi_{driver_, settings_};
  Updater updater_;
  WebServer web_{updater_};
  TelnetLog telnet_;
  const char* boardName_ = "";
  uint32_t bootId_ = 0;
  WifiMode loggedMode_ = WifiMode::Off;
  uint32_t nextInfoMs_ = 0;
  bool mdnsRunning_ = false;
  bool webFiles_ = false;  // the web interface is installed
};

const char* resetReasonName();  // why the device started last

}  // namespace lpu

#endif  // ESP_PLATFORM
