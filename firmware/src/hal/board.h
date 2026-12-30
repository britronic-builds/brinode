// Board access through M5Unified. Nothing outside src/ includes M5 headers.
#pragma once

#include <cstdint>

#include "power/power_manager.h"

namespace lpu {
namespace hal {

// Serial port and logger. Needs nothing else, so it comes first.
void beginLog();

// Initializes display, touch, power chip and buttons.
void beginBoard();

// Reads touch, buttons and power button. Once per tick.
void updateBoard();

const char* boardName();
bool boardMatchesBuild();  // the detected board is the one this firmware was built for
bool hasTouch();

// Power chip, e.g. "AXP2101". Tells Core2 v1.0 (AXP192) and v1.1 (AXP2101) apart.
const char* powerChipName();
int batteryLevel();       // 0..100, -1 if unknown
int batteryMillivolts();  // 0 or negative if unknown
bool batteryCharging();
int batteryMilliamperes();  // negative while the battery supplies the board
PowerReading readPower();   // all of it, and whether something else supplies the board
int usbMillivolts();        // at the USB socket, -1 if unknown

// 5 V for units and modules on the ports. On boards with AXP192 it is off after the start: it
// is made from the battery, and nothing uses it yet. True if this board can switch it.
bool setPortSupply(bool on);

void setDisplayState(DisplayState state);

// The power button is being held (1 s), reported once. The power chip cuts everything off by itself
// after 4 s. Never on boards whose power chip does not tell.
bool powerButtonHeld();

// Does not return.
void powerOff();

}  // namespace hal
}  // namespace lpu
