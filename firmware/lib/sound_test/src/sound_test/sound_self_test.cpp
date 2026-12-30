#include "sound_test/sound_self_test.h"

namespace lpu {

using selftest::Prompt;
using selftest::Status;

namespace {

constexpr uint32_t kToleranceMs = 250;  // blocks of 80 ms, buffers of the output, the app loop

Status cannotPlay(selftest::Step& step, const TrainSpeaker& speaker) {
  if (!speaker.ready()) {
    step.setDetail("no speaker");
    return Status::Fail;
  }
  if (speaker.volume() == 0) {
    step.setDetail("volume is off");
    return Status::Fail;
  }
  return Status::Running;
}

}  // namespace

Status HornStep::begin(Prompt&, uint32_t nowMs) {
  const Status status = cannotPlay(*this, speaker_);
  if (status != Status::Running) return status;
  startMs_ = nowMs;
  speaker_.playTest();
  return Status::Running;
}

Status HornStep::poll(Prompt&, uint32_t nowMs) {
  if (speaker_.effectPlaying()) return Status::Running;
  const uint32_t took = nowMs - startMs_;
  const uint32_t expected = effectDurationMs(Effect::Horn);
  setDetail("took %u ms, expected %u", static_cast<unsigned>(took),
            static_cast<unsigned>(expected));
  return took + kToleranceMs >= expected && took <= expected + kToleranceMs ? Status::Pass
                                                                            : Status::Fail;
}

Status DriveNoiseStep::begin(Prompt&, uint32_t nowMs) {
  const Status status = cannotPlay(*this, speaker_);
  if (status != Status::Running) return status;
  startMs_ = nowMs;
  gapsBefore_ = speaker_.gaps();
  speaker_.resetLongestUpdate();
  braking_ = false;
  speaker_.simulate(100);
  return Status::Running;
}

Status DriveNoiseStep::poll(Prompt&, uint32_t nowMs) {
  const uint32_t elapsed = nowMs - startMs_;
  if (elapsed >= kDriveMs && !braking_) {
    braking_ = true;
    speaker_.simulate(0);
    speaker_.playTest();
  }
  if (elapsed < kDriveMs + kBrakeMs) return Status::Running;
  const unsigned gaps = speaker_.gaps() - gapsBefore_;
  const uint32_t longest = speaker_.longestUpdateMs();
  setDetail("%u gaps in %u s, calculated for %u ms", gaps, static_cast<unsigned>(elapsed / 1000),
            static_cast<unsigned>(longest));
  return gaps == 0 && longest <= kUpdateLimitMs ? Status::Pass : Status::Fail;
}

}  // namespace lpu
