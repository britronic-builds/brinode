#include "sound/effect_sound.h"

#include <cstring>

namespace lpu {

using synth::kSampleRate;
using synth::kSampleTime;

namespace {

struct Entry {
  const char* name;
  uint32_t durationMs;
};
constexpr Entry kEffects[kEffectCount] = {
    {"horn", 1100}, {"bell", 1900},   {"whistle", 900},        {"chime", 1500},
    {"load", 1300}, {"unload", 1300}, {"steam-whistle", 1100},
};

constexpr float decay(float seconds) { return 1.0f - 6.9f * kSampleTime / seconds; }

// 1 between `rise` seconds after the start and `fall` seconds before the end.
float envelope(float time, float duration, float rise, float fall) {
  float level = 1.0f;
  if (time < rise) level = time / rise;
  if (duration - time < fall) level *= (duration - time) / fall;
  return level > 0.0f ? level : 0.0f;
}

}  // namespace

const char* effectName(Effect effect) {
  const int index = static_cast<int>(effect);
  return index < kEffectCount ? kEffects[index].name : "";
}

int findEffect(const char* name) {
  for (int i = 0; name && i < kEffectCount; ++i) {
    if (strcmp(name, kEffects[i].name) == 0) return i;
  }
  return -1;
}

uint32_t effectDurationMs(Effect effect) {
  const int index = static_cast<int>(effect);
  return index < kEffectCount ? kEffects[index].durationMs : 0;
}

void EffectSound::start(Effect effect) {
  if (static_cast<int>(effect) >= kEffectCount) return;
  *this = EffectSound();
  effect_ = effect;
  playing_ = true;
  body_.tune(330.0f, 200.0f);
}

// Strikes `count` times, `spacing` seconds apart.
void EffectSound::strike(int count, float time, float spacing) {
  if (struck_ >= count || time < static_cast<float>(struck_) * spacing) return;
  ++struck_;
  ring_ = 1.0f;
}

// Two tones, as of a compressed air horn.
float EffectSound::horn(float time) {
  const float level = envelope(time, 1.1f, 0.05f, 0.18f);
  const float bend = time < 0.12f ? 0.96f + time / 3.0f : 1.0f;
  float sound = 0.0f;
  static constexpr float kHarmonics[] = {0.6f, 1.0f, 0.75f, 0.4f};
  for (int i = 0; i < 4; ++i) {
    const float harmonic = static_cast<float>(i + 1) * bend;
    sound += kHarmonics[i] *
             (partials_[i].next(370.0f * harmonic) + partials_[i + 4].next(466.2f * harmonic));
  }
  return sound * level * 0.21f;
}

// Three pipes in a chord, blown with a lot of steam; the pitch rises with the pressure.
float EffectSound::steamWhistle(float time) {
  const float level = envelope(time, 1.1f, 0.09f, 0.25f);
  const float pressure = (time < 0.2f ? 0.93f + 0.35f * time : 1.0f) - 0.05f * (1.0f - level);
  static constexpr float kPipes[] = {622.3f, 740.0f, 932.3f};
  float sound = 0.0f;
  for (int i = 0; i < 3; ++i) {
    sound += partials_[i].next(kPipes[i] * pressure) +
             0.35f * partials_[i + 3].next(kPipes[i] * 2.0f * pressure);
  }
  breath_ += 0.5f * (noise_.next() - breath_);
  return level * (0.24f * sound + 0.22f * breath_);
}

float EffectSound::bell(float time) {
  strike(3, time, 0.45f);
  ring_ *= decay(1.5f);
  // A bell does not have harmonics but these ratios.
  static constexpr float kRatios[] = {1.0f, 2.0f, 2.4f, 3.0f, 4.5f};
  static constexpr float kLevels[] = {0.5f, 0.9f, 0.6f, 0.4f, 0.3f};
  float sound = 0.0f;
  float level = ring_;
  for (int i = 0; i < 5; ++i) {
    sound += kLevels[i] * level * partials_[i].next(660.0f * kRatios[i]);
    level *= ring_;  // the high ones fade faster
  }
  return sound * 0.38f * envelope(time, 1.9f, 0.002f, 0.2f);
}

// With the trill of the pea inside.
float EffectSound::whistle(float time) {
  const float level = envelope(time, 0.9f, 0.03f, 0.08f);
  const float trill = partials_[2].next(38.0f);
  const float tone = partials_[0].next(2650.0f + 130.0f * trill) +
                     0.6f * partials_[1].next(2790.0f + 130.0f * trill);
  breath_ += 0.5f * (noise_.next() - breath_);
  return level * (0.36f * tone * (0.75f + 0.25f * trill) + 0.08f * breath_);
}

// Ding-dong.
float EffectSound::chime(float time) {
  strike(2, time, 0.5f);
  ring_ *= decay(1.6f);
  const float pitch = struck_ < 2 ? 784.0f : 622.3f;
  const float sound = partials_[0].next(pitch) + 0.45f * partials_[1].next(pitch * 2.0f) +
                      0.2f * ring_ * partials_[2].next(pitch * 3.0f);
  return sound * ring_ * 0.5f * envelope(time, 1.5f, 0.004f, 0.2f);
}

// Three thuds of wood, higher each time while loading and lower while unloading.
float EffectSound::crates(float time, bool up) {
  const int before = struck_;
  strike(3, time, 0.45f);
  if (struck_ != before) {
    const float step = static_cast<float>(up ? struck_ : 4 - struck_);
    body_.tune(330.0f + 130.0f * step, 150.0f);
  }
  ring_ *= decay(0.16f);
  const float sound = 3.0f * body_.next(ring_ * noise_.next());
  return (sound + 0.25f * ring_ * ring_ * noise_.next()) * envelope(time, 1.3f, 0.001f, 0.1f);
}

void EffectSound::render(int16_t* out, size_t count) {
  const uint32_t end = effectDurationMs(effect_) * (kSampleRate / 1000);
  for (size_t i = 0; i < count; ++i) {
    if (!playing_) {
      out[i] = 0;
      continue;
    }
    const float time = static_cast<float>(position_) * kSampleTime;
    float sound = 0.0f;
    switch (effect_) {
      case Effect::Horn:
        sound = horn(time);
        break;
      case Effect::Bell:
        sound = bell(time);
        break;
      case Effect::Whistle:
        sound = whistle(time);
        break;
      case Effect::Chime:
        sound = chime(time);
        break;
      case Effect::Load:
      case Effect::Unload:
        sound = crates(time, effect_ == Effect::Load);
        break;
      case Effect::SteamWhistle:
        sound = steamWhistle(time);
        break;
      case Effect::Count:
        break;
    }
    out[i] = synth::toSample(sound);
    if (++position_ >= end) playing_ = false;
  }
}

}  // namespace lpu
