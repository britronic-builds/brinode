#include "sound/driving_sound.h"

namespace lpu {

using synth::kSampleTime;

namespace {

constexpr float kSpeedUpSeconds = 2.2f;   // from standing to full speed
constexpr float kSlowDownSeconds = 1.4f;  // from full speed to standing
constexpr float kIdleHertz = 24.0f;       // ignitions per second
constexpr float kFullHertz = 78.0f;
constexpr float kSqueakyDrop = 0.12f;  // smaller changes of speed do not need the brakes
constexpr float kSlowPuffs = 1.6f;     // per second
constexpr float kFastPuffs = 9.0f;
constexpr float kPuffs[] = {1.0f, 0.7f, 0.85f, 0.7f};        // four in a turn of the wheels
constexpr float kCylinders[] = {1.0f, 0.72f, 0.88f, 0.64f};  // makes it stutter like a diesel

// Decay by a factor of 1000 within `seconds`.
constexpr float decay(float seconds) { return 1.0f - 6.9f * kSampleTime / seconds; }

}  // namespace

void DrivingSound::setSpeed(int percent) {
  if (percent < 0) percent = -percent;
  if (percent > 100) percent = 100;
  const float target = static_cast<float>(percent) * 0.01f;
  if (target == target_) return;
  target_ = target;
  if (target_ > 0.0f && phase_ == Phase::Off) {
    body_[0].tune(430.0f, 260.0f);
    body_[1].tune(910.0f, 420.0f);
    body_[2].tune(2100.0f, 1100.0f);
    chimney_[0].tune(520.0f, 500.0f);
    chimney_[1].tune(1350.0f, 1300.0f);
    rodBody_.tune(2600.0f, 350.0f);
    rail_.tune(1250.0f, 500.0f);
    hiss_ = 0.5f;  // the brakes are released
  }
  if (target_ > 0.0f) phase_ = Phase::Driving;
  braking_ = speed_ - target_ > kSqueakyDrop;
  if (braking_) brakeStrength_ = speed_ - target_;
}

void DrivingSound::silence() {
  const Locomotive locomotive = locomotive_;
  *this = DrivingSound();
  setLocomotive(locomotive);
}

void DrivingSound::setLocomotive(Locomotive locomotive) {
  locomotive_ = locomotive;
  if (silent()) steamShare_.jumpTo(locomotive == Locomotive::Steam ? 1.0f : 0.0f);
}

// Every ignition is a knock of noise that makes the body of the engine sound.
float DrivingSound::diesel(float load) {
  stroke_ += (kIdleHertz + (kFullHertz - kIdleHertz) * speed_ + 10.0f * load) * kSampleTime;
  if (stroke_ >= 1.0f) {
    stroke_ -= 1.0f;
    cylinder_ = (cylinder_ + 1) % 4;
    knock_ = kCylinders[cylinder_];
  }
  knock_ *= decay(0.055f);
  const float input = knock_ * (0.45f + 0.55f * noise_.next());
  const float sound = 1.5f * body_[0].next(input) + 1.2f * body_[1].next(input) +
                      (0.35f + 0.6f * load) * body_[2].next(input);
  turbo_ = 520.0f + 900.0f * speed_ + 180.0f * load;
  return sound * (1.5f + 0.6f * load) + 0.018f * (speed_ + load) * whine_.next(turbo_);
}

// Every stroke of a piston blows a puff of steam out of the chimney, strong while the train gets
// faster and soft while it rolls. Standing, only a little steam leaks.
float DrivingSound::steam(float load) {
  const float puffs = kSlowPuffs + (kFastPuffs - kSlowPuffs) * speed_;
  if (speed_ > 0.0f) {
    piston_ += puffs * kSampleTime;
    if (piston_ >= 1.0f) {
      piston_ -= 1.0f;
      puff_ = (puff_ + 1) % 4;
      steam_ = kPuffs[puff_];
      if (puff_ % 2 == 0) rod_ = 1.0f;
    }
  }
  // At high speed the puffs are shorter, otherwise they would become one noise.
  steam_ *= decay(0.12f + 0.9f / puffs);
  steamLevel_ += 0.012f * (steam_ - steamLevel_);  // steam does not start with a click
  rod_ *= decay(0.05f);
  const float white = noise_.next();
  const float input = steamLevel_ * white;
  leak_ += 0.4f * (white - leak_);
  const float puff =
      2.6f * chimney_[0].next(input) + 2.2f * chimney_[1].next(input) + 0.12f * input;
  return puff * (0.55f + 0.5f * load) + 0.5f * rodBody_.next(rod_ * rod_ * white) +
         0.035f * (white - leak_);
}

float DrivingSound::brakes() {
  const float strength = squeal_.next(braking_ ? brakeStrength_ : 0.0f, braking_ ? 6.0f : 9.0f);
  float sound = 0.0f;
  if (strength > 0.0f) {
    // Two wheels slightly out of tune, whose pitch sinks a little towards the end.
    const float bend = 0.93f + 0.07f * speed_ + 0.004f * flutter_.next(23.0f);
    sound = wheels_[0].next(2350.0f * bend) + 0.8f * wheels_[1].next(2392.0f * bend) +
            0.45f * wheels_[2].next(3710.0f * bend);
    sound *= strength * (0.15f + 0.06f * noise_.next());
  }
  if (hiss_ > 0.001f) {
    hiss_ *= decay(0.75f);
    const float white = noise_.next();
    hissLow_ += 0.35f * (white - hissLow_);
    sound += 0.5f * hiss_ * (white - hissLow_);
  }
  return sound;
}

// The two axles of a bogie on a joint: da-damm.
float DrivingSound::rails() {
  if (speed_ > 0.05f) {
    const float before = joint_;
    joint_ += (0.35f + 1.5f * speed_) * kSampleTime;
    if (before < 0.16f && joint_ >= 0.16f) clack_ = 1.0f;
    if (joint_ >= 1.0f) {
      joint_ -= 1.0f;
      clack_ = 0.7f;
    }
  }
  clack_ *= decay(0.06f);
  return 0.9f * rail_.next(clack_ * noise_.next());
}

void DrivingSound::render(int16_t* out, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    if (phase_ == Phase::Off) {
      out[i] = 0;
      continue;
    }
    const bool faster = speed_ < target_;
    if (faster) {
      speed_ += kSampleTime / kSpeedUpSeconds;
      if (speed_ > target_) speed_ = target_;
    } else if (speed_ > target_) {
      speed_ -= kSampleTime / kSlowDownSeconds;
      if (speed_ <= target_) {
        speed_ = target_;
        braking_ = false;
        if (target_ == 0.0f) hiss_ = 0.8f;  // the air of the brakes
      }
    }
    if (speed_ == 0.0f && target_ == 0.0f && phase_ == Phase::Driving) {
      phase_ = Phase::Idling;
      idleSeconds_ = 0.0f;
    }
    if (phase_ == Phase::Idling) idleSeconds_ += kSampleTime;
    const bool on = phase_ == Phase::Driving || idleSeconds_ < kIdleSeconds;
    const float power = power_.next(on ? 1.0f : 0.0f, on ? 3.0f : 1.2f);
    const float load = load_.next(faster ? 1.0f : 0.0f, 2.5f);
    const float share = steamShare_.next(locomotive_ == Locomotive::Steam ? 1.0f : 0.0f, 5.0f);
    float engine = 0.0f;
    if (share < 1.0f) engine += (1.0f - share) * diesel(load);
    if (share > 0.0f) engine += share * steam(load);
    out[i] = synth::toSample(power * engine + brakes() + rails());
    if (!on && power == 0.0f) silence();
  }
}

}  // namespace lpu
