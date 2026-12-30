// Bounded lock-free queue for handing messages from other tasks to the app loop.
//
// Many producers, many consumers; never blocks, never allocates. A full queue
// rejects the message and counts it. Algorithm: Dmitry Vyukov's bounded MPMC queue.
//
// Instances must live in internal RAM on the ESP32 (static objects do): atomic
// compare-and-swap does not work on PSRAM.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace lpu {

template <typename T, size_t Capacity>
class BoundedQueue {
  static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
                "Capacity must be a power of two");
  static_assert(std::is_trivially_copyable<T>::value, "T must be trivially copyable");

 public:
  BoundedQueue() {
    for (uint32_t i = 0; i < Capacity; ++i) cells_[i].seq.store(i, std::memory_order_relaxed);
  }
  BoundedQueue(const BoundedQueue&) = delete;
  BoundedQueue& operator=(const BoundedQueue&) = delete;

  bool push(const T& value) {
    uint32_t pos = tail_.load(std::memory_order_relaxed);
    for (;;) {
      Cell& cell = cells_[pos & kMask];
      const uint32_t seq = cell.seq.load(std::memory_order_acquire);
      const int32_t diff = static_cast<int32_t>(seq - pos);
      if (diff == 0) {
        if (tail_.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) {
          cell.value = value;
          cell.seq.store(pos + 1, std::memory_order_release);
          return true;
        }
      } else if (diff < 0) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return false;
      } else {
        pos = tail_.load(std::memory_order_relaxed);
      }
    }
  }

  bool pop(T& out) {
    uint32_t pos = head_.load(std::memory_order_relaxed);
    for (;;) {
      Cell& cell = cells_[pos & kMask];
      const uint32_t seq = cell.seq.load(std::memory_order_acquire);
      const int32_t diff = static_cast<int32_t>(seq - (pos + 1));
      if (diff == 0) {
        if (head_.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) {
          out = cell.value;
          cell.seq.store(pos + static_cast<uint32_t>(Capacity), std::memory_order_release);
          return true;
        }
      } else if (diff < 0) {
        return false;
      } else {
        pos = head_.load(std::memory_order_relaxed);
      }
    }
  }

  // Messages rejected since start because the queue was full.
  uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

  static constexpr size_t capacity() { return Capacity; }

 private:
  static constexpr uint32_t kMask = static_cast<uint32_t>(Capacity - 1);

  struct Cell {
    std::atomic<uint32_t> seq;
    T value;
  };

  Cell cells_[Capacity];
  std::atomic<uint32_t> tail_{0};
  std::atomic<uint32_t> head_{0};
  std::atomic<uint32_t> dropped_{0};
};

}  // namespace lpu
