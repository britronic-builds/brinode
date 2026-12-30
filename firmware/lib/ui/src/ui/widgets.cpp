#include "ui/widgets.h"

#include "ui/touch_input.h"

namespace lpu {
namespace ui {

void place(lv_obj_t* object, const Rect& rect) {
  lv_obj_set_pos(object, rect.x, rect.y);
  lv_obj_set_size(object, rect.w, rect.h);
}

lv_obj_t* addLabel(lv_obj_t* parent, const char* value, const lv_font_t* font) {
  lv_obj_t* label = lv_label_create(parent);
  lv_label_set_text(label, value);
  lv_obj_set_style_text_font(label, font, 0);
  return label;
}

lv_obj_t* addButton(lv_obj_t* parent, const Rect& rect, uint32_t color) {
  lv_obj_t* button = lv_button_create(parent);
  place(button, rect);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
  lv_obj_set_style_text_color(button, lv_color_white(), 0);
  lv_obj_set_style_radius(button, 12, 0);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_set_style_pad_all(button, 0, 0);
  // A frame at the first touch, around the finger that covers the button. Colors would not do
  // alone: the theme fades them in, and a short tap is over before that is visible.
  lv_obj_set_style_outline_width(button, 4, LV_STATE_PRESSED);
  lv_obj_set_style_outline_pad(button, 0, LV_STATE_PRESSED);
  lv_obj_set_style_outline_color(button, lv_color_hex(kTextColor), LV_STATE_PRESSED);
  lv_obj_set_style_outline_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_recolor(button, lv_color_black(), LV_STATE_PRESSED);
  lv_obj_set_style_recolor_opa(button, LV_OPA_40, LV_STATE_PRESSED);
  addTouchMargin(button);
  return button;
}

lv_obj_t* addTextButton(lv_obj_t* parent, const Rect& rect, uint32_t color, const char* value) {
  lv_obj_t* button = addButton(parent, rect, color);
  lv_obj_center(addLabel(button, value, &lpu_font_20));
  return button;
}

lv_obj_t* addScrollArea(lv_obj_t* parent, const Rect& rect) {
  lv_obj_t* area = lv_obj_create(parent);
  lv_obj_remove_style_all(area);
  place(area, rect);
  lv_obj_set_scroll_dir(area, LV_DIR_VER);
  addTouchMargin(area);
  return area;
}

lv_obj_t* addShape(lv_obj_t* parent, const Rect& rect, uint32_t color) {
  lv_obj_t* shape = lv_obj_create(parent);
  lv_obj_remove_style_all(shape);
  place(shape, rect);
  lv_obj_set_style_bg_color(shape, lv_color_hex(color), 0);
  lv_obj_set_style_bg_opa(shape, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(shape, 10, 0);
  lv_obj_set_clickable(shape, false);
  lv_obj_set_scrollable(shape, false);
  return shape;
}

lv_obj_t* addOverlay() {
  lv_obj_t* overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(overlay);
  // Covering the screen stops touches, but not the buttons of boards without touch.
  lv_indev_reset(nullptr, nullptr);
  lv_indev_enable(nullptr, false);
  place(overlay, Rect{0, 0, kScreenWidth, kScreenHeight});
  lv_obj_set_style_bg_color(overlay, lv_color_hex(kBackground), 0);
  lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(overlay, lv_color_hex(kTextColor), 0);
  return overlay;
}

lv_obj_t* addBatteryPicture(lv_obj_t* parent, const Rect& rect, uint32_t color) {
  const int16_t line = static_cast<int16_t>(rect.h / 8);
  const int16_t pole = static_cast<int16_t>(rect.w / 12);
  const int16_t body = static_cast<int16_t>(rect.w - pole);
  lv_obj_t* picture = lv_obj_create(parent);
  lv_obj_remove_style_all(picture);
  place(picture, rect);
  lv_obj_set_clickable(picture, false);
  lv_obj_set_scrollable(picture, false);
  const auto shape = [&](const Rect& part, uint32_t fill, int radius) {
    lv_obj_set_style_radius(addShape(picture, part, fill), radius, 0);
  };
  const int16_t h = rect.h;
  shape(Rect{0, 0, body, h}, color, line);
  shape(Rect{body, static_cast<int16_t>(h / 4), pole, static_cast<int16_t>(h / 2)}, color, 0);
  shape(Rect{line, line, static_cast<int16_t>(body - 2 * line), static_cast<int16_t>(h - 2 * line)},
        0xFFFFFF, 0);
  shape(Rect{static_cast<int16_t>(2 * line), static_cast<int16_t>(2 * line),
             static_cast<int16_t>(body / 6), static_cast<int16_t>(h - 4 * line)},
        color, 0);
  return picture;
}

void setDisabled(lv_obj_t* object, bool disabled) {
  if (disabled) {
    lv_obj_add_state(object, LV_STATE_DISABLED);
  } else {
    lv_obj_remove_state(object, LV_STATE_DISABLED);
  }
}

}  // namespace ui
}  // namespace lpu
