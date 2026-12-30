// Hardware checklist of WP-24 as steps of the self-test: an editor in the network drives the
// train, and the current of the motor shows whether it really runs and stops.
#pragma once

#include "lego/lego_self_test.h"
#include "play/play_api.h"
#include "selftest/self_test.h"

namespace lpu {

// Waits until the train hub is connected, which happens by itself for a known one. Unlike
// ConnectStep it needs no remote control.
class HubStep : public selftest::Step {
 public:
  HubStep(const char* id, LegoTestBench& bench, uint32_t timeoutMs)
      : Step(id, timeoutMs), bench_(bench) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  bool needsPerson() const override { return true; }

 private:
  LegoTestBench& bench_;
};

// Does nothing with the motor itself: it says READY, and then the editor has to start and stop
// it. How it stops, with a message, by closing the connection or at the end of a program, is up to
// the editor.
//
// With `stored`, the editor only stores a program under this ID. The step starts it, as somebody at
// the display would do.
//
// While a self-test runs, the application does not let editors do anything. This step does.
class WebDriveStep : public selftest::Step {
 public:
  static constexpr uint32_t kTimeoutMs = 60000;

  WebDriveStep(const char* id, LegoTestBench& bench, PlayApi& play, const char* stored = nullptr)
      : Step(id, kTimeoutMs), bench_(bench), play_(play), stored_(stored) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override;
  bool needsPerson() const override { return true; }

 protected:
  LegoTestBench& bench_;
  PlayApi& play_;

 private:
  enum class Phase : uint8_t { Idle, Waiting, Running, Stopping };

  void enter(Phase phase, uint32_t nowMs);
  int average() const { return samples_ ? sum_ / samples_ : -1; }

  const char* const stored_;
  bool started_ = false;
  Phase phase_ = Phase::Idle;
  uint32_t phaseMs_ = 0;
  int sum_ = 0;
  int samples_ = 0;
  int idleMa_ = 0;
  int runningMa_ = 0;
  char motorId_[Device::kIdSize] = "";
};

// The editor sends a program that starts the motor when the button A+ of the remote control is
// pressed, and stops it at its end. The person presses it. Skipped without a remote control.
class ButtonProgramStep : public WebDriveStep {
 public:
  using WebDriveStep::WebDriveStep;
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;

 private:
  bool asked_ = false;
};

// The display shows people who want to get on: passes when somebody taps them and the animation
// ends in time.
class SceneStep : public selftest::Step {
 public:
  static constexpr uint32_t kTimeoutMs = 60000;

  SceneStep(const char* id, SceneStage& stage) : Step(id, kTimeoutMs), stage_(stage) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override { stage_.close(); }
  bool needsPerson() const override { return true; }

 private:
  SceneStage& stage_;
  uint32_t shownMs_ = 0;
  uint32_t tappedMs_ = 0;
  bool tapped_ = false;
};

}  // namespace lpu
