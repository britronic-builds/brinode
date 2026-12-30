#include "devices/device_registry.h"

#include <cstring>

namespace lpu {

namespace {
DeviceEvent lifecycleEvent(DeviceEvent::Type type, Device& device) {
  return DeviceEvent{type, &device, CapabilityType::Motor, 0};
}
}  // namespace

bool DeviceRegistry::add(Device& device) {
  if (count_ >= kMaxDevices || device.id()[0] == '\0' || find(device.id())) return false;
  if (device.parent() && find(device.parent()->id()) != device.parent()) return false;
  devices_[count_++] = &device;
  notify(lifecycleEvent(DeviceEvent::Type::Added, device));
  return true;
}

bool DeviceRegistry::remove(Device& device) {
  if (find(device.id()) != &device) return false;

  // Restart the search after each child: removing one shifts the array.
  for (size_t i = 0; i < count_;) {
    if (devices_[i]->parent() == &device) {
      remove(*devices_[i]);
      i = 0;
    } else {
      ++i;
    }
  }

  for (size_t i = 0; i < count_; ++i) {
    if (devices_[i] != &device) continue;
    for (size_t j = i + 1; j < count_; ++j) devices_[j - 1] = devices_[j];
    devices_[--count_] = nullptr;
    notify(lifecycleEvent(DeviceEvent::Type::Removed, device));
    return true;
  }
  return false;
}

Device* DeviceRegistry::find(const char* id) const {
  if (!id) return nullptr;
  for (size_t i = 0; i < count_; ++i) {
    if (strcmp(devices_[i]->id(), id) == 0) return devices_[i];
  }
  return nullptr;
}

Device* DeviceRegistry::findOnly(CapabilityType type) const {
  Device* found = nullptr;
  for (size_t i = 0; i < count_; ++i) {
    if (!devices_[i]->has(type)) continue;
    if (found) return nullptr;
    found = devices_[i];
  }
  return found;
}

bool DeviceRegistry::addListener(DeviceListener& listener) {
  for (DeviceListener* existing : listeners_) {
    if (existing == &listener) return true;
  }
  for (DeviceListener*& slot : listeners_) {
    if (!slot) {
      slot = &listener;
      return true;
    }
  }
  return false;
}

void DeviceRegistry::removeListener(DeviceListener& listener) {
  for (DeviceListener*& slot : listeners_) {
    if (slot == &listener) slot = nullptr;
  }
}

void DeviceRegistry::notify(const DeviceEvent& event) {
  for (DeviceListener* listener : listeners_) {
    if (listener) listener->onDeviceEvent(event);
  }
}

void DeviceRegistry::stopAll() {
  for (size_t i = 0; i < count_; ++i) {
    if (auto* motor = devices_[i]->as<MotorCapability>()) motor->stop();
    if (auto* stepper = devices_[i]->as<StepperCapability>()) stepper->stop();
    if (auto* sound = devices_[i]->as<SoundCapability>()) sound->stop();
  }
}

}  // namespace lpu
