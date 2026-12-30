#include "hal/memory.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <cstdint>
#include <cstdio>

#include "core/log.h"

namespace lpu {
namespace hal {

namespace {
constexpr uint32_t kInternal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
unsigned kB(size_t bytes) { return static_cast<unsigned>(bytes / 1024); }
}  // namespace

InternalMemory internalMemory() {
  return {heap_caps_get_free_size(kInternal), heap_caps_get_largest_free_block(kInternal),
          heap_caps_get_minimum_free_size(kInternal)};
}

void logMemory(const char* where) {
  const InternalMemory memory = internalMemory();
  LOG_I("memory", "MEMORY %s: free %u kB, block %u kB, lowest %u kB", where, kB(memory.free),
        kB(memory.largestBlock), kB(memory.minimum));
}

size_t describeStacks(char* out, size_t outSize) {
  struct Task {
    const char* name;
    const char* label;
  };
  static constexpr Task kTasks[] = {
      {"loopTask", "loop"}, {"async_tcp", "web"}, {"nimble_host", "ble"}, {"lwp3", "lego"}};
  size_t smallest = SIZE_MAX;
  size_t used = 0;
  out[0] = '\0';
  for (const Task& task : kTasks) {
    const TaskHandle_t handle = xTaskGetHandle(task.name);
    if (!handle) continue;
    const size_t left = uxTaskGetStackHighWaterMark(handle);
    if (left < smallest) smallest = left;
    const int length = snprintf(out + used, outSize - used, "%s%s %u", used ? ", " : "", task.label,
                                static_cast<unsigned>(left));
    if (length > 0) used += static_cast<size_t>(length);
    if (used >= outSize) break;
  }
  return smallest;
}

}  // namespace hal
}  // namespace lpu
