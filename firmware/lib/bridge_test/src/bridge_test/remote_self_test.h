// Hardware checklist of WP-13 as steps of the self-test: a person presses the buttons of the
// remote control, and the current of the motor shows whether the train does what it should.
#pragma once

#include "bridge/remote_bridge.h"
#include "lego/lego_self_test.h"
#include "pairing/pairings.h"
#include "selftest/self_test.h"

namespace lpu {

// The person presses one button several times. Judged by the speed that is requested from the
// hub and by the current. Uses the side the motor is assigned to.
//
// While a self-test runs, the application switches the bridge off, so that the buttons do
// nothing in the other steps. This one switches it on for itself.
class RemoteDriveStep : public selftest::Step {
 public:
  enum class Kind : uint8_t {
    Faster,   // plus: from 0 to 50 % or more
    Slower,   // minus: down to 0 again
    Reverse,  // minus: from 0 to -50 % or less
    Stop,     // red
    Green,    // emergency stop
    Limit,    // plus: ends at the top speed, which is lower for this step
  };
  static constexpr int kSpeed = 50;
  static constexpr int kLimit = 30;
  static constexpr int kWithoutLimit = 80;
  static constexpr int kMaxAttempts = 3;

  RemoteDriveStep(const char* id, LegoTestBench& bench, RemoteBridge& bridge, Kind kind,
                  uint32_t timeoutMs)
      : Step(id, timeoutMs), bench_(bench), bridge_(bridge), kind_(kind) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override;
  bool needsPerson() const override { return true; }

 private:
  enum class Phase : uint8_t { Idle, Starting, Pressing, Running, WithoutLimit, Stopping };

  bool findSide();
  bool presses(int& wanted) const;  // false if another button was pressed
  selftest::Status startAgain(selftest::Prompt& prompt, uint32_t nowMs);
  void enter(Phase phase, uint32_t nowMs);
  int average() const { return samples_ ? sum_ / samples_ : -1; }
  bool mustStand() const {
    return kind_ == Kind::Slower || kind_ == Kind::Stop || kind_ == Kind::Green;
  }

  LegoTestBench& bench_;
  RemoteBridge& bridge_;
  Kind kind_;

  char motorId_[Device::kIdSize] = "";
  int formerLimit_ = MotorCapability::kMaxSpeed;
  RemoteKey key_ = RemoteKey::Green;
  int needed_ = 0;  // presses
  int shown_ = 0;   // presses that the display still asks for
  int startSpeed_ = 0;
  int expected_ = 0;  // speed after the last press
  int attempts_ = 0;
  Phase phase_ = Phase::Idle;
  uint32_t phaseMs_ = 0;
  int sum_ = 0;
  int samples_ = 0;
  int idleMa_ = 0;
  int runningMa_ = 0;
};

// Asks whether the lights of hub and remote control show that they belong together.
class SameColorStep : public selftest::QuestionStep {
 public:
  SameColorStep(const char* id, RemoteBridge& bridge, uint32_t timeoutMs)
      : QuestionStep(id, selftest::Question::SameColor, timeoutMs), bridge_(bridge) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override { bridge_.setEnabled(false); }

 private:
  RemoteBridge& bridge_;
};

// After a restart: hub, motor and remote control are back without anything being done at this
// device. If that takes longer, the display asks for the green buttons, because the devices may
// have switched themselves off in the meantime.
class ReturnStep : public selftest::Step {
 public:
  static constexpr uint32_t kAskMs = 40000;

  ReturnStep(const char* id, LegoTestBench& bench, const Pairings& pairings, uint32_t timeoutMs)
      : Step(id, timeoutMs), bench_(bench), pairings_(pairings) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  bool needsPerson() const override { return true; }

 private:
  LegoTestBench& bench_;
  const Pairings& pairings_;
  uint32_t startMs_ = 0;
  uint32_t hubMs_ = 0;  // time since the restart, 0 = not there yet
  uint32_t remoteMs_ = 0;
  int shown_ = 0;
  bool asked_ = false;
};

// Where App::restart() leaves Pairings::fingerprint().
constexpr char kBeforeRestartKey[] = "restart_check";

// After a restart: names, assignment and top speed are those from before.
class RememberedStep : public selftest::Step {
 public:
  RememberedStep(const char* id, LegoTestBench& bench, Pairings& pairings,
                 const RemoteBridge& bridge, KeyValueStore& store)
      : Step(id, 0), bench_(bench), pairings_(pairings), bridge_(bridge), store_(store) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt&, uint32_t) override { return selftest::Status::Fail; }

 private:
  LegoTestBench& bench_;
  Pairings& pairings_;
  const RemoteBridge& bridge_;
  KeyValueStore& store_;
};

}  // namespace lpu
