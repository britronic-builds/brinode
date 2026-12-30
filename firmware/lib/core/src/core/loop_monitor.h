// Measures how long each pass of the app loop takes and which part of it was the slowest.
// While a pass lasts, nobody reads the touch panel and nothing moves on the display.
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {

enum class LoopStage : uint8_t {
  Wait,  // sleeping until the next tick, or other tasks on the same core
  Board,
  Events,
  Lego,
  Sound,
  Lamps,    // those of the board
  Devices,  // all others
  Remote,   // remote controls drive motors
  Pairings,
  Program,
  Play,  // reports to the tablets
  Network,
  SelfTest,
  Screens,
  Battery,
  Draw,
  Count,
};
const char* loopStageName(LoopStage stage);

class LoopMonitor {
 public:
  static constexpr uint32_t kLimitUs = 30000;
  static constexpr uint32_t kReportIntervalUs = 10000000;

  struct Pause {
    uint32_t us = 0;
    LoopStage stage = LoopStage::Wait;  // the slowest part
    uint32_t stageUs = 0;
  };

  // Start of a pass; ends the one before.
  void beginPass(uint32_t nowUs);
  // From here on the time counts for `stage`; a stage may be entered several times.
  void enter(LoopStage stage, uint32_t nowUs);

  // Since the last reset(). The pass that is running at that moment does not count.
  void reset();
  const Pause& longest() const { return longest_; }
  uint32_t pauses() const { return pauses_; }  // passes above the limit

  // The longest pass above the limit since the last report; at most one in ten seconds, so that
  // the log keeps its older lines.
  bool takeReport(uint32_t nowUs, Pause& pause);

 private:
  static constexpr size_t kStages = static_cast<size_t>(LoopStage::Count);

  bool started_ = false;
  bool ignorePass_ = false;
  uint32_t passStartUs_ = 0;
  uint32_t stageStartUs_ = 0;
  LoopStage stage_ = LoopStage::Wait;
  uint32_t stageUs_[kStages] = {};
  Pause longest_;
  uint32_t pauses_ = 0;
  Pause unreported_;
  uint32_t reportedUs_ = 0;
};

}  // namespace lpu
