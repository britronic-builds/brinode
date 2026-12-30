#if defined(ESP_PLATFORM)

#include <Arduino.h>

#include "core/large_buffer.h"
#include "lego/lego_devices.h"

namespace lpu {

namespace {

uint32_t uptimeMs() { return millis(); }

// Almost 20 kB that only the app loop uses: in PSRAM where available, so that internal RAM
// stays free for the radio.
LegoAdapter& create() {
  auto* adapter = createLarge<LegoDevices>(lwp3::NimbleTransport::instance(), uptimeMs);
  if (!adapter) abort();  // at the start, nothing works without memory
  return *adapter;
}

}  // namespace

LegoAdapter& bluetoothLegoAdapter() {
  static LegoAdapter& adapter = create();
  return adapter;
}

}  // namespace lpu

#endif  // ESP_PLATFORM
