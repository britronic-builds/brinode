// Hardware checklist of WP-12 as steps of the self-test: finds and connects the train and
// the remote control, and judges motor, buttons and reconnection by what the devices
// report. A person switches things on, holds the train and presses buttons.
#pragma once

#include "devices/device_registry.h"
#include "devices/remote_key.h"
#include "lego/lego_adapter.h"
#include "selftest/self_test.h"

namespace lpu {

// What the steps share. Listens to the buttons of the remote control.
class LegoTestBench : public DeviceListener {
 public:
  LegoTestBench(LegoAdapter& lego, DeviceRegistry& registry) : lego(lego), registry(registry) {
    registry.addListener(*this);
  }

  Device* hub() const;     // connected or lost; one with a motor is preferred
  Device* remote() const;  // connected or lost; a connected one is preferred
  Device* motor() const;   // of hub(), nullptr if it is not connected
  void onDeviceEvent(const DeviceEvent& event) override;
  void resetKeys() {
    pressedKey = releasedKey = -1;
    for (int& count : presses) count = 0;
  }

  LegoAdapter& lego;
  DeviceRegistry& registry;
  bool trainHeld = false;
  int pressedKey = -1;  // last events of the remote control
  int releasedKey = -1;
  int presses[kRemoteKeyCount] = {};  // since resetKeys()
};

// Waits until a train hub and a remote control are connected; connects the first ones found.
class ConnectStep : public selftest::Step {
 public:
  ConnectStep(const char* id, LegoTestBench& bench, uint32_t timeoutMs)
      : Step(id, timeoutMs), bench_(bench) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override { bench_.lego.stopScan(); }
  bool needsPerson() const override { return true; }

 private:
  LegoTestBench& bench_;
  int shown_ = 0;
};

// The hub reports its motor shortly after the connection.
class MotorFoundStep : public selftest::Step {
 public:
  MotorFoundStep(const char* id, LegoTestBench& bench) : Step(id, 8000), bench_(bench) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;

 private:
  LegoTestBench& bench_;
};

// No motor step runs unless this one was answered with yes in the same run.
class HoldTrainStep : public selftest::QuestionStep {
 public:
  HoldTrainStep(const char* id, LegoTestBench& bench, uint32_t timeoutMs)
      : QuestionStep(id, selftest::Question::HoldTrain, timeoutMs), bench_(bench) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;

 private:
  LegoTestBench& bench_;
};

// Runs the motor and measures: the current has to rise, and to fall again after the stop.
class MotorStep : public selftest::Step {
 public:
  enum class Kind : uint8_t {
    Stop,           // stopped like with the button of the screen
    EmergencyStop,  // stopped with DeviceRegistry::stopAll()
    Tempo,          // changes the speed while running, then stops
    Update,         // waits for the start of a firmware update, which has to stop it
  };
  static constexpr uint32_t kUpdateTimeoutMs = 120000;

  MotorStep(const char* id, LegoTestBench& bench, Kind kind, int speed)
      : Step(id, kind == Kind::Update ? kUpdateTimeoutMs : 15000),
        bench_(bench),
        kind_(kind),
        speed_(speed) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override;
  bool needsPerson() const override { return true; }

 private:
  enum class Phase : uint8_t { Idle, Running, Faster, WaitForUpdate, Stopping };

  void enter(Phase phase, uint32_t nowMs);
  // Average since the phase was entered, without the time the motor needs to settle.
  int average() const { return samples_ ? sum_ / samples_ : -1; }

  LegoTestBench& bench_;
  Kind kind_;
  int speed_;
  Phase phase_ = Phase::Idle;
  uint32_t phaseMs_ = 0;
  int sum_ = 0;
  int samples_ = 0;
  int idleMa_ = 0;
  int runningMa_ = 0;
  int fasterMa_ = 0;
  char motorId_[Device::kIdSize] = "";  // empty if nothing was changed yet
  int formerLimit_ = 0;                 // top speed to restore
};

// Sets both lights and asks whether they shine.
class LightsStep : public selftest::QuestionStep {
 public:
  LightsStep(const char* id, LegoTestBench& bench, uint32_t timeoutMs)
      : QuestionStep(id, selftest::Question::LightsOk, timeoutMs), bench_(bench) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;

 private:
  LegoTestBench& bench_;
};

// The person presses and releases the button that is shown.
class KeyStep : public selftest::Step {
 public:
  static constexpr int kMaxWrongKeys = 3;

  KeyStep(const char* id, LegoTestBench& bench, RemoteKey key, uint32_t timeoutMs)
      : Step(id, timeoutMs), bench_(bench), key_(key) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  bool needsPerson() const override { return true; }

 private:
  LegoTestBench& bench_;
  RemoteKey key_;
  int wrongKeys_ = 0;
  bool pressed_ = false;
};

// Switches the hub off: it has to be shown as lost, together with its motor.
class SwitchOffStep : public selftest::Step {
 public:
  SwitchOffStep(const char* id, LegoTestBench& bench) : Step(id, 15000), bench_(bench) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  bool needsPerson() const override { return true; }  // to switch it on again

 private:
  LegoTestBench& bench_;
  uint32_t startMs_ = 0;
};

// The person switches it on again, everything else happens by itself.
class ReconnectStep : public selftest::Step {
 public:
  ReconnectStep(const char* id, LegoTestBench& bench, uint32_t timeoutMs)
      : Step(id, timeoutMs), bench_(bench) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  bool needsPerson() const override { return true; }

 private:
  LegoTestBench& bench_;
  uint32_t startMs_ = 0;
  bool asked_ = false;
};

}  // namespace lpu
