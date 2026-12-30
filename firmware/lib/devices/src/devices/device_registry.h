// List of all devices and distribution of their events.
//
// App loop only: adapters whose hardware reports in another task pass the data
// through the AppEventQueue first.
#pragma once

#include <cstddef>
#include <cstdint>

#include "devices/base_device.h"

namespace lpu {

struct DeviceEvent {
  enum class Type : uint8_t {
    Added,
    Removed,  // the device is still valid during the callback
    Connected,
    Disconnected,
    ValueChanged,    // value: color, distance or battery level, see `capability`
    ButtonPressed,   // value: button number, defined by the device type
    ButtonReleased,  // value: button number
    Finished,        // stepper movement complete
  };

  Type type;
  Device* device;
  CapabilityType capability;  // meaningless for the first four types
  int32_t value;
};

class DeviceListener {
 public:
  virtual ~DeviceListener() = default;
  virtual void onDeviceEvent(const DeviceEvent& event) = 0;
};

class DeviceRegistry {
 public:
  static constexpr size_t kMaxDevices = 32;
  static constexpr size_t kMaxListeners = 8;

  // Does not take ownership. Fails for an empty or duplicate ID, for a parent that
  // is not registered, and if full.
  bool add(Device& device);
  // Removes the device after its children.
  bool remove(Device& device);

  size_t count() const { return count_; }
  Device* at(size_t index) const { return index < count_ ? devices_[index] : nullptr; }
  Device* find(const char* id) const;

  // The only device with this capability, nullptr if there is none or more than one.
  // Used for steps without "dev" (docs/program-format.md, "Geräte-Bezug").
  Device* findOnly(CapabilityType type) const;

  bool addListener(DeviceListener& listener);
  void removeListener(DeviceListener& listener);

  // Called by devices and adapters to report changes.
  void notify(const DeviceEvent& event);

  void update(uint32_t nowMs) {
    update(nowMs, [](const Device&) {});
  }
  // Calls `before(device)` before each device, for measuring.
  template <typename Before>
  void update(uint32_t nowMs, Before&& before) {
    for (size_t i = 0; i < count_; ++i) {
      before(static_cast<const Device&>(*devices_[i]));
      devices_[i]->update(nowMs);
    }
  }

  // Emergency stop: halts everything that moves (motors and steppers) and ends sounds.
  void stopAll();

 private:
  Device* devices_[kMaxDevices] = {};
  size_t count_ = 0;
  DeviceListener* listeners_[kMaxListeners] = {};
};

}  // namespace lpu
