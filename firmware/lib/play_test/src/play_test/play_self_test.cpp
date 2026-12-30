#include "play_test/play_self_test.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace lpu {

using selftest::Instruction;
using selftest::Prompt;
using selftest::Status;

namespace {

// As in lego_self_test.cpp, where they are explained.
constexpr int kMinRiseMa = 15;
constexpr uint32_t kSettleMs = 500;
constexpr uint32_t kMeasureMs = 1500;
constexpr uint32_t kNoCurrentMs = 5000;
constexpr uint32_t kMaxStopMs = 1500;

}  // namespace

Status HubStep::begin(Prompt& prompt, uint32_t nowMs) {
  bench_.trainHeld = false;
  const Status status = poll(prompt, nowMs);
  if (status == Status::Running) prompt.showInstruction(Instruction::SwitchOnDevices, 1);
  return status;
}

Status HubStep::poll(Prompt&, uint32_t) {
  const Device* hub = bench_.hub();
  if (!hub) {
    setDetail("no train is paired, search for it first");
    return Status::Fail;
  }
  if (!hub->connected()) {
    setDetail("hub missing");
    return Status::Running;
  }
  setDetail("hub \"%s\"", hub->name());
  return Status::Pass;
}

void WebDriveStep::enter(Phase phase, uint32_t nowMs) {
  phase_ = phase;
  phaseMs_ = nowMs;
  sum_ = samples_ = 0;
}

Status WebDriveStep::begin(Prompt& prompt, uint32_t nowMs) {
  motorId_[0] = '\0';
  started_ = false;
  runningMa_ = 0;
  Device* motor = bench_.motor();
  if (!motor || !bench_.trainHeld) {
    setDetail(motor ? "nobody holds the train" : "no motor connected");
    return Status::Fail;
  }
  motor->as<MotorCapability>()->stop();
  if (!bench_.lego.monitorCurrent(*bench_.hub(), true)) {
    setDetail("the hub does not measure the current");
    return Status::Fail;
  }
  snprintf(motorId_, sizeof(motorId_), "%s", motor->id());
  prompt.showInstruction(Instruction::MotorRuns, 0);
  enter(Phase::Idle, nowMs);
  return Status::Running;
}

Status WebDriveStep::poll(Prompt&, uint32_t nowMs) {
  const Device* device = bench_.motor();
  if (!device || strcmp(device->id(), motorId_) != 0) {
    setDetail("connection to the hub lost");
    return Status::Fail;
  }
  const bool requested = device->as<MotorCapability>()->speed() != 0;
  const int current = bench_.lego.current(*bench_.hub());
  const uint32_t elapsedMs = nowMs - phaseMs_;
  if (elapsedMs >= kSettleMs && current >= 0) {
    sum_ += current;
    ++samples_;
  }
  const bool measured = elapsedMs >= kMeasureMs && samples_ > 0;

  switch (phase_) {
    case Phase::Idle:
      if (!measured) {
        if (elapsedMs < kNoCurrentMs) return Status::Running;
        setDetail("no values of the current");
        return Status::Fail;
      }
      idleMa_ = average();
      play_.enableOnly(motorId_);  // nobody holds the other trains
      // Read by scripts/play_check.py; keep the format in step.
      LOG_I("selftest", "READY %s", id());
      setDetail("no editor started the motor");
      enter(Phase::Waiting, nowMs);
      return Status::Running;

    case Phase::Waiting:
      if (requested) {
        enter(Phase::Running, nowMs);
      } else if (stored_ && !started_) {
        const auto result = play_.startProgram(stored_);
        if (result == ProgramShelf::StartResult::Missing) return Status::Running;  // not yet
        started_ = true;
        if (result != ProgramShelf::StartResult::Started) {
          setDetail("the stored program was not accepted");
          return Status::Fail;
        }
        setDetail("the stored program did not start the motor");
      }
      return Status::Running;

    case Phase::Running:
      if (requested) {
        runningMa_ = average();
        setDetail("the editor did not stop the motor");
        return Status::Running;
      }
      if (!measured || runningMa_ < idleMa_ + kMinRiseMa) {
        setDetail("current off %d, on %d mA after %u ms: motor did not run", idleMa_, runningMa_,
                  static_cast<unsigned>(elapsedMs));
        return Status::Fail;
      }
      enter(Phase::Stopping, nowMs);
      return Status::Running;

    case Phase::Stopping:
      if (current >= 0 && current < idleMa_ + kMinRiseMa && bench_.lego.motorsStopped()) {
        setDetail("off %d, on %d mA, stopped in %u ms", idleMa_, runningMa_,
                  static_cast<unsigned>(elapsedMs));
        return Status::Pass;
      }
      if (elapsedMs < kMaxStopMs) return Status::Running;
      setDetail("off %d, on %d, still %d mA after %u ms", idleMa_, runningMa_, current,
                static_cast<unsigned>(elapsedMs));
      return Status::Fail;
  }
  return Status::Fail;
}

void WebDriveStep::end() {
  play_.setEnabled(false);
  // Whatever happened: nothing may keep running.
  const Device* device = bench_.registry.find(motorId_);
  if (device && device->has(CapabilityType::Motor)) device->as<MotorCapability>()->stop();
}

Status ButtonProgramStep::begin(Prompt& prompt, uint32_t nowMs) {
  asked_ = false;
  const Device* remote = bench_.remote();
  if (!remote || !remote->connected()) {
    setDetail("no remote control connected");
    return Status::Skip;
  }
  return WebDriveStep::begin(prompt, nowMs);
}

Status ButtonProgramStep::poll(Prompt& prompt, uint32_t nowMs) {
  // Before the program has arrived, the button would do nothing.
  if (!asked_ && play_.runningProgram()) {
    asked_ = true;
    prompt.showInstruction(Instruction::PressKeyTimes,
                           selftest::keyTimes(static_cast<int>(RemoteKey::APlus), 1));
  }
  return WebDriveStep::poll(prompt, nowMs);
}

Status SceneStep::begin(Prompt&, uint32_t nowMs) {
  stage_.show(Scene::Board);
  shownMs_ = nowMs;
  tapped_ = false;
  setDetail("nobody tapped the picture");
  return Status::Running;
}

Status SceneStep::poll(Prompt&, uint32_t nowMs) {
  if (stage_.tapped() && !tapped_) {
    tapped_ = true;
    tappedMs_ = nowMs;
    setDetail("the animation did not end");
  }
  if (stage_.scene() != Scene::None) return Status::Running;
  if (!tapped_) {
    setDetail("the picture disappeared before the tap");
    return Status::Fail;
  }
  setDetail("tapped after %u ms, animation %u ms", static_cast<unsigned>(tappedMs_ - shownMs_),
            static_cast<unsigned>(nowMs - tappedMs_));
  return Status::Pass;
}

}  // namespace lpu
