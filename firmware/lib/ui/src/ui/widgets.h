// Colors, fonts and small building blocks shared by the screens.
#pragma once

#include <lvgl.h>

#include <cstdint>

#include "ui/layout.h"

LV_FONT_DECLARE(lpu_font_14)
LV_FONT_DECLARE(lpu_font_20)
LV_FONT_DECLARE(lpu_icons_24)
LV_FONT_DECLARE(lpu_icons_40)

namespace lpu {
namespace ui {

constexpr uint32_t kBackground = 0xF4F6F8;
constexpr uint32_t kTextColor = 0x1F2933;
constexpr uint32_t kMutedColor = 0x52606D;
constexpr uint32_t kBlue = 0x1565C0;
constexpr uint32_t kGreen = 0x2E7D32;
constexpr uint32_t kOrange = 0xC2570C;
constexpr uint32_t kRed = 0xC62828;
constexpr uint32_t kLight = 0xCBD2D9;  // things that do nothing at the moment

// Font Awesome icons that LVGL has no name for, in lpu_icons_40 only.
constexpr char kIconTrain[] = "\xEF\x88\xB8";     // U+F238
constexpr char kIconRemote[] = "\xEF\x84\x9B";    // U+F11B
constexpr char kIconUnknown[] = "\xEF\x84\xA8";   // U+F128
constexpr char kIconUnlink[] = "\xEF\x84\xA7";    // U+F127
constexpr char kIconStopHand[] = "\xEF\x89\x96";  // U+F256
constexpr char kIconPen[] = "\xEF\x8C\x84";       // U+F304
constexpr char kIconCar[] = "\xEF\x86\xB9";       // U+F1B9
constexpr char kIconTruck[] = "\xEF\x83\x91";     // U+F0D1
constexpr char kIconShip[] = "\xEF\x88\x9A";      // U+F21A
constexpr char kIconPlane[] = "\xEF\x81\xB2";     // U+F072
constexpr char kIconRocket[] = "\xEF\x84\xB5";    // U+F135
constexpr char kIconRobot[] = "\xEF\x95\x84";     // U+F544

// Dice, for the places of the programs. The tablet shows the same dots.
constexpr const char* kIconDice[] = {
    "\xEF\x94\xA5", "\xEF\x94\xA8", "\xEF\x94\xA7",  // U+F525, U+F528, U+F527
    "\xEF\x94\xA4", "\xEF\x94\xA3", "\xEF\x94\xA6",  // U+F524, U+F523, U+F526
};
constexpr int kDiceCount = sizeof(kIconDice) / sizeof(kIconDice[0]);

// Steps of a program, in lpu_icons_24 only.
constexpr char kStepForwards[] = "\xEF\x81\xA1";   // U+F061
constexpr char kStepBackwards[] = "\xEF\x81\xA0";  // U+F060
constexpr char kStepStop[] = "\xEF\x81\x8D";       // U+F04D
constexpr char kStepWait[] = "\xEF\x89\x94";       // U+F254
constexpr char kStepLight[] = "\xEF\x83\xAB";      // U+F0EB
constexpr char kStepBlink[] = "\xEF\x86\x85";      // U+F185
constexpr char kStepColor[] = "\xEF\x84\x91";      // U+F111
constexpr char kStepSound[] = "\xEF\x80\xA8";      // U+F028
constexpr char kStepRepeat[] = "\xEF\x81\xB9";     // U+F079
constexpr char kStepForever[] = "\xEF\x94\xB4";    // U+F534
constexpr char kStepBoard[] = "\xEF\x88\xB4";      // U+F234
constexpr char kStepAlight[] = "\xEF\x94\x83";     // U+F503
constexpr char kStepLoad[] = "\xEF\x91\xA6";       // U+F466
constexpr char kStepUnload[] = "\xEF\x92\x9E";     // U+F49E
constexpr char kStepMore[] = "\xEF\x85\x81";       // U+F141
constexpr char kStepOther[] = "\xEF\x84\xAE";      // U+F12E

void place(lv_obj_t* object, const Rect& rect);
lv_obj_t* addLabel(lv_obj_t* parent, const char* value, const lv_font_t* font);
lv_obj_t* addButton(lv_obj_t* parent, const Rect& rect, uint32_t color);
lv_obj_t* addTextButton(lv_obj_t* parent, const Rect& rect, uint32_t color, const char* value);

// A plain container that scrolls vertically if its content is higher.
lv_obj_t* addScrollArea(lv_obj_t* parent, const Rect& rect);
// Shape without own input handling.
lv_obj_t* addShape(lv_obj_t* parent, const Rect& rect, uint32_t color);
void setDisabled(lv_obj_t* object, bool disabled);

// Covers all screens and switches input off; whoever deletes it switches input on again.
lv_obj_t* addOverlay();
// A battery that is nearly empty. Takes no touches.
lv_obj_t* addBatteryPicture(lv_obj_t* parent, const Rect& rect, uint32_t color);

// Events carry the Ui as user data; the button itself stores what it stands for (the
// screen to open, the answer to give).
template <typename Enum>
void setValue(lv_obj_t* button, Enum value) {
  lv_obj_set_user_data(button, reinterpret_cast<void*>(static_cast<uintptr_t>(value)));
}

template <typename Enum>
Enum getValue(lv_event_t* event) {
  return static_cast<Enum>(
      reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(event))));
}

}  // namespace ui
}  // namespace lpu
