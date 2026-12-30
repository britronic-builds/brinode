#include "bridge/remote_bridge.h"

#include <cstring>

#include "core/log.h"

namespace lpu {

namespace {

constexpr char kTag[] = "remote";

enum class Action : uint8_t { Up, Down, Stop };

Action actionOf(RemoteKey key) {
  switch (key) {
    case RemoteKey::APlus:
    case RemoteKey::BPlus:
      return Action::Up;
    case RemoteKey::AMinus:
    case RemoteKey::BMinus:
      return Action::Down;
    default:
      return Action::Stop;
  }
}

// Whether the motor runs because of the command with this number, 0 for none.
bool stillDriven(const MotorCapability& motor, uint32_t command) {
  return command != 0 && motor.speed() != 0 && motor.commandCount() == command;
}

int sideOf(RemoteKey key) { return key < RemoteKey::BPlus ? 0 : 1; }

}  // namespace

int nextStep(int value, int step, bool up, int low, int high) {
  if (step <= 0) return value;
  // Division that rounds down, also for negative numbers.
  int below = value / step;
  if (value < 0 && value % step != 0) --below;
  const bool onStep = value % step == 0;
  const int next = up ? (below + 1) * step : (onStep ? below - 1 : below) * step;
  return next < low ? low : next > high ? high : next;
}

int RemoteBridge::indexOf(const char* remote) const {
  for (size_t i = 0; i < count_; ++i) {
    if (strcmp(assignments_[i].remote, remote) == 0) return static_cast<int>(i);
  }
  return -1;
}

const RemoteAssignment* RemoteBridge::assignmentOf(const char* remote) const {
  const int index = indexOf(remote);
  return index < 0 ? nullptr : &assignments_[index];
}

void RemoteBridge::setAssignments(const RemoteAssignment* assignments, size_t count) {
  if (count > kMaxRemotes) count = kMaxRemotes;
  // What a remote control no longer operates must not keep going: nobody could stop it.
  for (size_t i = 0; i < count_; ++i) {
    for (int side = 0; side < RemoteAssignment::kSides; ++side) {
      const char* target = assignments_[i].targets[side];
      bool same = false;
      bool sameHub = false;
      const RgbCapability* light = lightOf(target);
      for (size_t j = 0; j < count; ++j) {
        const bool sameRemote = strcmp(assignments[j].remote, assignments_[i].remote) == 0;
        for (int k = 0; k < RemoteAssignment::kSides; ++k) {
          same =
              same || (sameRemote && k == side && strcmp(assignments[j].targets[k], target) == 0);
          sameHub = sameHub || lightOf(assignments[j].targets[k]) == light;
        }
      }
      if (!same) {
        const Device* device = registry_.find(target);
        auto* motor = device ? device->as<MotorCapability>() : nullptr;
        if (motor && stillDriven(*motor, driven_[i][side])) motor->stop();
      }
      if (light && !sameHub) lightOf(target)->setColor(Color::Off);
    }
  }

  uint32_t driven[kMaxRemotes][RemoteAssignment::kSides] = {};
  for (size_t j = 0; j < count; ++j) {
    const int before = indexOf(assignments[j].remote);
    for (int side = 0; before >= 0 && side < RemoteAssignment::kSides; ++side) {
      if (strcmp(assignments[j].targets[side], assignments_[before].targets[side]) == 0) {
        driven[j][side] = driven_[before][side];
      }
    }
  }
  for (size_t j = 0; j < count; ++j) assignments_[j] = assignments[j];
  memcpy(driven_, driven, sizeof(driven_));
  count_ = count;
  colorsOutdated_ = true;
}

void RemoteBridge::setEnabled(bool enabled) {
  if (enabled == enabled_) return;
  if (!enabled) {
    for (size_t i = 0; i < count_; ++i) stopDrivenMotors(i);
  }
  enabled_ = enabled;
  colorsOutdated_ = true;
}

void RemoteBridge::onDeviceEvent(const DeviceEvent& event) {
  const int index = indexOf(event.device->id());
  switch (event.type) {
    case DeviceEvent::Type::Added:
    case DeviceEvent::Type::Connected:
      colorsOutdated_ = true;
      break;
    case DeviceEvent::Type::Removed:
    case DeviceEvent::Type::Disconnected:
      if (index >= 0) stopDrivenMotors(static_cast<size_t>(index));
      break;
    case DeviceEvent::Type::ButtonPressed:
      if (index >= 0 && enabled_ && event.value >= 0 && event.value < kRemoteKeyCount) {
        press(assignments_[index], static_cast<RemoteKey>(event.value));
      }
      break;
    default:
      break;
  }
}

void RemoteBridge::press(const RemoteAssignment& remote, RemoteKey key) {
  if (key == RemoteKey::Green) {
    if (!remote.greenStops) return;
    LOG_W(kTag, "emergency stop");
    engine_.stopAll();
    return;
  }
  const int side = sideOf(key);
  const Device* target = registry_.find(remote.targets[side]);
  if (!target || !target->connected()) return;
  const Action action = actionOf(key);
  if (action != Action::Stop && claims_ && claims_->claims(remote.remote, key)) return;
  if (auto* motor = target->as<MotorCapability>()) {
    if (action == Action::Stop) {
      motor->setSpeed(0);  // counts as a command, so nobody starts the motor again
    } else {
      const int limit = motor->maxSpeed();
      motor->setSpeed(
          nextStep(motor->speed(), remote.stepPercent, action == Action::Up, -limit, limit));
    }
    driven_[&remote - assignments_][side] = motor->speed() ? motor->commandCount() : 0;
    LOG_I(kTag, "%s: %s to %d %%", remoteKeyName(key), target->id(), motor->speed());
  } else if (auto* light = target->as<LightCapability>()) {
    light->setBrightness(action == Action::Stop ? 0
                                                : nextStep(light->brightness(), remote.stepPercent,
                                                           action == Action::Up, 0, 100));
  }
}

// Without its remote control nobody could stop the train at the place where it is.
void RemoteBridge::stopDrivenMotors(size_t remote) {
  for (int side = 0; side < RemoteAssignment::kSides; ++side) {
    uint32_t& driven = driven_[remote][side];
    const Device* target = registry_.find(assignments_[remote].targets[side]);
    auto* motor = target ? target->as<MotorCapability>() : nullptr;
    if (motor && stillDriven(*motor, driven)) {
      LOG_W(kTag, "%s stopped, its remote control is gone or not in use", target->id());
      motor->stop();
    }
    driven = 0;
  }
}

RgbCapability* RemoteBridge::lightOf(const char* target) const {
  const Device* device = registry_.find(target);
  const Device* hub = device && device->parent() ? device->parent() : device;
  return hub ? hub->as<RgbCapability>() : nullptr;
}

void RemoteBridge::update() {
  if (!colorsOutdated_ || !enabled_) return;
  colorsOutdated_ = false;
  showColors();
}

void RemoteBridge::showColors() {
  for (size_t i = 0; i < count_; ++i) {
    const RemoteAssignment& remote = assignments_[i];
    if (auto* light = lightOf(remote.remote)) light->setColor(remote.color);
    for (const char* target : remote.targets) {
      if (auto* light = lightOf(target)) light->setColor(remote.color);
    }
  }
}

}  // namespace lpu
