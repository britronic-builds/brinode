// Hardware checklist of WP-27 as steps of the self-test. No train is needed: the noise follows a
// speed that the step makes up.
#pragma once

#include "selftest/self_test.h"
#include "sound/train_speaker.h"

namespace lpu {

// The output takes the horn in as much time as it lasts.
class HornStep : public selftest::Step {
 public:
  explicit HornStep(TrainSpeaker& speaker) : Step("horn-plays", 5000), speaker_(speaker) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;

 private:
  TrainSpeaker& speaker_;
  uint32_t startMs_ = 0;
};

// Starts, runs, and brakes, there with the horn, which is the most to calculate. The noise must not
// have gaps, and the calculation must leave time for the rest of the app loop.
class DriveNoiseStep : public selftest::Step {
 public:
  static constexpr uint32_t kDriveMs = 4000;
  static constexpr uint32_t kBrakeMs = 3000;
  static constexpr uint32_t kUpdateLimitMs = 40;  // half a block

  explicit DriveNoiseStep(TrainSpeaker& speaker) : Step("drive-plays", 15000), speaker_(speaker) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override { speaker_.simulate(TrainSpeaker::kNotSimulated); }

 private:
  TrainSpeaker& speaker_;
  uint32_t startMs_ = 0;
  uint32_t gapsBefore_ = 0;
  bool braking_ = false;
};

}  // namespace lpu
