// What the device screens show and do, without LVGL: state of the devices -> display, and
// touches -> commands.
#pragma once

#include <cstddef>
#include <cstdint>

#include "devices/device_discovery.h"
#include "devices/device_registry.h"
#include "devices/remote_key.h"
#include "storage/device_config.h"
#include "ui/texts.h"

namespace lpu {
namespace ui {

// The fields to choose the color of a light from.
constexpr int kLedColorCount = 6;
extern const Color kLedColors[kLedColorCount];
uint32_t displayColor(Color color);  // 0xRRGGBB

// A connected or lost hub or remote control.
struct DeviceRow {
  Device* device = nullptr;
  bool isRemote = false;
  bool connected = false;
  int battery = -1;

  bool operator==(const DeviceRow& other) const {
    return device == other.device && connected == other.connected && battery == other.battery;
  }
};

class DeviceRows {
 public:
  static constexpr size_t kCapacity = 8;

  // Returns whether anything has changed since the last call.
  bool update(const DeviceRegistry& registry);
  size_t count() const { return count_; }
  const DeviceRow& at(size_t index) const { return rows_[index]; }
  // Neither a hub nor a remote control is there, but both are known. Then they are probably
  // connected to each other, and while they are, no search finds them (docs/decisions.md E68).
  bool pairMissing() const;

 private:
  DeviceRow rows_[kCapacity];
  size_t count_ = 0;
};

const char* symbolIcon(DeviceSymbol symbol);  // in lpu_icons_40
DeviceRow deviceRow(Device& device);
// "80 %", or that the connection is lost.
void formatDeviceState(const DeviceRow& row, char* out, size_t outSize);

// Name of a device found, or what it is if it does not tell its name.
const char* foundName(const FoundDevice& found);
void formatFoundState(const FoundDevice& found, char* out, size_t outSize);

// Changes whenever the list of devices found has to be drawn again.
uint32_t foundFingerprint(const DeviceDiscovery& discovery);

// Direction buttons and tempo slider of a motor. The motor itself is the only place that
// knows whether it runs: somebody else may have stopped it.
class MotorPanel {
 public:
  static constexpr int kMinTempo = 10;
  static constexpr int kMaxTempo = 100;
  enum class Button : uint8_t { Backward, Stop, Forward };

  void press(Button button, MotorCapability& motor);
  // Takes effect at once if the motor is running.
  void setTempo(int percent, MotorCapability& motor);
  int tempo() const { return tempo_; }
  static Button active(const MotorCapability& motor);

 private:
  int tempo_ = 40;
};

// Bar of the distance sensor: full when something is close.
int distanceBar(int millimeters);  // 0..100

// Buttons of the remote control that are pressed at the moment.
class PressedKeys {
 public:
  // Returns true if the event belongs to `deviceId` and has changed something.
  bool onEvent(const DeviceEvent& event, const char* deviceId);
  bool isPressed(RemoteKey key) const { return (mask_ >> static_cast<int>(key)) & 1u; }
  void clear() { mask_ = 0; }

 private:
  uint32_t mask_ = 0;
};

}  // namespace ui
}  // namespace lpu
