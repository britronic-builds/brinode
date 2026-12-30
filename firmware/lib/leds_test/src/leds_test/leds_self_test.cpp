#include "leds_test/leds_self_test.h"

namespace lpu {

using selftest::Prompt;
using selftest::Status;

void LedShow::play(size_t scene) {
  static constexpr struct {
    LightEffect effect;
    Color color;
  } kShow[kScenes] = {
      {LightEffect::Steady, Color::Red},  {LightEffect::Steady, Color::Green},
      {LightEffect::Steady, Color::Blue}, {LightEffect::Steady, Color::White},
      {LightEffect::Chase, Color::Red},   {LightEffect::Rainbow, Color::Off},
  };
  scene_ = scene;
  bar_.startTest(kShow[scene].effect, kShow[scene].color);
}

void LedShow::begin(uint32_t nowMs) {
  startMs_ = nowMs;
  play(0);
}

void LedShow::update(uint32_t nowMs) {
  const size_t scene = (nowMs - startMs_) / kSceneMs % kScenes;
  if (scene != scene_) play(scene);
}

Status LedOutputStep::begin(Prompt&, uint32_t nowMs) {
  startMs_ = nowMs;
  framesBefore_ = bar_.frames();
  failuresBefore_ = bar_.failures();
  show_.begin(nowMs);
  return Status::Running;
}

Status LedOutputStep::poll(Prompt&, uint32_t nowMs) {
  if (nowMs - startMs_ < LedShow::kRoundMs) {
    show_.update(nowMs);
    return Status::Running;
  }
  const unsigned frames = bar_.frames() - framesBefore_;
  const unsigned failures = bar_.failures() - failuresBefore_;
  // Two of the scenes move; drawing the display may take the time of every second frame.
  constexpr unsigned kExpected = 2 * LedShow::kSceneMs / LedBar::kFrameMs / 2;
  setDetail("%u frames, at least %u expected, %u failures", frames, kExpected, failures);
  return frames >= kExpected && failures == 0 ? Status::Pass : Status::Fail;
}

Status SeenLedsStep::begin(Prompt& prompt, uint32_t nowMs) {
  show_.begin(nowMs);
  return QuestionStep::begin(prompt, nowMs);
}

Status SeenLedsStep::poll(Prompt& prompt, uint32_t nowMs) {
  show_.update(nowMs);
  return QuestionStep::poll(prompt, nowMs);
}

}  // namespace lpu
