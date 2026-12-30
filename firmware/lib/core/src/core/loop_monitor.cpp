#include "core/loop_monitor.h"

namespace lpu {

const char* loopStageName(LoopStage stage) {
  static constexpr const char* kNames[] = {
      "wait",     "board",   "events", "lego",    "sound",    "lamps",   "devices", "remote",
      "pairings", "program", "play",   "network", "selftest", "screens", "battery", "draw"};
  static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<size_t>(LoopStage::Count),
                "every stage needs a name");
  return stage < LoopStage::Count ? kNames[static_cast<size_t>(stage)] : "?";
}

void LoopMonitor::beginPass(uint32_t nowUs) {
  enter(LoopStage::Wait, nowUs);  // closes the last stage
  if (started_ && !ignorePass_) {
    Pause pass;
    pass.us = nowUs - passStartUs_;
    for (size_t i = 0; i < kStages; ++i) {
      if (stageUs_[i] <= pass.stageUs) continue;
      pass.stageUs = stageUs_[i];
      pass.stage = static_cast<LoopStage>(i);
    }
    if (pass.us > longest_.us) longest_ = pass;
    if (pass.us > kLimitUs) {
      ++pauses_;
      if (pass.us > unreported_.us) unreported_ = pass;
    }
  }
  started_ = true;
  ignorePass_ = false;
  passStartUs_ = nowUs;
  for (uint32_t& us : stageUs_) us = 0;
}

void LoopMonitor::enter(LoopStage stage, uint32_t nowUs) {
  stageUs_[static_cast<size_t>(stage_)] += nowUs - stageStartUs_;
  stage_ = stage;
  stageStartUs_ = nowUs;
}

void LoopMonitor::reset() {
  longest_ = Pause();
  pauses_ = 0;
  ignorePass_ = true;
}

bool LoopMonitor::takeReport(uint32_t nowUs, Pause& pause) {
  if (unreported_.us == 0 || nowUs - reportedUs_ < kReportIntervalUs) return false;
  pause = unreported_;
  unreported_ = Pause();
  reportedUs_ = nowUs;
  return true;
}

}  // namespace lpu
