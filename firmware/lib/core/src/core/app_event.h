// Message from another task (BLE host, network) to the app loop.
//
// Callbacks push an AppEvent and return; the app loop is the only place that
// changes state (see docs/architecture.md, "Nebenläufigkeit").
#pragma once

#include <cstdint>

#include "core/bounded_queue.h"

namespace lpu {

struct AppEvent {
  // Module the event is routed to.
  enum class Target : uint8_t { None, SelfTest, Modules, Net };

  static constexpr uint8_t kMaxData = 32;

  Target target = Target::None;
  uint8_t length = 0;  // used bytes in data
  uint16_t code = 0;   // meaning is defined by the target module
  uint32_t value = 0;
  uint8_t data[kMaxData] = {};
};

using AppEventQueue = BoundedQueue<AppEvent, 64>;

}  // namespace lpu
