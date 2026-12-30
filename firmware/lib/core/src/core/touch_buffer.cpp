#include "core/touch_buffer.h"

namespace lpu {

void TouchBuffer::push(Kind kind, uint32_t nowMs) { changes_[count_++] = {kind, x_, y_, nowMs}; }

void TouchBuffer::pop() {
  --count_;
  for (size_t i = 0; i < count_; ++i) changes_[i] = changes_[i + 1];
}

void TouchBuffer::sample(bool pressed, int x, int y, uint32_t nowMs) {
  // Begin and Move leave room for the End: a touch must never remain pressed.
  const bool room = count_ + 2 <= kCapacity;
  if (!pressed) {
    if (down_ && accepted_) push(Kind::End, nowMs);
    down_ = false;
    return;
  }
  const bool moved = x != x_ || y != y_;
  x_ = static_cast<int16_t>(x);
  y_ = static_cast<int16_t>(y);
  if (!down_) {
    down_ = true;
    accepted_ = room;
    if (accepted_) push(Kind::Begin, nowMs);
  } else if (accepted_ && moved) {
    if (count_ > 0 && changes_[count_ - 1].kind == Kind::Move) {
      changes_[count_ - 1].x = x_;
      changes_[count_ - 1].y = y_;
    } else if (room) {
      push(Kind::Move, nowMs);
    }
  }
}

TouchState TouchBuffer::read(uint32_t nowMs) {
  while (count_ > 0 && changes_[0].kind == Kind::Begin && nowMs - changes_[0].ms > kMaxAgeMs) {
    bool ended = false;
    while (count_ > 0 && !ended) {
      ended = changes_[0].kind == Kind::End;
      pop();
    }
    if (!ended) accepted_ = false;  // the finger is still there: ignored until it is lifted
  }
  if (count_ > 0) {
    state_ = {changes_[0].x, changes_[0].y, changes_[0].kind != Kind::End};
    pop();
  }
  return state_;
}

}  // namespace lpu
