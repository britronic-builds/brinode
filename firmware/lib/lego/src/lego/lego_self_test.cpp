#include "lego/lego_self_test.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace lpu {

using selftest::Instruction;
using selftest::Prompt;
using selftest::Status;

namespace {

// Measured with the train of the project owner: 35 mA with the motor off, 100 to 127 mA at
// 50 %. The limit is the one the library used successfully in WP-02, with some reserve.
constexpr int kMinRiseMa = 15;
constexpr uint32_t kSettleMs = 500;    // until the current follows the motor
constexpr uint32_t kMeasureMs = 1500;  // of a phase, including the settling
constexpr uint32_t kNoCurrentMs = 5000;
// Generous: the hub reports the current about ten times a second. The brake acts at once.
constexpr uint32_t kMaxStopMs = 1500;
constexpr int kSlowPercent = 30;
constexpr int kFastPercent = 80;
// The hub needs a moment to switch off; pressing the button before that has no effect.
constexpr uint32_t kPowerDownMs = 4000;

bool isType(const Device& device, const char* type) { return strcmp(device.typeName(), type) == 0; }

}  // namespace

// --- LegoTestBench ----------------------------------------------------------------------

Device* LegoTestBench::hub() const {
  Device* first = nullptr;
  for (size_t i = 0; Device* device = registry.at(i); ++i) {
    if (device->has(CapabilityType::Motor) && device->parent() &&
        isType(*device->parent(), kHubType)) {
      return device->parent();
    }
    if (!first && isType(*device, kHubType)) first = device;
  }
  return first;
}

Device* LegoTestBench::remote() const {
  Device* lost = nullptr;
  for (size_t i = 0; Device* device = registry.at(i); ++i) {
    if (!isType(*device, kRemoteType)) continue;
    if (device->connected()) return device;
    if (!lost) lost = device;
  }
  return lost;
}

Device* LegoTestBench::motor() const {
  const Device* parent = hub();
  for (size_t i = 0; Device* device = registry.at(i); ++i) {
    if (parent && device->parent() == parent && device->has(CapabilityType::Motor) &&
        device->connected()) {
      return device;
    }
  }
  return nullptr;
}

void LegoTestBench::onDeviceEvent(const DeviceEvent& event) {
  if (event.device != remote()) return;  // a hub or another remote control
  if (event.type == DeviceEvent::Type::ButtonPressed) {
    pressedKey = event.value;
    releasedKey = -1;  // a short tap may be over before the step looks again
    if (event.value >= 0 && event.value < kRemoteKeyCount) ++presses[event.value];
  }
  if (event.type == DeviceEvent::Type::ButtonReleased) releasedKey = event.value;
}

// --- Connection -------------------------------------------------------------------------

Status ConnectStep::begin(Prompt& prompt, uint32_t nowMs) {
  bench_.trainHeld = false;
  shown_ = 0;
  if (!bench_.lego.scanning() && !bench_.lego.startScan()) {
    setDetail("Bluetooth does not work");
    return Status::Fail;
  }
  return poll(prompt, nowMs);
}

Status ConnectStep::poll(Prompt& prompt, uint32_t) {
  const Device* hub = bench_.hub();
  const Device* remote = bench_.remote();
  const bool hubMissing = !hub || !hub->connected();
  const bool remoteMissing = !remote || !remote->connected();
  if (!hubMissing && !remoteMissing) {
    setDetail("hub \"%s\", remote control \"%s\"", hub->name(), remote->name());
    return Status::Pass;
  }
  setDetail("%s%s%s missing", hubMissing ? "hub" : "", hubMissing && remoteMissing ? " and " : "",
            remoteMissing ? "remote control" : "");
  const int missing = (hubMissing ? 1 : 0) + (remoteMissing ? 2 : 0);
  if (missing != shown_) {
    shown_ = missing;
    prompt.showInstruction(Instruction::SwitchOnDevices, missing);
  }

  LegoAdapter& lego = bench_.lego;
  bool connecting = false;
  bool failed = false;
  for (size_t i = 0; i < lego.foundCount(); ++i) {
    const FoundDevice& found = lego.found(i);
    connecting = connecting || found.state == FoundDevice::State::Connecting;
    failed = failed || found.state == FoundDevice::State::Failed;
  }
  for (size_t i = 0; i < lego.foundCount() && !connecting; ++i) {
    const FoundDevice& found = lego.found(i);
    const bool wanted = (found.kind == FoundDevice::Kind::Hub && hubMissing) ||
                        (found.kind == FoundDevice::Kind::Remote && remoteMissing);
    if (wanted && found.state == FoundDevice::State::Found) connecting = lego.connect(i);
  }
  // A new scan reports a device again whose connection has failed.
  if (!connecting && (failed || !lego.scanning())) lego.startScan();
  return Status::Running;
}

