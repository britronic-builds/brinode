#include "ui/scene_overlay.h"

#include <initializer_list>

#include "ui/layout.h"
#include "ui/widgets.h"

namespace lpu {
namespace ui {

namespace {

constexpr uint32_t kSky = 0xBFE3F7;
constexpr uint32_t kPlatform = 0xB0BEC5;
constexpr uint32_t kTrack = 0x6D4C41;
constexpr uint32_t kOutline = 0x263238;
constexpr uint32_t kWagonRed = 0xE53935;
constexpr uint32_t kWagonGreen = 0x43A047;
constexpr uint32_t kDark = 0x455A64;
constexpr uint32_t kGlass = 0xE3F2FD;
constexpr uint32_t kWheel = 0xCFD8DC;
constexpr uint32_t kSkin = 0xFFCC80;
constexpr uint32_t kCrate = 0xFFB300;
constexpr uint32_t kYellow = 0xFDD835;
constexpr uint32_t kClothes[] = {0x1E88E5, 0xFDD835, 0x8E24AA};

constexpr int kGround = 200;  // the people stand here
constexpr int kPersonWidth = 34;
constexpr int kPersonHeight = 76;
constexpr int kCrateSize = 40;
constexpr uint32_t kBobMs = 1200;
constexpr uint32_t kDelayMs = 250;  // from one actor to the next
constexpr uint32_t kTravelMs = 900;

constexpr Rect rect(int x, int y, int w, int h) {
  return Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w),
              static_cast<int16_t>(h)};
}

lv_obj_t* addPart(lv_obj_t* parent, const Rect& area, uint32_t color, int radius, int outline = 3) {
  lv_obj_t* part = addShape(parent, area, color);
  lv_obj_set_style_radius(part, radius, 0);
  lv_obj_set_style_border_width(part, outline, 0);
  lv_obj_set_style_border_color(part, lv_color_hex(kOutline), 0);
  return part;
}

// Invisible, moves its parts together.
lv_obj_t* addGroup(lv_obj_t* parent, const Rect& area) {
  lv_obj_t* group = addShape(parent, area, 0);
  lv_obj_set_style_bg_opa(group, LV_OPA_TRANSP, 0);
  return group;
}

void addWheels(lv_obj_t* parent, int x1, int x2) {
  for (const int x : {x1, x2}) {
    lv_obj_t* wheel = addPart(parent, rect(x, 184, 36, 36), kWheel, LV_RADIUS_CIRCLE, 4);
    addPart(wheel, rect(10, 10, 8, 8), kOutline, LV_RADIUS_CIRCLE, 0);
  }
}

lv_obj_t* addPerson(lv_obj_t* parent, uint32_t color) {
  lv_obj_t* person = addGroup(parent, rect(0, 0, kPersonWidth, kPersonHeight));
  addPart(person, rect(9, 58, 7, 18), kOutline, 2, 0);
  addPart(person, rect(18, 58, 7, 18), kOutline, 2, 0);
  addPart(person, rect(2, 28, 30, 36), color, 12);
  lv_obj_t* head = addPart(person, rect(3, 0, 28, 28), kSkin, LV_RADIUS_CIRCLE);
  addPart(head, rect(5, 8, 4, 4), kOutline, LV_RADIUS_CIRCLE, 0);
  addPart(head, rect(13, 8, 4, 4), kOutline, LV_RADIUS_CIRCLE, 0);
  return person;
}

lv_obj_t* addCrate(lv_obj_t* parent) {
  lv_obj_t* crate = addPart(parent, rect(0, 0, kCrateSize, kCrateSize), kCrate, 4);
  addPart(crate, rect(0, 9, kCrateSize - 6, 3), kOutline, 0, 0);
  addPart(crate, rect(0, 22, kCrateSize - 6, 3), kOutline, 0, 0);
  return crate;
}

// 0..1000, slow at both ends.
int eased(uint32_t elapsed, uint32_t duration) {
  if (elapsed >= duration) return 1000;
  const int64_t t = static_cast<int64_t>(elapsed) * 1000 / duration;
  return static_cast<int>(t * t * (3000 - 2 * t) / 1000000);
}

// 0..1000..0, over and over.
int wave(uint32_t elapsed, uint32_t period) {
  const uint32_t half = period / 2;
  const uint32_t t = elapsed % period;
  return eased(t < half ? t : period - t, half);
}

}  // namespace

void SceneOverlay::tick(uint32_t nowMs) {
  if (!stage_) return;
  const Scene scene = stage_->scene();
  if (root_ && (scene == Scene::None || stage_->number() != number_)) remove();
  if (scene == Scene::None) return;
  if (!root_) {
    number_ = stage_->number();
    tapped_ = false;
    phaseMs_ = nextFrameMs_ = nowMs;
    build(scene);
  }
  if (stage_->tapped() && !tapped_) {
    tapped_ = true;
    phaseMs_ = nextFrameMs_ = nowMs;
    lv_obj_set_hidden(finger_, true);
    lv_obj_set_hidden(ripple_, true);
  }
  if (static_cast<int32_t>(nowMs - nextFrameMs_) < 0) return;
  nextFrameMs_ = nowMs + kFrameMs;
  animate(nowMs);
}

void SceneOverlay::remove() {
  lv_obj_delete(root_);
  root_ = finger_ = ripple_ = nullptr;
  for (Actor& actor : actors_) actor = Actor();
}

