// Lets remote controls operate motors and lights without a program: plus and minus change the
// speed or brightness in steps, the red button stops, the green one is the emergency stop.
//
// Only knows devices and their capabilities. Rules with the trigger "button" can do the same
// (docs/program-format.md); once the engine runs them, this library can be removed.
#pragma once

#include <cstddef>
#include <cstdint>

#include "devices/device_registry.h"
#include "devices/remote_key.h"
#include "engine/engine.h"

namespace lpu {

struct RemoteAssignment {
  static constexpr int kSides = 2;  // A, B

  char remote[Device::kIdSize] = "";
  // Devices with the capability motor or light, empty for none. They need not exist (yet).
  char targets[kSides][Device::kIdSize] = {};
  int stepPercent = 10;
  bool greenStops = true;
  // Shown by the remote control and by the hubs it operates.
  Color color = Color::Blue;
};

// The next multiple of `step` above or below `value`, within the limits.
int nextStep(int value, int step, bool up, int low, int high);

class RemoteBridge : private DeviceListener {
 public:
  static constexpr size_t kMaxRemotes = 4;

  RemoteBridge(DeviceRegistry& registry, Engine& engine) : registry_(registry), engine_(engine) {}

  bool begin() { return registry_.addListener(*this); }
  // Once per tick.
  void update();

  void setAssignments(const RemoteAssignment* assignments, size_t count);
  const RemoteAssignment* assignmentOf(const char* remote) const;

  // Off while something else uses the buttons. The colors are set again when it is switched on.
  void setEnabled(bool enabled);
  bool enabled() const { return enabled_; }

 private:
  void onDeviceEvent(const DeviceEvent& event) override;
  void press(const RemoteAssignment& remote, RemoteKey key);
  void stopDrivenMotors(size_t remote);
  int indexOf(const char* remote) const;
  void showColors();
  RgbCapability* lightOf(const char* target) const;

  DeviceRegistry& registry_;
  Engine& engine_;
  RemoteAssignment assignments_[kMaxRemotes];
  // Number of the command that a side has given last (MotorCapability::commandCount()), 0 if its
  // motor stands still: a motor that somebody else drives is left alone.
  uint32_t driven_[kMaxRemotes][RemoteAssignment::kSides] = {};
  size_t count_ = 0;
  bool enabled_ = true;
  bool colorsOutdated_ = false;
};

}  // namespace lpu
