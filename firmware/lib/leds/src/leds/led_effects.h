// What a row of lamps shows for an effect at a given moment. No state, no hardware.
#pragma once

#include <cstddef>
#include <cstdint>

#include "devices/capability.h"

namespace lpu {

struct Pixel {
  uint8_t red = 0;
  uint8_t green = 0;
  uint8_t blue = 0;
  bool operator==(const Pixel& other) const {
    return red == other.red && green == other.green && blue == other.blue;
  }
};

// Core2 for AWS: five on the left and five on the right.
constexpr size_t kLedCount = 10;
using LedFrame = Pixel[kLedCount];

// Of 255. A guess at what is well visible indoors; at full power the lamps would take several
// times what the rest of the device does, and they run on the battery.
constexpr int kLedLimit = 64;

constexpr uint32_t kLedBlinkMs = 250;  // on, and as long off: like the light of the train
constexpr uint32_t kLedPulseMs = 2000;
constexpr uint32_t kLedChaseStepMs = 100;
constexpr uint32_t kLedRainbowMs = 3000;

// `elapsedMs`: since the effect began.
void renderLeds(LightEffect effect, Color color, uint32_t elapsedMs, LedFrame& frame);

}  // namespace lpu
