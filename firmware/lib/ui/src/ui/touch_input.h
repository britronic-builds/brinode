// How touches are interpreted: the same on the device and in the host tests.
#pragma once

#include <lvgl.h>

namespace lpu {
namespace ui {

constexpr uint32_t kTouchReadMs = 10;  // LVGL: 33
// Until then a moving finger is still a tap; LVGL: 10. Fingers of children slide.
constexpr int kScrollStart = 20;
// How far beside its edge a button still reacts. Towards the corners of the display people
// tap up to this far beside it.
constexpr int kTouchMargin = 12;

void configureTouch(lv_indev_t* input);

// A touch beside the buttons counts for the closest one, up to kTouchMargin pixels away.
// addButton() and addScrollArea() do this; for a page also those outside of it are considered.
void addTouchMargin(lv_obj_t* buttonOrPage);

// A finger is on the display. Whatever it touches must not be replaced now, or the tap is lost.
bool isTouched();

}  // namespace ui
}  // namespace lpu
