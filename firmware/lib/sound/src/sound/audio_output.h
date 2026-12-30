// The speaker of the board as lib/sound needs it. Implemented in src/hal. App loop only; no
// function waits for a sound.
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {

class AudioOutput {
 public:
  static constexpr int kChannels = 2;  // heard at the same time

  virtual ~AudioOutput() = default;

  // Takes the memory for the output, once. False if there is none.
  virtual bool begin() = 0;
  // The amplifier needs power even if nothing plays.
  virtual void setPower(bool on) = 0;
  virtual void setLevel(uint8_t level) = 0;  // 0..255

  // Whether queue() has room. At most two blocks per channel are taken: one plays, one waits.
  virtual bool hasRoom(int channel) const = 0;
  virtual bool playing(int channel) const = 0;
  // Samples of synth::kSampleRate. They must stay as they are until two more blocks were taken.
  virtual void queue(int channel, const int16_t* samples, size_t count) = 0;
  virtual void cut(int channel) = 0;  // at once, also what waits
};

}  // namespace lpu
