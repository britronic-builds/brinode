// Hands out pieces of the caller's memory. Internal.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <new>

namespace bricode {
namespace detail {

// Everything is loaded twice with the same code: the first pass only measures and checks,
// the second one writes. So a document with a mistake never destroys what is loaded.
class Arena {
 public:
  // `base` must be aligned for any type. `used` bytes stay untouched.
  Arena(uint8_t* base, size_t size, size_t used, bool write)
      : base_(base), size_(size), used_(used), write_(write) {}

  // Room for `count` objects; nullptr if this pass does not write or if they do not fit.
  template <typename T>
  T* make(size_t count) {
    const size_t start = (used_ + alignof(T) - 1) / alignof(T) * alignof(T);
    if (full_ || start > size_ || count > (size_ - start) / sizeof(T)) {
      full_ = true;
      return nullptr;
    }
    used_ = start + count * sizeof(T);
    if (!write_ || count == 0) return nullptr;
    T* items = reinterpret_cast<T*>(base_ + start);
    for (size_t i = 0; i < count; ++i) new (&items[i]) T();
    return items;
  }

  size_t used() const { return used_; }
  bool full() const { return full_; }

 private:
  uint8_t* base_;
  size_t size_;
  size_t used_;
  bool write_;
  bool full_ = false;
};

}  // namespace detail
}  // namespace bricode
