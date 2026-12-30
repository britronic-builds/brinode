#include "ui/touch_input.h"

#include <lvgl_private.h>  // content of lv_hit_test_info_t

namespace lpu {
namespace ui {

namespace {

struct Search {
  lv_point_t point;
  lv_obj_t* closest = nullptr;
  int32_t distance = 0;  // squared
};

int32_t outside(int32_t value, int32_t low, int32_t high) {
  return value < low ? low - value : value > high ? value - high : 0;
}

// LVGL offers a touch only to objects whose page it is on.
bool isOnPageOf(const lv_obj_t* object, const lv_point_t& point) {
  for (const lv_obj_t* page = lv_obj_get_parent(object); page; page = lv_obj_get_parent(page)) {
    lv_area_t area;
    lv_obj_get_coords(page, &area);
    if (outside(point.x, area.x1, area.x2) != 0 || outside(point.y, area.y1, area.y2) != 0) {
      return false;
    }
  }
  return true;
}

lv_obj_tree_walk_res_t compare(lv_obj_t* object, void* data) {
  auto& search = *static_cast<Search*>(data);
  if (lv_obj_is_hidden(object)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
  // Plain containers are no controls.
  if (!lv_obj_is_clickable(object) || lv_obj_check_type(object, &lv_obj_class)) {
    return LV_OBJ_TREE_WALK_NEXT;
  }
  const bool isButton = lv_obj_check_type(object, &lv_button_class);
  lv_area_t area;
  if (isButton) {
    lv_obj_get_coords(object, &area);
  } else {
    lv_obj_get_click_area(object, &area);
  }
  // What has been scrolled out of a page is not there.
  if (!lv_obj_area_is_visible(object, &area)) return LV_OBJ_TREE_WALK_NEXT;
  const int32_t x = outside(search.point.x, area.x1, area.x2);
  const int32_t y = outside(search.point.y, area.y1, area.y2);
  const int32_t margin = isButton ? kTouchMargin : 0;
  if (x > margin || y > margin || !isOnPageOf(object, search.point)) return LV_OBJ_TREE_WALK_NEXT;
  const int32_t distance = x * x + y * y;
  if (!search.closest || distance < search.distance) {
    search.closest = object;
    search.distance = distance;
  }
  return LV_OBJ_TREE_WALK_NEXT;
}

void onHitTest(lv_event_t* event) {
  lv_hit_test_info_t* info = lv_event_get_hit_test_info(event);
  lv_obj_t* object = lv_event_get_current_target_obj(event);
  Search search;
  search.point = *info->point;
  lv_obj_tree_walk(lv_obj_get_screen(object), compare, &search);
  // A page takes what belongs to no control, so that it can be scrolled there.
  const bool isPage = lv_obj_check_type(object, &lv_obj_class);
  info->res = isPage ? !search.closest : search.closest == object;
}

}  // namespace

void configureTouch(lv_indev_t* input) {
  lv_timer_set_period(lv_indev_get_read_timer(input), kTouchReadMs);
  lv_indev_set_scroll_limit(input, kScrollStart);
}

void addTouchMargin(lv_obj_t* buttonOrPage) {
  if (lv_obj_check_type(buttonOrPage, &lv_button_class)) {
    lv_obj_set_ext_click_area(buttonOrPage, kTouchMargin);
  }
  lv_obj_set_adv_hittest(buttonOrPage, true);
  lv_obj_add_event_cb(buttonOrPage, onHitTest, LV_EVENT_HIT_TEST, nullptr);
}

bool isTouched() {
  for (lv_indev_t* input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input)) {
    if (lv_indev_get_type(input) == LV_INDEV_TYPE_POINTER &&
        lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED) {
      return true;
    }
  }
  return false;
}

}  // namespace ui
}  // namespace lpu
