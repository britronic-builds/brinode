// Adapter from the LEGO protocol library to the device registry. This header does not
// include the library, so that nobody else depends on it.
//
// A hub becomes a device with the capabilities rgb, battery and buttons, and gets a child
// for every device plugged into it. A remote control is a single device. No event queue is
// needed: the library hands over the data of the Bluetooth task in update() itself.
#pragma once

#include <cstdint>

#include "devices/device_discovery.h"
#include "devices/device_registry.h"

namespace lpu {

class LegoAdapter : public DeviceDiscovery {
 public:
  // Starts the radio. After a failure everything else does nothing.
  virtual bool begin(DeviceRegistry& registry) = 0;
  virtual void update(uint32_t nowMs) = 0;

  // While a firmware update runs: no scan, because Bluetooth and Wi-Fi share the radio, and
  // no motor may start. Connections stay. Does not stop motors that are running.
  virtual void setUpdateRunning(bool running) = 0;

  // Every stop command was confirmed by its hub, or the hub is gone and has switched the
  // motor off by itself.
  virtual bool motorsStopped() const = 0;

  // For the moment before this device goes off itself. A hub and a remote control that lose it
  // connect to each other, after which nobody finds them any more (docs/decisions.md E68). They
  // are gone once allSwitchedOff() is true.
  virtual void switchOffAll() = 0;
  virtual bool allSwitchedOff() const = 0;

  // --- For the self-test ------------------------------------------------------------------

  // Current that all motors of the hub draw together, in mA; -1 if unknown.
  virtual bool monitorCurrent(Device& hub, bool on) = 0;
  virtual int current(const Device& hub) const = 0;
  // As if someone had pressed its button: the hub stays in the registry as lost.
  virtual bool switchOff(Device& hub) = 0;
};

#if defined(ESP_PLATFORM)
// The adapter for the Bluetooth radio of the ESP32.
LegoAdapter& bluetoothLegoAdapter();
#endif

}  // namespace lpu
