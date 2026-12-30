// Scenes: a picture that covers the display and waits until a child taps it, for example people who
// want to get on. Whoever shows one learns when it is over; display and sound follow the state.
// App loop only.
#pragma once

#include <cstdint>

namespace lpu {

enum class Scene : uint8_t { None, Board, Alight, Load, Unload };

enum class SceneMoment : uint8_t {
  Shown,   // the picture appears
  Tapped,  // the child has tapped, the animation begins
  Closed,  // the end of the animation, or everything stops: be quiet at once
};

// Called from the app loop, must not block.
class SceneListener {
 public:
  virtual ~SceneListener() = default;
  virtual void onScene(Scene scene, SceneMoment moment) = 0;
};

class SceneStage {
 public:
  static constexpr uint32_t kAnimationMs = 1500;  // from the tap to the end

  // Optional; `listener` must stay valid.
  void setListener(SceneListener& listener) { listener_ = &listener; }

  // Replaces the present scene. `limitMs`: closes by itself if nobody taps, 0 = waits forever.
  void show(Scene scene, uint32_t limitMs = 0) {
    close();
    if (scene == Scene::None) return;
    scene_ = scene;
    ++number_;
    tapped_ = false;
    limitMs_ = limitMs;
    elapsedMs_ = 0;
    tell(SceneMoment::Shown);
  }

  // Ends without the child: nobody is told that it is over.
  void close() {
    if (scene_ == Scene::None) return;
    tell(SceneMoment::Closed);
    scene_ = Scene::None;
  }

  // From the display. Further taps during the animation change nothing.
  void tap() {
    if (scene_ == Scene::None || tapped_) return;
    tapped_ = true;
    elapsedMs_ = 0;
    tell(SceneMoment::Tapped);
  }

  // Once per tick. true once when the animation after the tap is over.
  bool update(uint32_t nowMs) {
    const uint32_t passed = nowMs - lastMs_;
    lastMs_ = nowMs;
    if (scene_ == Scene::None) return false;
    elapsedMs_ += passed;
    if (tapped_ ? elapsedMs_ < kAnimationMs : limitMs_ == 0 || elapsedMs_ < limitMs_) return false;
    const bool wasTapped = tapped_;
    close();
    return wasTapped;
  }

  Scene scene() const { return scene_; }
  bool tapped() const { return tapped_; }
  // Different for every scene shown, also if the same one comes twice in a row.
  uint32_t number() const { return number_; }

 private:
  void tell(SceneMoment moment) {
    if (listener_) listener_->onScene(scene_, moment);
  }

  SceneListener* listener_ = nullptr;
  Scene scene_ = Scene::None;
  bool tapped_ = false;
  uint32_t number_ = 0;
  uint32_t limitMs_ = 0;
  uint32_t elapsedMs_ = 0;
  uint32_t lastMs_ = 0;
};

}  // namespace lpu
