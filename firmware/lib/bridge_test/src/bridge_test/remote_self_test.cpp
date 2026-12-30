#include "bridge_test/remote_self_test.h"

#include <cstdio>
#include <cstring>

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
// Measured in WP-12: 87 mA at 30 %, 116 mA at 80 %.
constexpr int kMinLimitDifferenceMa = 8;

}  // namespace

// --- RemoteDriveStep --------------------------------------------------------------------

void RemoteDriveStep::enter(Phase phase, uint32_t nowMs) {
  phase_ = phase;
  phaseMs_ = nowMs;
  sum_ = samples_ = 0;
}

// Button and number of presses, from the side and the step size that are set.
bool RemoteDriveStep::findSide() {
  const Device* remote = bench_.remote();
  const Device* motor = bench_.motor();
  const RemoteAssignment* assignment = remote ? bridge_.assignmentOf(remote->id()) : nullptr;
  if (!assignment || !motor) return false;
  int side = 0;
  while (side < RemoteAssignment::kSides && strcmp(assignment->targets[side], motor->id()) != 0) {
    ++side;
  }
  if (side == RemoteAssignment::kSides) return false;

  const int step = assignment->stepPercent;
  needed_ = (kSpeed + step - 1) / step;
  startSpeed_ = 0;
  switch (kind_) {
    case Kind::Faster:
      key_ = side ? RemoteKey::BPlus : RemoteKey::APlus;
      break;
    case Kind::Slower:
      startSpeed_ = kSpeed;
      key_ = side ? RemoteKey::BMinus : RemoteKey::AMinus;
      break;
    case Kind::Reverse:
      key_ = side ? RemoteKey::BMinus : RemoteKey::AMinus;
      break;
    case Kind::Stop:
      startSpeed_ = -kSpeed;
      key_ = side ? RemoteKey::BStop : RemoteKey::AStop;
      needed_ = 1;
      break;
    case Kind::Green:
      startSpeed_ = kSpeed;
      key_ = RemoteKey::Green;
      needed_ = 1;
      break;
    case Kind::Limit:
      key_ = side ? RemoteKey::BPlus : RemoteKey::APlus;
      needed_ = (kLimit + step - 1) / step + 2;  // twice more than possible
      break;
  }
  const int limit = kind_ == Kind::Limit ? kLimit : MotorCapability::kMaxSpeed;
  expected_ = startSpeed_;
  for (int i = 0; i < needed_; ++i) {
    expected_ = mustStand() && kind_ != Kind::Slower
                    ? 0
                    : nextStep(expected_, step,
                               key_ == RemoteKey::APlus || key_ == RemoteKey::BPlus, -limit, limit);
  }
  return true;
}

Status RemoteDriveStep::begin(Prompt& prompt, uint32_t nowMs) {
  motorId_[0] = '\0';
  attempts_ = 0;
  Device* motor = bench_.motor();
  const Device* remote = bench_.remote();
  if (!motor || !remote || !remote->connected()) {
    setDetail("%s not connected", motor ? "remote control" : "motor");
    return Status::Fail;
  }
  if (!bench_.trainHeld) {
    setDetail("nobody holds the train");
    return Status::Fail;
  }
  if (!findSide()) {
    setDetail("the remote control does not operate the motor, see its settings");
    return Status::Fail;
  }
  if (kind_ == Kind::Green && !bridge_.assignmentOf(remote->id())->greenStops) {
    setDetail("switched off in the settings");
    return Status::Skip;
  }
  if (!bench_.lego.monitorCurrent(*bench_.hub(), true)) {
    setDetail("the hub does not measure the current");
    return Status::Fail;
  }
  snprintf(motorId_, sizeof(motorId_), "%s", motor->id());
  formerLimit_ = motor->as<MotorCapability>()->maxSpeed();
  motor->as<MotorCapability>()->setMaxSpeed(kind_ == Kind::Limit ? kLimit
                                                                 : MotorCapability::kMaxSpeed);
  return startAgain(prompt, nowMs);
}

Status RemoteDriveStep::startAgain(Prompt& prompt, uint32_t nowMs) {
  bridge_.setEnabled(false);  // until the motor is ready for the buttons
  if (++attempts_ > kMaxAttempts) {
    setDetail("wrong button or too often, %d times", kMaxAttempts);
    return Status::Fail;
  }
  bench_.motor()->as<MotorCapability>()->stop();
  prompt.showInstruction(Instruction::MotorRuns, 0);
  enter(Phase::Idle, nowMs);
  return Status::Running;
}

