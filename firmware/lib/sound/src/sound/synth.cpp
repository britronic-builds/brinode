#include "sound/synth.h"

#include <cmath>

namespace lpu {
namespace synth {

namespace {

constexpr float kTurn = 6.2831853f;
constexpr int kTableSize = 256;

struct SineTable {
  float value[kTableSize + 1];
  SineTable() {
    for (int i = 0; i <= kTableSize; ++i) value[i] = sinf(kTurn * i / kTableSize);
  }
};

// Not inside sine(): there the compiler asks at every call whether the table exists already, which
// takes and gives a mutex on the ESP32. For the horn that was most of the time it lasts.
const SineTable table;

}  // namespace

float sine(float phase) {
  const float position = (phase - static_cast<float>(static_cast<int>(phase))) * kTableSize;
  const int index = static_cast<int>(position);
  const float a = table.value[index];
  return a + (table.value[index + 1] - a) * (position - static_cast<float>(index));
}

void Resonator::tune(float hertz, float bandwidth) {
  f_ = 2.0f * sinf(kTurn * 0.5f * hertz * kSampleTime);
  damping_ = bandwidth / hertz;
}

int16_t toSample(float value) {
  // Straight up to 0.7, then bent towards 1.
  const float size = value < 0.0f ? -value : value;
  float out = size;
  if (size > 0.7f) out = 1.0f - 0.09f / (size - 0.4f);
  return static_cast<int16_t>((value < 0.0f ? -out : out) * 32767.0f);
}

}  // namespace synth
}  // namespace lpu
