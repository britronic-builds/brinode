// Shows the scenes (engine/scene.h) over all screens: an animated picture without text, and a tap
// anywhere on it counts. Drawn from simple shapes, so it needs no image files.
#pragma once

#include <lvgl.h>

#include <cstdint>

#include "engine/scene.h"

namespace lpu {
namespace ui {

class SceneOverlay {
 public:
  // `stage` must stay valid.
  void attach(SceneStage& stage) { stage_ = &stage; }
  // Once per tick: follows the stage.
  void tick(uint32_t nowMs);
  bool visible() const { return root_ != nullptr; }

 private:
  static constexpr int kActors = 3;
  static constexpr uint32_t kFrameMs = 33;

  void build(Scene scene);
  void buildPeople(bool getOn);
  void buildCrates(bool load);
  void buildFinger();
  void animate(uint32_t nowMs);
  void remove();
  static void onPressed(lv_event_t* event);

  // Something that travels from one place to another after the tap.
  struct Actor {
    lv_obj_t* object = nullptr;
    lv_point_t from = {0, 0};
    lv_point_t to = {0, 0};
    int lift = 0;  // greatest height above the straight line
  };

  SceneStage* stage_ = nullptr;
  lv_obj_t* root_ = nullptr;
  lv_obj_t* finger_ = nullptr;
  lv_obj_t* ripple_ = nullptr;
  Actor actors_[kActors];
  uint32_t number_ = 0;  // of the scene that is shown
  bool tapped_ = false;
  uint32_t phaseMs_ = 0;  // when the scene appeared or was tapped
  uint32_t nextFrameMs_ = 0;
};

}  // namespace ui
}  // namespace lpu
