// Memory for big, rarely used data. On boards with PSRAM it stays out of the internal RAM,
// which Wi-Fi and Bluetooth need for themselves.
//
// Not for atomics, task stacks, or data used in interrupts. Not before setup().
#pragma once

#include <cstddef>
#include <new>
#include <utility>

namespace lpu {

// Zeroed. nullptr if there is no memory. Never freed: for objects that live for ever.
void* allocateLarge(size_t size);

template <typename T, typename... Args>
T* createLarge(Args&&... args) {
  void* memory = allocateLarge(sizeof(T));
  return memory ? new (memory) T(std::forward<Args>(args)...) : nullptr;
}

}  // namespace lpu
