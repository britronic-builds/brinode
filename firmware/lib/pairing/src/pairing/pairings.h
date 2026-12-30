// Remembers hubs and remote controls: everything that is connected once is stored, and is
// searched again after a restart. Applies what is stored to the devices: names, the greatest
// speed of the motors, and what the remote controls operate.
//
// App loop only.
#pragma once

#include <cstddef>

#include "bridge/remote_bridge.h"
#include "core/locomotive.h"
#include "devices/device_discovery.h"
#include "devices/device_registry.h"
#include "storage/device_config.h"
#include "storage/key_value_store.h"

namespace lpu {

class Pairings : public LocomotiveChoice, private DeviceListener {
 public:
  Pairings(KeyValueStore& store, DeviceRegistry& registry, RemoteBridge& bridge)
      : store_(store), registry_(registry), bridge_(bridge) {}

  // Loads what is stored. Before the first device is connected.
  void begin();
  // Puts the known devices into the registry, where they are searched. After the radio is on.
  void searchKnown(DeviceDiscovery& discovery);
  // Stores changes. Once per tick.
  void update();

  const DeviceConfig& config() const { return config_; }
  // nullptr for devices that are not remembered, e.g. those plugged into a hub.
  const PairedDevice* find(const Device& device) const { return config_.find(device.id()); }
  // The name to show: the one that was chosen, otherwise the one of the device.
  const char* nameOf(const Device& device) const;
  size_t connectedCount() const;
  Locomotive locomotiveOf(const char* device) const override;

  // Short text that is different when any setting is different.
  static constexpr size_t kFingerprintSize = 9;
  void fingerprint(char (&out)[kFingerprintSize]);

  bool rename(const char* id, const char* name);  // false if there is nothing to read in it
  void setSymbol(const char* id, DeviceSymbol symbol);
  // `target` is the ID of a device, or empty for none.
  void setTarget(const char* remote, int side, const char* target);
  void setStep(const char* remote, int percent);
  void setGreenStops(const char* remote, bool stops);
  // Of a hub. A motor that runs keeps its speed until the next command.
  void setSpeeds(const char* hub, const SpeedTable& speeds);
  void setLocomotive(const char* hub, Locomotive locomotive);
  // Takes effect at once, whoever operates the motor.
  void setMotorLimit(const char* motor, int percent);
  // Forgets the device with all its settings and disconnects it.
  void forget(const char* id, DeviceDiscovery& discovery);

 private:
  void onDeviceEvent(const DeviceEvent& event) override;
  bool isTarget(const char* device) const;
  bool chooseTargets();
  void changed();

  KeyValueStore& store_;
  DeviceRegistry& registry_;
  RemoteBridge& bridge_;
  DeviceConfig config_;
  bool unsaved_ = false;
  char text_[DeviceConfig::kTextSize] = "";
};

}  // namespace lpu
