// A network service (Wi-Fi, HTTP, OTA, log stream). Implementation: EspNetwork.
#pragma once

#include <cstdint>

#include "core/app_event.h"

namespace lpu {

class NetService {
 public:
  virtual ~NetService() = default;

  // Network callbacks push into `queue`; the app loop hands the events back to
  // onEvent().
  virtual bool begin(AppEventQueue& queue) = 0;
  virtual void onEvent(const AppEvent& event) = 0;
  virtual void update(uint32_t nowMs) = 0;
};

}  // namespace lpu
