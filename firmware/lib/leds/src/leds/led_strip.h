// The lamps of the board. Implemented in src/hal, and by the host tests. App loop only.
#pragma once

#include "leds/led_effects.h"

namespace lpu {

class LedStrip {
 public:
  virtual ~LedStrip() = default;
  // false: no lamps.
  virtual bool begin() = 0;
  // The supply of the lamps. false if it cannot be switched now, for example with an empty battery.
  virtual bool setPower(bool on) = 0;
  // Returns at once. false if the frame before is still on its way.
  virtual bool write(const LedFrame& frame) = 0;
};

}  // namespace lpu
