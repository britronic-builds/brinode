// Search for wireless devices, connecting and disconnecting, as the user interface needs
// it. Implemented by lib/lego. App loop only.
//
// A connected device appears in the DeviceRegistry. If its connection is lost it stays
// there with connected() == false and is searched for; disconnect() removes it.
#pragma once

#include <cstddef>
#include <cstdint>

#include "devices/base_device.h"

namespace lpu {

struct FoundDevice {
  enum class Kind : uint8_t { Hub, Remote, Unknown };
  enum class State : uint8_t { Found, Connecting, Connected, Failed };

  char name[32] = "";  // as stored in the device, may be empty
  Kind kind = Kind::Unknown;
  State state = State::Found;
  int8_t rssi = 0;  // dBm
};

class DeviceDiscovery {
 public:
  static constexpr uint32_t kScanMs = 15000;
  static constexpr size_t kMaxFound = 8;

  virtual ~DeviceDiscovery() = default;

  // False without a radio and while an update is running. Ends by itself after kScanMs.
  virtual bool startScan() = 0;
  virtual void stopScan() = 0;
  virtual bool scanning() const = 0;

  // Results since the last startScan(), in the order of their discovery.
  virtual size_t foundCount() const = 0;
  virtual const FoundDevice& found(size_t index) const = 0;

  // The result follows in FoundDevice::state. False if there is no room for another device.
  virtual bool connect(size_t index) = 0;
  // Puts a hub or remote control that was connected before the last restart into the registry,
  // as lost. It is searched until it is there. `id` as in Device::id(). False if the ID is not
  // from here, or if there is no room.
  virtual bool remember(const char* id, FoundDevice::Kind kind, const char* name) = 0;
  // Takes the device and its children out of the registry, at the latest when the radio
  // has closed the connection.
  virtual bool disconnect(Device& device) = 0;
};

}  // namespace lpu
