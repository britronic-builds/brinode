// Fake device for host tests: records commands and lets tests set sensor values.
#pragma once

#include "devices/device_registry.h"

namespace lpu {

class FakeMotor : public MotorCapability {
 public:
  void applySpeed(int percent) override {
    if (percent == 0) return stop();
    value = percent;
  }
  void stop() override {
    value = 0;
    ++stops;
  }
  int speed() const override { return value; }
  int value = 0;
  int stops = 0;
};

class FakeStepper : public StepperCapability {
 public:
  void moveSteps(int32_t steps) override { pending = steps; }
  void home() override { pending = 0; }
  void stop() override { pending = 0; }
  int32_t pending = 0;
};

class FakeColorSensor : public ColorSensorCapability {
 public:
  Color color() const override { return value; }
  Color value = Color::Off;
};

class FakeSound : public SoundCapability {
 public:
  bool play(const char*, const Device*) override { return playing = true; }
  void stop() override { playing = false; }
  bool playing = false;
};

// A device that has every fake capability asked for in the constructor.
class FakeDevice : public Device {
 public:
  enum : unsigned { kMotor = 1, kStepper = 2, kColorSensor = 4 };

  explicit FakeDevice(const char* id, unsigned capabilities = 0, Device* parent = nullptr)
      : Device(id, "fake", "robot", parent) {
    if (capabilities & kMotor) addCapability(motor);
    if (capabilities & kStepper) addCapability(stepper);
    if (capabilities & kColorSensor) addCapability(sensor);
  }

  using Device::addCapability;
  bool connected() const override { return isConnected; }
  void update(uint32_t nowMs) override { lastUpdateMs = nowMs; }

  FakeMotor motor;
  FakeStepper stepper;
  FakeColorSensor sensor;
  bool isConnected = true;
  uint32_t lastUpdateMs = 0;
};

}  // namespace lpu
