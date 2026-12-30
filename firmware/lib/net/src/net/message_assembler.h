// Puts the messages of the WebSocket clients back together. TCP may deliver even a short message
// in pieces, and none of them may get lost: it could be "stop".
//
// Short messages have room for every client. For long ones, which are programs, there is a single
// buffer: whoever comes second is rejected until the first message has been read.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lpu {

// Used by one task only, except for releaseLong().
template <size_t Clients, size_t MaxShort>
class MessageAssembler {
 public:
  enum class Result : uint8_t {
    Incomplete,  // more to come
    Complete,    // see text(), length() and isLong()
    Rejected,    // too long, no room or not in order: the message is lost
  };

  // Before the first add(). Without it only short messages are accepted.
  void setLongBuffer(uint8_t* buffer, size_t size) {
    long_ = buffer;
    longSize_ = size;
  }

  // `starts` and `ends`: this piece is the first or the last one of its message. `isAlive(client)`
  // tells which unfinished messages nobody will continue.
  template <typename IsAlive>
  Result add(uint32_t client, bool starts, bool ends, const uint8_t* data, size_t length,
             IsAlive isAlive) {
    Slot* slot = find(client);
    if (starts == (slot != nullptr)) {  // begins anew too early, or continues nothing
      if (slot) drop(*slot);
      return Result::Rejected;
    }
    if (!slot) {
      for (Slot& other : slots_) {
        if (other.client != 0 && !isAlive(other.client)) drop(other);
      }
      slot = find(0);
      if (!slot) return Result::Rejected;
      slot->client = client;
      slot->length = 0;
      slot->isLong = false;
    }
    if (!slot->isLong && length > MaxShort - slot->length && !makeLong(*slot)) {
      drop(*slot);
      return Result::Rejected;
    }
    if (length > (slot->isLong ? longSize_ : MaxShort) - slot->length) {
      drop(*slot);
      return Result::Rejected;
    }
    if (length > 0) memcpy(textOf(*slot) + slot->length, data, length);
    slot->length += length;
    if (!ends) return Result::Incomplete;
    slot->client = 0;
    complete_ = slot;
    return Result::Complete;
  }

  // The message that add() has just completed, valid until its next call.
  const uint8_t* text() const { return complete_->isLong ? long_ : complete_->text; }
  size_t length() const { return complete_->length; }
  // This message lies in the long buffer and stays there until releaseLong().
  bool isLong() const { return complete_->isLong; }

  // From any task, once per long message.
  const uint8_t* longText() const { return long_; }
  void releaseLong() { longTaken_.store(false, std::memory_order_release); }

 private:
  struct Slot {
    uint32_t client = 0;  // 0 = free
    size_t length = 0;
    bool isLong = false;
    uint8_t text[MaxShort];
  };

  Slot* find(uint32_t client) {
    for (Slot& slot : slots_) {
      if (slot.client == client) return &slot;
    }
    return nullptr;
  }
  uint8_t* textOf(Slot& slot) { return slot.isLong ? long_ : slot.text; }
  bool makeLong(Slot& slot) {
    if (!long_ || longSize_ < MaxShort) return false;
    if (longTaken_.exchange(true, std::memory_order_acquire)) return false;
    memcpy(long_, slot.text, slot.length);
    slot.isLong = true;
    return true;
  }
  void drop(Slot& slot) {
    slot.client = 0;
    if (slot.isLong) releaseLong();
  }

  Slot slots_[Clients];
  const Slot* complete_ = slots_;
  uint8_t* long_ = nullptr;
  size_t longSize_ = 0;
  std::atomic<bool> longTaken_{false};
};

}  // namespace lpu