bool RemoteDriveStep::presses(int& wanted) const {
  wanted = bench_.presses[static_cast<int>(key_)];
  for (int key = 0; key < kRemoteKeyCount; ++key) {
    if (key != static_cast<int>(key_) && bench_.presses[key] > 0) return false;
  }
  return true;
}

Status RemoteDriveStep::poll(Prompt& prompt, uint32_t nowMs) {
  const Device* device = bench_.motor();
  const Device* remote = bench_.remote();
  // Another motor must not be started: only the tested one is stopped at the end.
  if (!device || strcmp(device->id(), motorId_) != 0 || !remote || !remote->connected()) {
    setDetail("connection lost");
    return Status::Fail;
  }
  MotorCapability& motor = *device->as<MotorCapability>();
  const int current = bench_.lego.current(*bench_.hub());
  const uint32_t elapsedMs = nowMs - phaseMs_;
  if (elapsedMs >= kSettleMs && current >= 0) {
    sum_ += current;
    ++samples_;
  }
  const bool measured = elapsedMs >= kMeasureMs && samples_ > 0;
  int count = 0;
  const bool rightKey = presses(count);
  if (phase_ >= Phase::Pressing && (!rightKey || count > needed_)) {
    return startAgain(prompt, nowMs);
  }

  switch (phase_) {
    case Phase::Idle:
      if (!measured) {
        if (elapsedMs < kNoCurrentMs) return Status::Running;
        setDetail("no values of the current");
        return Status::Fail;
      }
      idleMa_ = average();
      runningMa_ = idleMa_;
      motor.setSpeed(startSpeed_);
      enter(Phase::Starting, nowMs);
      return Status::Running;

    case Phase::Starting:
      if (startSpeed_ != 0) {
        if (!measured) return Status::Running;
        runningMa_ = average();
        if (runningMa_ < idleMa_ + kMinRiseMa) {
          setDetail("current off %d, on %d mA: motor does not run", idleMa_, runningMa_);
          return Status::Fail;
        }
      }
      bench_.resetKeys();
      bridge_.setEnabled(true);
      shown_ = needed_;
      prompt.showInstruction(Instruction::PressKeyTimes,
                             selftest::keyTimes(static_cast<int>(key_), shown_));
      setDetail("%s was not pressed", remoteKeyName(key_));
      enter(Phase::Pressing, nowMs);
      return Status::Running;

    case Phase::Pressing:
      if (needed_ - count == shown_) return Status::Running;
      shown_ = needed_ - count;
      if (shown_ > 0) {
        prompt.showInstruction(Instruction::PressKeyTimes,
                               selftest::keyTimes(static_cast<int>(key_), shown_));
        setDetail("%s pressed only %d times", remoteKeyName(key_), count);
        return Status::Running;
      }
      if (motor.speed() != expected_) {
        setDetail("speed %d %% after %d x %s, expected %d %%", motor.speed(), count,
                  remoteKeyName(key_), expected_);
        return Status::Fail;
      }
      prompt.clear();
      enter(mustStand() ? Phase::Stopping : Phase::Running, nowMs);
      return Status::Running;

    case Phase::Running:
      if (!measured) return Status::Running;
      runningMa_ = average();
      if (runningMa_ < idleMa_ + kMinRiseMa) {
        setDetail("current off %d, at %d %% %d mA: motor does not run", idleMa_, expected_,
                  runningMa_);
        return Status::Fail;
      }
      if (kind_ != Kind::Limit) {
        setDetail("%d x %s: %d %%, current off %d, on %d mA", count, remoteKeyName(key_), expected_,
                  idleMa_, runningMa_);
        return Status::Pass;
      }
      // The same motor without the limit, to see that it was the limit that held it back.
      motor.setMaxSpeed(MotorCapability::kMaxSpeed);
      motor.setSpeed(kWithoutLimit);
      enter(Phase::WithoutLimit, nowMs);
      return Status::Running;

    case Phase::WithoutLimit:
      if (!measured) return Status::Running;
      setDetail("%d x %s: %d %% %d mA, without limit %d %% %d mA", count, remoteKeyName(key_),
                expected_, runningMa_, kWithoutLimit, average());
      return average() >= runningMa_ + kMinLimitDifferenceMa ? Status::Pass : Status::Fail;

    case Phase::Stopping:
      if (current >= 0 && current < idleMa_ + kMinRiseMa && bench_.lego.motorsStopped()) {
        setDetail("%d x %s: off %d, on %d mA, stopped in %u ms", count, remoteKeyName(key_),
                  idleMa_, runningMa_, static_cast<unsigned>(elapsedMs));
        return Status::Pass;
      }
      if (elapsedMs < kMaxStopMs) return Status::Running;
      setDetail("off %d, on %d, still %d mA after %u ms", idleMa_, runningMa_, current,
                static_cast<unsigned>(elapsedMs));
      return Status::Fail;
  }
  return Status::Fail;
}

