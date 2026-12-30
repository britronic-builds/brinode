// Building blocks of the sounds: everything is calculated while it plays, there are no recordings.
// The speaker of the M5Stack is tiny and reproduces hardly anything below 400 Hz, therefore deep
// sounds are made of their harmonics.
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {
namespace synth {

constexpr int kSampleRate = 16000;
constexpr float kSampleTime = 1.0f / kSampleRate;

// `phase` in turns; any value that is not negative.
float sine(float phase);

class Oscillator {
 public:
  float next(float hertz) {
    phase_ += hertz * kSampleTime;
    if (phase_ >= 1.0f) phase_ -= static_cast<float>(static_cast<int>(phase_));
    return sine(phase_);
  }
  void reset() { phase_ = 0.0f; }

 private:
  float phase_ = 0.0f;
};

// White noise, always the same sequence, so that tests can be repeated.
class Noise {
 public:
  float next() {  // -1..1
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return static_cast<float>(static_cast<int32_t>(state_)) * (1.0f / 2147483648.0f);
  }

 private:
  uint32_t state_ = 0x1D872B41u;
};

// Resonance: lets a narrow band pass, amplification 1 at its centre.
class Resonator {
 public:
  void tune(float hertz, float bandwidth);
  float next(float input) {
    const float low = low_ + f_ * band_;
    const float high = input - low - damping_ * band_;
    band_ += f_ * high;
    low_ = low;
    return band_ * damping_;
  }

 private:
  float f_ = 0.1f;
  float damping_ = 0.1f;
  float low_ = 0.0f;
  float band_ = 0.0f;
};

// Follows its target evenly, without a step that would click.
class Ramp {
 public:
  float next(float target, float perSecond) {
    const float step = perSecond * kSampleTime;
    if (value_ < target) {
      value_ = value_ + step < target ? value_ + step : target;
    } else {
      value_ = value_ - step > target ? value_ - step : target;
    }
    return value_;
  }
  float value() const { return value_; }
  void jumpTo(float value) { value_ = value; }

 private:
  float value_ = 0.0f;
};

int16_t toSample(float value);  // cuts off gently beyond -1..1

}  // namespace synth
}  // namespace lpu
