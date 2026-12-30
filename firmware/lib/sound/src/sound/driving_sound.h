// Noise of a train with a diesel or a steam engine that follows the motor: it starts up, runs and
// brakes with squealing wheels. Knows nothing about devices; whoever uses it says how fast the
// train is.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/locomotive.h"
#include "sound/synth.h"

namespace lpu {

class DrivingSound {
 public:
  // A standing train is quiet after this time.
  static constexpr float kIdleSeconds = 4.0f;

  // 0..100, as requested from the motor. The noise follows with the inertia of a train.
  void setSpeed(int percent);

  // Also while driving: one engine fades into the other.
  void setLocomotive(Locomotive locomotive);
  Locomotive locomotive() const { return locomotive_; }

  // At once, whatever is going on. Afterwards silent() until the train starts again.
  void silence();

  // There is nothing to hear and nothing will come until the speed changes.
  bool silent() const { return phase_ == Phase::Off; }

  void render(int16_t* out, size_t count);

 private:
  enum class Phase : uint8_t { Off, Driving, Idling };

  float diesel(float load);
  float steam(float load);
  float brakes();
  float rails();

  Locomotive locomotive_ = Locomotive::Diesel;
  Phase phase_ = Phase::Off;
  float target_ = 0.0f;  // 0..1
  float speed_ = 0.0f;   // of the train that one hears
  float idleSeconds_ = 0.0f;
  float brakeStrength_ = 0.0f;
  bool braking_ = false;

  synth::Noise noise_;
  synth::Ramp steamShare_;  // 0 diesel, 1 steam
  synth::Ramp power_;       // engine on or off
  synth::Ramp load_;
  synth::Ramp squeal_;
  // Diesel engine
  float stroke_ = 0.0f;
  int cylinder_ = 0;
  float knock_ = 0.0f;
  synth::Resonator body_[3];
  float turbo_ = 0.0f;
  synth::Oscillator whine_;
  // Steam engine
  float piston_ = 0.6f;  // the first puff comes soon
  int puff_ = 0;
  float steam_ = 0.0f;
  float steamLevel_ = 0.0f;
  float rod_ = 0.0f;
  synth::Resonator chimney_[2];
  synth::Resonator rodBody_;
  float leak_ = 0.0f;
  // Brakes
  synth::Oscillator wheels_[3];
  synth::Oscillator flutter_;
  float hiss_ = 0.0f;
  float hissLow_ = 0.0f;
  // Joints of the rails
  float joint_ = 0.0f;
  float clack_ = 0.0f;
  synth::Resonator rail_;
};

}  // namespace lpu
