// Plays one Effect at a time; a new one replaces the old one.
#pragma once

#include <cstddef>
#include <cstdint>

#include "sound/effect.h"
#include "sound/synth.h"

namespace lpu {

class EffectSound {
 public:
  void start(Effect effect);
  void stop() { *this = EffectSound(); }  // at once
  bool playing() const { return playing_; }

  // Silence once it is over.
  void render(int16_t* out, size_t count);

 private:
  float horn(float time);
  float steamWhistle(float time);
  float bell(float time);
  float whistle(float time);
  float chime(float time);
  float crates(float time, bool up);
  void strike(int count, float time, float spacing);

  bool playing_ = false;
  Effect effect_ = Effect::Horn;
  uint32_t position_ = 0;  // samples since the start
  int struck_ = 0;         // strikes so far
  float ring_ = 0.0f;      // loudness of the last strike
  synth::Oscillator partials_[8];
  synth::Noise noise_;
  synth::Resonator body_;
  float breath_ = 0.0f;
};

}  // namespace lpu