Status MotorFoundStep::begin(Prompt& prompt, uint32_t nowMs) {
  const Device* hub = bench_.hub();
  if (!hub || !hub->connected()) {
    setDetail("hub not connected");
    return Status::Fail;
  }
  return poll(prompt, nowMs);
}

Status MotorFoundStep::poll(Prompt&, uint32_t) {
  const Device* motor = bench_.motor();
  if (!motor) {
    setDetail("no motor, is it plugged in?");
    return Status::Running;
  }
  setDetail("socket %s, battery of the hub %d %%", motor->name(),
            bench_.hub()->as<BatteryCapability>()->level());
  return Status::Pass;
}

// --- Motor ------------------------------------------------------------------------------

Status HoldTrainStep::begin(Prompt& prompt, uint32_t nowMs) {
  bench_.trainHeld = false;
  if (!bench_.motor()) {
    setDetail("no motor connected");
    return Status::Fail;
  }
  return QuestionStep::begin(prompt, nowMs);
}

Status HoldTrainStep::poll(Prompt& prompt, uint32_t nowMs) {
  const Status status = QuestionStep::poll(prompt, nowMs);
  if (status == Status::Pass) bench_.trainHeld = true;
  return status;
}

void MotorStep::enter(Phase phase, uint32_t nowMs) {
  phase_ = phase;
  phaseMs_ = nowMs;
  sum_ = samples_ = 0;
}

Status MotorStep::begin(Prompt& prompt, uint32_t nowMs) {
  motorId_[0] = '\0';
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
  // The speeds of this test must not be cut off by the settings.
  snprintf(motorId_, sizeof(motorId_), "%s", motor->id());
  formerLimit_ = motor->as<MotorCapability>()->maxSpeed();
  motor->as<MotorCapability>()->setMaxSpeed(MotorCapability::kMaxSpeed);
  prompt.showInstruction(Instruction::MotorRuns, 0);
  enter(Phase::Idle, nowMs);
  return Status::Running;
}