void SceneOverlay::build(Scene scene) {
  // A button, so that boards without touch can select it, too.
  root_ = lv_button_create(lv_layer_top());
  lv_obj_remove_style_all(root_);
  place(root_, Rect{0, 0, kScreenWidth, kScreenHeight});
  lv_obj_set_scrollable(root_, false);
  lv_obj_set_style_bg_color(root_, lv_color_hex(kSky), 0);
  lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
  lv_obj_add_event_cb(root_, onPressed, LV_EVENT_PRESSED, this);
  if (lv_group_t* group = lv_group_get_default()) {
    lv_group_add_obj(group, root_);
    lv_group_focus_obj(root_);
  }
  addPart(root_, rect(0, kGround, 136, 40), kPlatform, 0, 0);
  addPart(root_, rect(136, 220, 184, 6), kTrack, 0, 0);
  addPart(root_, rect(136, 226, 184, 14), 0xA1887F, 0, 0);

  switch (scene) {
    case Scene::Board:
    case Scene::Alight:
      buildPeople(scene == Scene::Board);
      break;
    default:
      buildCrates(scene == Scene::Load);
      break;
  }
  buildFinger();
}

// A coach with an open door; the wall behind the door hides whoever is inside.
void SceneOverlay::buildPeople(bool getOn) {
  addPart(root_, rect(146, 60, 200, 138), kDark, 14, 4);  // inside
  addPart(root_, rect(146, 60, 18, 138), kWagonRed, 6);
  for (int i = 0; i < kActors; ++i) {
    Actor& actor = actors_[i];
    actor.object = addPerson(root_, kClothes[i]);
    const lv_point_t outside = {4 + i * 42, kGround - kPersonHeight + 2};
    // One stands in the door, the others further inside.
    const lv_point_t inside = {i == 2 ? 166 : 222 + i * 40, 112};
    actor.from = getOn ? outside : inside;
    // Nobody stays in the door after getting on.
    actor.to = getOn ? lv_point_t{222 + i * 34, 112} : outside;
  }
  addPart(root_, rect(208, 60, 140, 138), kWagonRed, 6);
  addPart(root_, rect(138, 48, 190, 18), kDark, 6);
  addPart(root_, rect(226, 82, 38, 44), kGlass, 6);
  addPart(root_, rect(276, 82, 38, 44), kGlass, 6);
  addWheels(root_, 168, 258);
}

// An open wagon; the crates vanish behind its side.
void SceneOverlay::buildCrates(bool load) {
  for (int i = 0; i < kActors; ++i) {
    Actor& actor = actors_[i];
    actor.object = addCrate(root_);
    // The upper one goes first; when unloading, it comes last.
    const lv_point_t pile[kActors] = {
        {40, kGround - 2 * kCrateSize}, {62, kGround - kCrateSize}, {16, kGround - kCrateSize}};
    const lv_point_t ground = pile[load ? i : kActors - 1 - i];
    const lv_point_t wagon = {270 - i * 48, 108};
    actor.from = load ? ground : wagon;
    actor.to = load ? wagon : ground;
    actor.lift = 70;
  }
  lv_obj_t* wall = addPart(root_, rect(154, 132, 180, 62), kWagonGreen, 6, 4);
  for (const int x : {40, 86, 132}) addPart(wall, rect(x, 0, 4, 54), kOutline, 0, 0);
  addWheels(root_, 172, 258);
}

// Points at the wagon and taps: that is what the child should do.
void SceneOverlay::buildFinger() {
  ripple_ = addPart(root_, rect(0, 0, 10, 10), kYellow, LV_RADIUS_CIRCLE, 5);
  lv_obj_set_style_bg_opa(ripple_, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(ripple_, lv_color_hex(kYellow), 0);
  finger_ = addGroup(root_, rect(0, 0, 60, 84));
  addPart(finger_, rect(8, 34, 50, 48), kSkin, 14, 4);
  addPart(finger_, rect(14, 0, 20, 58), kSkin, 10, 4);
  addPart(finger_, rect(18, 36, 12, 24), kSkin, 0, 0);  // no line between finger and hand
}

void SceneOverlay::animate(uint32_t nowMs) {
  const uint32_t elapsed = nowMs - phaseMs_;
  for (int i = 0; i < kActors; ++i) {
    const Actor& actor = actors_[i];
    if (!tapped_) {
      // Whoever waits hops a little, one after the other.
      const int hop = wave(elapsed + i * kBobMs / kActors, kBobMs) * 6 / 1000;
      lv_obj_set_pos(actor.object, actor.from.x, actor.from.y - hop);
      continue;
    }
    // The ones closest to the door go first.
    const int order = actor.lift > 0 ? i : kActors - 1 - i;
    const uint32_t start = order * kDelayMs;
    const int done = elapsed > start ? eased(elapsed - start, kTravelMs) : 0;
    const int height = actor.lift * 4 * done / 1000 * (1000 - done) / 1000;
    lv_obj_set_pos(actor.object, actor.from.x + (actor.to.x - actor.from.x) * done / 1000,
                   actor.from.y + (actor.to.y - actor.from.y) * done / 1000 - height);
  }
  if (tapped_) return;
  constexpr lv_point_t kTip = {250, 128};
  const int away = wave(elapsed, kBobMs);
  lv_obj_set_pos(finger_, kTip.x - 24 + away * 10 / 1000, kTip.y + away * 26 / 1000);
  const int size = 20 + (1000 - away) * 40 / 1000;
  place(ripple_, rect(kTip.x - size / 2, kTip.y - size / 2, size, size));
}

void SceneOverlay::onPressed(lv_event_t* event) {
  static_cast<SceneOverlay*>(lv_event_get_user_data(event))->stage_->tap();
}

}  // namespace ui
}  // namespace lpu
