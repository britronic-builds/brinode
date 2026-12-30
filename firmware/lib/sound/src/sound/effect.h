// Sounds that somebody asks for, in contrast to the driving noise that follows the motor.
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {

enum class Effect : uint8_t {
  Horn,  // of a diesel engine
  Bell,
  Whistle,  // of the conductor: ready to leave
  Chime,    // of the doors: get on or off
  Load,     // crates are put on the wagon
  Unload,
  SteamWhistle,  // the horn of a steam engine
  Count,
};
constexpr int kEffectCount = static_cast<int>(Effect::Count);

// Technical name as in the device manifest of BriCode, e.g. "horn".
const char* effectName(Effect effect);
// -1 if there is none with this name.
int findEffect(const char* name);

uint32_t effectDurationMs(Effect effect);

}  // namespace lpu