Status MotorStep::poll(Prompt&, uint32_t nowMs) {
  Device* device = bench_.motor();
  if (!device || strcmp(device->id(), motorId_) != 0) {  // never start another one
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

  switch (phase_) {
    case Phase::Idle:
      if (!measured) {
        if (elapsedMs < kNoCurrentMs) return Status::Running;
        setDetail("no values of the current");
        return Status::Fail;
      }
      idleMa_ = average();
      motor.setSpeed(kind_ == Kind::Tempo ? kSlowPercent : speed_);
      enter(Phase::Running, nowMs);
      return Status::Running;

    case Phase::Running:
    case Phase::Faster:
      if (!measured) return Status::Running;
      (phase_ == Phase::Running ? runningMa_ : fasterMa_) = average();
      if (average() < idleMa_ + kMinRiseMa) {
        setDetail("current off %d, on %d mA: motor does not run", idleMa_, average());
        return Status::Fail;
      }
      if (kind_ == Kind::Tempo && phase_ == Phase::Running) {
        motor.setSpeed(kFastPercent);
        enter(Phase::Faster, nowMs);
        return Status::Running;
      }
      if (kind_ == Kind::Update) {
        // Read by scripts/network_check.py; keep the format in step.
        LOG_I("selftest", "READY %s", id());
        setDetail("no update was started");
        enter(Phase::WaitForUpdate, nowMs);
        return Status::Running;
      }
      if (kind_ == Kind::EmergencyStop) {
        bench_.registry.stopAll();
      } else {
        motor.stop();
      }
      enter(Phase::Stopping, nowMs);
      return Status::Running;

    case Phase::WaitForUpdate:
      if (motor.speed() == 0) enter(Phase::Stopping, nowMs);
      return Status::Running;

    case Phase::Stopping:
      if (current >= 0 && current < idleMa_ + kMinRiseMa && bench_.lego.motorsStopped()) {
        if (kind_ == Kind::Tempo) {
          setDetail("off %d, %d %% %d mA, %d %% %d mA, stopped in %u ms", idleMa_, kSlowPercent,
                    runningMa_, kFastPercent, fasterMa_, static_cast<unsigned>(elapsedMs));
        } else {
          setDetail("off %d, on %d mA, stopped in %u ms", idleMa_, runningMa_,
                    static_cast<unsigned>(elapsedMs));
        }
        return Status::Pass;
      }
      if (elapsedMs < kMaxStopMs) return Status::Running;
      setDetail("off %d, on %d, still %d mA after %u ms", idleMa_, runningMa_, current,
                static_cast<unsigned>(elapsedMs));
      return Status::Fail;
  }
  return Status::Fail;
}

void MotorStep::end() {
  // Whatever happened: nothing may keep running.
  const Device* device = bench_.registry.find(motorId_);
  if (!device || !device->has(CapabilityType::Motor)) return;
  auto* motor = device->as<MotorCapability>();
  motor->stop();
  motor->setMaxSpeed(formerLimit_);
}

// --- Lights and buttons -----------------------------------------------------------------

Status LightsStep::begin(Prompt& prompt, uint32_t nowMs) {
  Device* hub = bench_.hub();
  Device* remote = bench_.remote();
  if (!hub || !hub->connected() || !remote || !remote->connected()) {
    setDetail("hub or remote control not connected");
    return Status::Fail;
  }
  hub->as<RgbCapability>()->setColor(Color::Green);
  remote->as<RgbCapability>()->setColor(Color::Red);
  return QuestionStep::begin(prompt, nowMs);
}

Status KeyStep::begin(Prompt& prompt, uint32_t) {
  const Device* remote = bench_.remote();
  if (!remote || !remote->connected()) {
    setDetail("remote control not connected");
    return Status::Fail;
  }
  wrongKeys_ = 0;
  pressed_ = false;
  bench_.resetKeys();
  prompt.showInstruction(Instruction::PressKey, static_cast<int>(key_));
  return Status::Running;
}

Status KeyStep::poll(Prompt&, uint32_t) {
  const int expected = static_cast<int>(key_);
  const int pressed = bench_.pressedKey;
  bench_.pressedKey = -1;
  if (pressed == expected) {
    pressed_ = true;
    setDetail("%s pressed, but not released", remoteKeyName(key_));
  } else if (pressed >= 0) {
    setDetail("%s reported instead of %s", remoteKeyName(static_cast<RemoteKey>(pressed)),
              remoteKeyName(key_));
    if (++wrongKeys_ >= kMaxWrongKeys) return Status::Fail;
  }
  if (!pressed_ || bench_.releasedKey != expected) return Status::Running;
  setDetail("%s pressed and released", remoteKeyName(key_));
  return Status::Pass;
}

// --- Switching off ----------------------------------------------------------------------

Status SwitchOffStep::begin(Prompt&, uint32_t nowMs) {
  Device* hub = bench_.hub();
  startMs_ = nowMs;
  if (!hub || !hub->connected() || !bench_.lego.switchOff(*hub)) {
    setDetail("hub not connected");
    return Status::Fail;
  }
  setDetail("still connected");
  return Status::Running;
}

Status SwitchOffStep::poll(Prompt&, uint32_t nowMs) {
  const Device* hub = bench_.hub();
  if (!hub) {
    setDetail("hub is no longer listed");
    return Status::Fail;
  }
  if (hub->connected() || bench_.motor()) return Status::Running;
  setDetail("shown as lost after %u ms", static_cast<unsigned>(nowMs - startMs_));
  return Status::Pass;
}

Status ReconnectStep::begin(Prompt&, uint32_t nowMs) {
  startMs_ = nowMs;
  asked_ = false;
  if (bench_.hub()) return Status::Running;
  setDetail("hub is not listed");
  return Status::Fail;
}

Status ReconnectStep::poll(Prompt& prompt, uint32_t nowMs) {
  if (!asked_ && nowMs - startMs_ >= kPowerDownMs) {
    asked_ = true;
    prompt.showInstruction(Instruction::SwitchOnHub, 0);
  }
  const Device* hub = bench_.hub();
  if (!hub || !hub->connected() || !bench_.motor()) return Status::Running;
  setDetail("back after %u s, with its motor", static_cast<unsigned>((nowMs - startMs_) / 1000));
  return Status::Pass;
}

}  // namespace lpu
