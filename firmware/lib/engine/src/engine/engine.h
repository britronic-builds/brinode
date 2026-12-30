// What the rest of the firmware knows of the running program: it takes part in the app loop, and
// an emergency stop ends it. The interpreter comes from BriCode, see lib/play.
#pragma once

#include <cstdint>

#include "devices/device_registry.h"

namespace lpu {

class ProgramControl {
 public:
  virtual ~ProgramControl() = default;
  virtual void tickProgram(uint32_t nowMs) = 0;
  virtual void stopProgram() = 0;
  virtual bool programRunning() const = 0;
};

class Engine {
 public:
  explicit Engine(DeviceRegistry& registry) : registry_(registry) {}

  // `program` must stay valid.
  void setProgram(ProgramControl& program) { program_ = &program; }

  // Called at a fixed rate from the app loop. `nowMs` is the nominal tick time, so
  // program timing does not depend on loop jitter.
  void tick(uint32_t nowMs) {
    lastTickMs_ = nowMs;
    if (program_) program_->tickProgram(nowMs);
  }

  // Emergency stop: ends the program and halts everything that moves.
  void stopAll() {
    if (program_) program_->stopProgram();
    registry_.stopAll();
  }

  bool programRunning() const { return program_ && program_->programRunning(); }

  uint32_t lastTickMs() const { return lastTickMs_; }

 private:
  DeviceRegistry& registry_;
  ProgramControl* program_ = nullptr;
  uint32_t lastTickMs_ = 0;
};

}  // namespace lpu
