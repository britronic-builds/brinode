// Driver for an M5Stack module or unit (servo, stepper, light, sensor). Interface
// only, first implementation in WP-40.
#pragma once

#include <cstdint>

#include "devices/device_registry.h"

namespace lpu {

class ModuleDriver {
 public:
  virtual ~ModuleDriver() = default;

  virtual const char* name() const = 0;

  // Initializes the hardware and registers its devices. Returns false if the module
  // does not respond.
  virtual bool begin(DeviceRegistry& registry) = 0;
  virtual void update(uint32_t nowMs) = 0;
};

}  // namespace lpu
