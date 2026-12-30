// Internal RAM: what Wi-Fi, Bluetooth and task stacks compete for.
#pragma once

#include <cstddef>

namespace lpu {
namespace hal {

struct InternalMemory {
  size_t free;
  size_t largestBlock;
  size_t minimum;  // lowest value of `free` since the start
};
InternalMemory internalMemory();

// "MEMORY <where>: free 60 kB, block 40 kB, lowest 50 kB". The differences between two
// places show what the steps in between take.
void logMemory(const char* where);

// Unused stack of the tasks that we configure, in bytes, as text. Returns the smallest one.
size_t describeStacks(char* out, size_t outSize);

}  // namespace hal
}  // namespace lpu
