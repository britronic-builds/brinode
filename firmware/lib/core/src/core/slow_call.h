// Names calls that held up the app loop. LoopMonitor only tells the part of the loop.
//
// Usage:  SlowCall watch("web send");  // until the end of the scope
//
// Costs two readings of the clock, so it may stay around calls that wait for hardware, for the
// flash or for another task.
#pragma once

#include <cstdint>

#include "core/log.h"

namespace lpu {

class SlowCall {
 public:
  static constexpr uint32_t kLimitMs = 50;

  // `what` has to outlive the object.
  explicit SlowCall(const char* what) : what_(what), startMs_(Logger::instance().now()) {}
  ~SlowCall() {
    const uint32_t ms = Logger::instance().now() - startMs_;
    if (ms >= kLimitMs) LOG_W("slow", "%s took %u ms", what_, static_cast<unsigned>(ms));
  }
  SlowCall(const SlowCall&) = delete;
  SlowCall& operator=(const SlowCall&) = delete;

 private:
  const char* const what_;
  const uint32_t startMs_;
};

}  // namespace lpu
