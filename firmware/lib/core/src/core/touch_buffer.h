// Keeps touches until the user interface has fetched them. The panel is read more often than
// the interface asks, so a short tap may begin and end between two of its questions.
//
// App loop only.
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {

struct TouchState {
  int16_t x = 0;
  int16_t y = 0;
  bool pressed = false;
};

class TouchBuffer {
 public:
  // A touch that nobody has asked for that long, e.g. during an update, is forgotten: nobody
  // expects a reaction any more.
  static constexpr uint32_t kMaxAgeMs = 1000;

  // What the panel says at the moment. Without a finger the position does not matter.
  void sample(bool pressed, int x, int y, uint32_t nowMs);

  // The next change, one per call: beginning, movement (only the latest position) and end of
  // each touch. Without a change the same as before.
  TouchState read(uint32_t nowMs);

 private:
  enum class Kind : uint8_t { Begin, Move, End };
  struct Change {
    Kind kind;
    int16_t x, y;
    uint32_t ms;
  };
  static constexpr size_t kCapacity = 16;

  void push(Kind kind, uint32_t nowMs);
  void pop();

  Change changes_[kCapacity] = {};
  size_t count_ = 0;
  bool down_ = false;      // a finger is on the panel
  bool accepted_ = false;  // and its touch is recorded
  int16_t x_ = 0;
  int16_t y_ = 0;
  TouchState state_;  // as last read
};

}  // namespace lpu
