// The lamps built into the board.
#pragma once

#include "leds/led_strip.h"

namespace lpu {
namespace hal {

// nullptr on boards without.
LedStrip* ledStrip();

}  // namespace hal
}  // namespace lpu
