// LegoAdapter on top of lwp3::HubManager. Tested on the host with the FakeTransport of the
// library.
#pragma once

#include <BriSignal.h>

#include <optional>

#include "lego/lego_adapter.h"
#include "lego/lego_hub.h"

namespace lpu {

class LegoDevices final : public LegoAdapter {
 public:
  LegoDevices(lwp3::Transport& transport, lwp3::HubManager::Clock clock);

  // DeviceDiscovery
  bool startScan() override;
  void stopScan() override {
    if (!knownScan_) hubs_.stopScan();
  }
  bool scanning() const override { return hubs_.isScanning() && !knownScan_; }
  size_t foundCount() const override { return foundCount_; }
  const FoundDevice& found(size_t index) const override { return found_[index].device; }
  bool connect(size_t index) override;
  bool remember(const char* id, FoundDevice::Kind kind, const char* name) override;
  bool disconnect(Device& device) override;

  // LegoAdapter
  bool begin(DeviceRegistry& registry) override;
  void update(uint32_t nowMs) override;
  void setUpdateRunning(bool running) override;
  bool motorsStopped() const override;
  void switchOffAll() override;
  bool allSwitchedOff() const override;
  bool monitorCurrent(Device& hub, bool on) override;
  int current(const Device& hub) const override;
  bool switchOff(Device& hub) override;

 private:
  static constexpr uint32_t kKnownScanMs = 5000;

  struct Found {
    FoundDevice device;
    lwp3::Advertisement advertisement;
  };

  void onDiscovered(const lwp3::Advertisement& advertisement);
  void onConnected(lwp3::Hub& hub);
  void onConnectFailed(lwp3::Hub& hub);
  void onDisconnected(lwp3::Hub& hub);
  void onScanEnded();
  void searchKnownHubs(uint32_t nowMs);
  void searchSoon();
  std::optional<LegoHub>* freeSlot();
  void setFoundState(const lwp3::BleAddress& address, FoundDevice::State state);

  std::optional<LegoHub>* find(const lwp3::BleAddress& address);
  std::optional<LegoHub>* find(const Device& device);
  const LegoHub* find(const Device& device) const;
  LegoHub* findIgnoringType(const lwp3::BleAddress& address);

  lwp3::HubManager hubs_;
  DeviceRegistry* registry_ = nullptr;
  bool started_ = false;
  bool updateRunning_ = false;
  Found found_[kMaxFound];
  size_t foundCount_ = 0;
  // Search for hubs with LegoHub::searchSelf: short scans with pauses that become longer.
  bool knownScan_ = false;
  uint32_t nowMs_ = 0;
  uint32_t pauseStartMs_ = 0;
  uint32_t pauseMs_ = 0;
  size_t knownScans_ = 0;
  std::optional<LegoHub> devices_[lwp3::HubManager::kMaxHubs];
};

}  // namespace lpu
