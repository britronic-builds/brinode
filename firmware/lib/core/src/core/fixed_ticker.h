// Fixed-rate tick source for the app loop.
//
// Tick times are exact multiples of the period, independent of when the loop gets
// to run. After a delay the missed ticks are caught up; after a long stall the
// excess is dropped and counted instead of running a burst.
#pragma once

#include <cstdint>

namespace lpu {

class FixedTicker {
 public:
  FixedTicker(uint32_t periodMs, uint32_t maxCatchUp)
      : periodMs_(periodMs), maxCatchUp_(maxCatchUp) {}

  void begin(uint32_t nowMs) {
    nextMs_ = nowMs + periodMs_;
    dropped_ = 0;
    maxLatenessMs_ = 0;
  }

  // Returns true once per due tick and stores its nominal time. Call in a loop with the time from
  // before the loop. With the current time, ticks that take longer than the period would never let
  // it end.
  bool next(uint32_t nowMs, uint32_t& tickMs) {
    const int32_t late = static_cast<int32_t>(nowMs - nextMs_);
    if (late < 0) return false;
    if (static_cast<uint32_t>(late) > maxLatenessMs_) maxLatenessMs_ = static_cast<uint32_t>(late);
    const uint32_t pending = static_cast<uint32_t>(late) / periodMs_;
    if (pending > maxCatchUp_) {
      const uint32_t skip = pending - maxCatchUp_;
      dropped_ += skip;
      nextMs_ += skip * periodMs_;
    }
    tickMs = nextMs_;
    nextMs_ += periodMs_;
    return true;
  }

  // Time until the next tick is due, 0 if one is due already.
  uint32_t remaining(uint32_t nowMs) const {
    const int32_t left = static_cast<int32_t>(nextMs_ - nowMs);
    return left > 0 ? static_cast<uint32_t>(left) : 0;
  }

  uint32_t periodMs() const { return periodMs_; }
  uint32_t dropped() const { return dropped_; }
  uint32_t maxLatenessMs() const { return maxLatenessMs_; }
  void resetStats() {
    dropped_ = 0;
    maxLatenessMs_ = 0;
  }

 private:
  uint32_t periodMs_;
  uint32_t maxCatchUp_;
  uint32_t nextMs_ = 0;
  uint32_t dropped_ = 0;
  uint32_t maxLatenessMs_ = 0;
};

}  // namespace lpu
