// The stored programs as somebody at the display sees them: a few pictures of each one, start and
// stop. Implementation: PlayApi. App loop only.
#pragma once

#include <cstddef>
#include <cstdint>

#include "devices/capability.h"
#include "engine/scene.h"

namespace lpu {

// One step of a program as a picture, for people who cannot read.
struct StepPicture {
  enum class Kind : uint8_t {
    Forwards,
    Backwards,
    MotorStop,
    Wait,
    LightOn,
    LightOff,
    Blink,
    Color,  // `color`
    Sound,
    Repeat,
    Scene,  // `scene`
    Other,
  };
  Kind kind = Kind::Other;
  Color color = Color::Off;
  lpu::Scene scene = lpu::Scene::None;
};

struct ProgramPreview {
  static constexpr size_t kMaxPictures = 4;
  static constexpr uint8_t kForever = 255;

  StepPicture pictures[kMaxPictures];
  uint8_t count = 0;
  bool more = false;    // there are further steps
  uint8_t repeats = 1;  // how often the whole program runs, or kForever
};

class ProgramShelf {
 public:
  enum class StartResult : uint8_t {
    Started,
    Missing,  // deleted meanwhile, or not readable
    Refused,  // the trains that are there cannot do it
    Busy,     // update or self-test
  };

  virtual ~ProgramShelf() = default;

  // Programs are at 0 to programSlots() - 1, in no particular order.
  virtual size_t programSlots() const = 0;
  // nullptr if there is none in this slot.
  virtual const char* programId(size_t slot) const = 0;
  virtual const ProgramPreview& programPreview(size_t slot) const = 0;
  // Changes whenever a program was stored or deleted.
  virtual uint32_t programsRevision() const = 0;

  virtual StartResult startProgram(const char* id) = 0;
  // Empty if the running program is not stored, nullptr if none is running.
  virtual const char* runningProgram() const = 0;
  // A device did not do what the running program, or the last one, wanted.
  virtual bool programFailed() const = 0;
};

}  // namespace lpu
