// Text that the app loop replaces and the web server hands out from its own task.
#pragma once

#include <cstddef>
#include <mutex>

#include "core/large_buffer.h"

namespace lpu {

template <size_t Size>
class SharedText {
 public:
  // Calls `write(char* out, size_t size)`, which returns the length without terminator.
  template <typename Write>
  void write(Write write) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!text_) text_ = static_cast<char*>(allocateLarge(Size));
    if (text_) length_ = write(text_, Size);
  }

  // Calls `use(const char* text, size_t length)` while the text cannot change.
  template <typename Use>
  void read(Use use) {
    std::lock_guard<std::mutex> lock(mutex_);
    use(text_ ? static_cast<const char*>(text_) : "", length_);
  }

 private:
  std::mutex mutex_;
  size_t length_ = 0;
  char* text_ = nullptr;  // from the first write() on; lives as long as the device runs
};

}  // namespace lpu