void RemoteDriveStep::end() {
  bridge_.setEnabled(false);
  // Whatever happened: nothing may keep running, and the settings are as before.
  const Device* device = bench_.registry.find(motorId_);
  auto* motor = device ? device->as<MotorCapability>() : nullptr;
  if (!motor) return;
  motor->stop();
  motor->setMaxSpeed(formerLimit_);
}

// --- Questions and restart --------------------------------------------------------------

Status SameColorStep::begin(Prompt& prompt, uint32_t nowMs) {
  bridge_.setEnabled(true);  // sets the colors
  return QuestionStep::begin(prompt, nowMs);
}

Status ReturnStep::begin(Prompt& prompt, uint32_t nowMs) {
  startMs_ = nowMs;
  hubMs_ = remoteMs_ = 0;
  shown_ = 0;
  asked_ = false;
  bool hub = false;
  bool remote = false;
  for (size_t i = 0; i < pairings_.config().count(); ++i) {
    (pairings_.config().at(i).kind == DeviceKind::Hub ? hub : remote) = true;
  }
  if (!hub || !remote) {
    setDetail("no %s remembered", hub ? "remote control" : "hub");
    return Status::Fail;
  }
  return poll(prompt, nowMs);
}

Status ReturnStep::poll(Prompt& prompt, uint32_t nowMs) {
  const Device* remote = bench_.remote();
  // Both at the same time: one that has disappeared again does not count.
  const auto note = [nowMs](uint32_t& sinceMs, bool connected) {
    if (!connected) {
      sinceMs = 0;
    } else if (!sinceMs) {
      sinceMs = nowMs;
    }
  };
  note(hubMs_, bench_.motor() != nullptr);
  note(remoteMs_, remote && remote->connected());
  if (hubMs_ && remoteMs_) {
    setDetail("hub %u s, remote control %u s after the start%s",
              static_cast<unsigned>(hubMs_ / 1000), static_cast<unsigned>(remoteMs_ / 1000),
              asked_ ? ", green button asked for" : "");
    return Status::Pass;
  }
  setDetail("%s%s%s not back", hubMs_ ? "" : "hub", hubMs_ || remoteMs_ ? "" : " and ",
            remoteMs_ ? "" : "remote control");
  const int missing = (hubMs_ ? 0 : 1) + (remoteMs_ ? 0 : 2);
  if (nowMs - startMs_ >= kAskMs && missing != shown_) {
    shown_ = missing;
    asked_ = true;
    prompt.showInstruction(Instruction::SwitchOnDevices, missing);
  }
  return Status::Running;
}

Status RememberedStep::begin(Prompt&, uint32_t) {
  const Device* motor = bench_.motor();
  const Device* remote = bench_.remote();
  const PairedDevice* hub = motor ? pairings_.find(*motor->parent()) : nullptr;
  const RemoteAssignment* assignment = remote ? bridge_.assignmentOf(remote->id()) : nullptr;
  if (!hub || !assignment || !remote->connected()) {
    setDetail("%s not remembered or not connected", hub ? "remote control" : "hub");
    return Status::Fail;
  }
  // Names, assignment and top speeds, all of them, against what they were before the restart.
  char before[Pairings::kFingerprintSize] = "";
  char after[Pairings::kFingerprintSize];
  pairings_.fingerprint(after);
  if (!store_.getString(kBeforeRestartKey, before, sizeof(before)) || strcmp(before, after) != 0) {
    setDetail(before[0] ? "settings differ from those before the restart"
                        : "settings before the restart unknown, use \"restart\"");
    return Status::Fail;
  }
  const int limit = pairings_.config().motorLimit(motor->id());
  const bool assigned = strcmp(assignment->targets[0], motor->id()) == 0 ||
                        strcmp(assignment->targets[1], motor->id()) == 0;
  const int applied = motor->as<MotorCapability>()->maxSpeed();
  setDetail("%s, %s, top speed %d of %d %%", hub->role,
            assigned ? "operated by the remote control" : "NOT operated by the remote control",
            applied, limit);
  return assigned && applied == limit ? Status::Pass : Status::Fail;
}

}  // namespace lpu
