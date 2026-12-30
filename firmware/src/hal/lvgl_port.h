// Connects LVGL to the display, touch panel and buttons of the board.
#pragma once

#include <cstddef>
#include <cstdint>

#include "power/power_manager.h"

namespace lpu {
namespace hal {

// Returns false if there is no memory for the draw buffer.
bool beginLvgl();

// Hands the state of the touch panel, as last read by M5Unified, over to LVGL.
void pollTouch();

// Told about every touch; decides whether LVGL may know of it. Must stay valid.
void setTouchGuard(PowerManager& power);

// For the self-test.
const void* drawBuffer();
uint32_t flushCount();

}  // namespace hal
}  // namespace lpu
