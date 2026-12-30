#include "devices/base_device.h"

#include <cstdio>

namespace lpu {

Device::Device(const char* id, const char* typeName, const char* icon, Device* parent)
    : typeName_(typeName), icon_(icon), parent_(parent) {
  snprintf(id_, sizeof(id_), "%s", id ? id : "");
}

Capability* Device::capability(CapabilityType type) const {
  for (size_t i = 0; i < capabilityCount_; ++i) {
    if (capabilities_[i]->type() == type) return capabilities_[i];
  }
  return nullptr;
}

bool Device::addCapability(Capability& capability) {
  if (capabilityCount_ >= kMaxCapabilities || has(capability.type())) return false;
  capabilities_[capabilityCount_++] = &capability;
  return true;
}

}  // namespace lpu
