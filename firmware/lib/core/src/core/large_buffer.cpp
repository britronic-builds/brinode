#include "core/large_buffer.h"

#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#else
#include <cstdlib>
#endif

namespace lpu {

void* allocateLarge(size_t size) {
#if defined(ESP_PLATFORM)
  void* memory = heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return memory ? memory : heap_caps_calloc(1, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#else
  return calloc(1, size);
#endif
}

}  // namespace lpu
