#include "hal/lvgl_port.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <lvgl.h>

#include "core/touch_buffer.h"
#include "hal/touch_watch.h"
#include "ui/touch_input.h"

namespace lpu {
namespace hal {

namespace {

// Between the parts the touch panel is read, see flush(): drawing the whole screen takes
// more than 50 ms, which is longer than a short tap.
constexpr int32_t kBufferLinesPsram = 40;
constexpr int kBelowImage = 10;
constexpr int32_t kBufferLinesInternal = 24;  // boards without PSRAM

void* buffer = nullptr;
uint32_t flushes = 0;
TouchBuffer touches;
PowerManager* touchGuard = nullptr;

void flush(lv_display_t* display, const lv_area_t* area, uint8_t* pixels) {
  // Blocking transfer: the buffer is in PSRAM, which the SPI DMA of the ESP32 cannot
  // read.
  M5.Display.startWrite();
  M5.Display.pushImage(area->x1, area->y1, lv_area_get_width(area), lv_area_get_height(area),
                       reinterpret_cast<const lgfx::rgb565_t*>(pixels));
  M5.Display.endWrite();
  ++flushes;
  if (M5.Touch.isEnabled()) {
    M5.Touch.update(millis());
    pollTouch();
  }
  lv_display_flush_ready(display);
}

void readTouch(lv_indev_t*, lv_indev_data_t* data) {
  const TouchState touch = touches.read(millis());
  data->point.x = touch.x;
  data->point.y = touch.y;
  data->state = touch.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// Boards without touch: left and right button move the focus, the middle one selects.
void readButtons(lv_indev_t*, lv_indev_data_t* data) {
  static uint32_t lastKey = LV_KEY_ENTER;
  data->state = LV_INDEV_STATE_PRESSED;
  if (M5.BtnA.isPressed()) {
    lastKey = LV_KEY_PREV;
  } else if (M5.BtnB.isPressed()) {
    lastKey = LV_KEY_ENTER;
  } else if (M5.BtnC.isPressed()) {
    lastKey = LV_KEY_NEXT;
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
  data->key = lastKey;
}

uint32_t tickMs() { return millis(); }

}  // namespace

bool beginLvgl() {
  lv_init();
  lv_tick_set_cb(tickMs);

  const int32_t width = M5.Display.width();
  const int32_t height = M5.Display.height();
  const size_t lineBytes = static_cast<size_t>(width) * sizeof(uint16_t);
  size_t size = lineBytes * kBufferLinesPsram;
  buffer = heap_caps_aligned_alloc(4, size, MALLOC_CAP_SPIRAM);
  if (!buffer) {
    size = lineBytes * kBufferLinesInternal;
    buffer = heap_caps_aligned_alloc(4, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
  if (!buffer) return false;

  lv_display_t* display = lv_display_create(width, height);
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(display, flush);
  lv_display_set_buffers(display, buffer, nullptr, size, LV_DISPLAY_RENDER_MODE_PARTIAL);

  lv_indev_t* input = lv_indev_create();
  if (M5.Touch.isEnabled()) {
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(input, readTouch);
    ui::configureTouch(input);
  } else {
    lv_group_t* group = lv_group_create();
    lv_group_set_default(group);  // buttons created later join automatically
    lv_indev_set_type(input, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(input, readButtons);
    lv_indev_set_group(input, group);
  }
  return true;
}

void pollTouch() {
  const bool touched = M5.Touch.getCount() > 0;
  touchWatchOnPoll(touched);
  bool pressed = false;
  int x = 0;
  int y = 0;
  if (touched) {
    const auto& touch = M5.Touch.getDetail(0);
    x = touch.x;
    y = touch.y;
    // The panel of the Core2 continues below the image (printed buttons, y >= 240). A finger
    // that hits the lower edge of the image often counts as slightly below it.
    pressed = touch.isPressed() && x >= 0 && x < M5.Display.width() && y >= 0 &&
              y < M5.Display.height() + kBelowImage;
    if (y >= M5.Display.height()) y = M5.Display.height() - 1;
  }
  // Always asked, also about a finger beside the image.
  if (touchGuard && !touchGuard->onTouch(touched, millis())) pressed = false;
  touches.sample(pressed, x, y, millis());
}

void setTouchGuard(PowerManager& power) { touchGuard = &power; }

const void* drawBuffer() { return buffer; }

uint32_t flushCount() { return flushes; }

}  // namespace hal
}  // namespace lpu
