// A device: stable ID, type, picture and a list of capabilities.
//
// A LEGO hub is a composite: the hub itself plus one child device per used port.
// Children point to their parent through parent().
#pragma once

#include <cstddef>
#include <cstdint>

#include "devices/capability.h"

namespace lpu {

class Device {
 public:
  static constexpr size_t kIdSize = 24;
  static constexpr size_t kMaxCapabilities = 6;

  // `id` is copied (longer IDs are cut off). `typeName` and `icon` must be string
  // literals. `parent` must outlive this device.
  Device(const char* id, const char* typeName, const char* icon, Device* parent = nullptr);
  virtual ~Device() = default;
  Device(const Device&) = delete;
  Device& operator=(const Device&) = delete;

  const char* id() const { return id_; }
  const char* typeName() const { return typeName_; }
  const char* icon() const { return icon_; }
  Device* parent() const { return parent_; }

  // For people: the name stored in a hub, or the label of the port ("A") of a child.
  virtual const char* name() const { return typeName_; }

  virtual bool connected() const { return true; }

  // Called once per app loop tick.
  virtual void update(uint32_t nowMs) { (void)nowMs; }

  size_t capabilityCount() const { return capabilityCount_; }
  Capability* capabilityAt(size_t index) const {
    return index < capabilityCount_ ? capabilities_[index] : nullptr;
  }
  Capability* capability(CapabilityType type) const;
  bool has(CapabilityType type) const { return capability(type) != nullptr; }

  // Typed access: if (auto* motor = device.as<MotorCapability>()) motor->stop();
  template <typename T>
  T* as() const {
    return static_cast<T*>(capability(T::kType));
  }

 protected:
  // At most one capability per type. The capability must outlive the device.
  bool addCapability(Capability& capability);

 private:
  char id_[kIdSize];
  const char* typeName_;
  const char* icon_;
  Device* parent_;
  Capability* capabilities_[kMaxCapabilities] = {};
  size_t capabilityCount_ = 0;
};

}  // namespace lpu
