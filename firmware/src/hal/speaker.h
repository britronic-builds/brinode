// The speaker of the board, through M5Unified.
#pragma once

#include "sound/audio_output.h"

namespace lpu {
namespace hal {

// nullptr on boards without PSRAM: the blocks of sound would take 15 kB of the internal RAM.
AudioOutput* speaker();

// Bytes of the stack of the playback task that were never used, 0 if it does not run.
size_t speakerStackLeft();

}  // namespace hal
}  // namespace lpu
