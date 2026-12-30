// Hardware checklist of WP-26 as steps of the self-test. No sensor sees the lamps, so the device
// only judges supply and output, and a person the colors.
#pragma once

#include "leds/led_bar.h"
#include "selftest/self_test.h"

namespace lpu {

// Red, green, blue, white, a light that runs along, and the rainbow, again and again.
class LedShow {
 public:
  static constexpr uint32_t kSceneMs = 1000;
  static constexpr size_t kScenes = 6;
  static constexpr uint32_t kRoundMs = kScenes * kSceneMs;

  explicit LedShow(LedBar& bar) : bar_(bar) {}
  void begin(uint32_t nowMs);
  void update(uint32_t nowMs);
  void end() { bar_.endTest(); }

 private:
  void play(size_t scene);

  LedBar& bar_;
  uint32_t startMs_ = 0;
  size_t scene_ = 0;
};

// One round: the frames leave in time and without failures.
class LedOutputStep : public selftest::Step {
 public:
  explicit LedOutputStep(LedBar& bar) : Step("leds-output", 10000), bar_(bar), show_(bar) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override { show_.end(); }

 private:
  LedBar& bar_;
  LedShow show_;
  uint32_t startMs_ = 0;
  uint32_t framesBefore_ = 0;
  uint32_t failuresBefore_ = 0;
};

// Goes on with the show while the question is on the display.
class SeenLedsStep : public selftest::QuestionStep {
 public:
  SeenLedsStep(LedBar& bar, uint32_t timeoutMs)
      : QuestionStep("seen-leds", selftest::Question::SeenLeds, timeoutMs), show_(bar) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t nowMs) override;
  selftest::Status poll(selftest::Prompt& prompt, uint32_t nowMs) override;
  void end() override { show_.end(); }

 private:
  LedShow show_;
};

}  // namespace lpu
