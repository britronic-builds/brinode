// The lamps built into the M5Stack: effects, frames in time, and supply only while they shine.
#include <unity.h>

#include <cstring>
#include <vector>

#include "devices/device_registry.h"
#include "leds/led_bar.h"
#include "leds_test/leds_self_test.h"
#include "selftest/self_test.h"

using namespace lpu;

namespace {

class FakeStrip : public LedStrip {
 public:
  bool begin() override { return present; }
  bool setPower(bool on) override {
    if (on && !hasSupply) return false;
    if (powered && !on) TEST_ASSERT_TRUE_MESSAGE(dark(), "switched off while it shone");
    powered = on;
    return true;
  }
  bool write(const LedFrame& next) override {
    TEST_ASSERT_TRUE_MESSAGE(powered, "written without supply");
    if (busy) return false;
    memcpy(frame, next, sizeof(frame));
    ++writes;
    return true;
  }
  bool dark() const {
    for (const Pixel& pixel : frame) {
      if (!(pixel == Pixel())) return false;
    }
    return true;
  }
  bool uniform() const {
    for (const Pixel& pixel : frame) {
      if (!(pixel == frame[0])) return false;
    }
    return true;
  }

  bool present = true;
  bool hasSupply = true;
  bool busy = false;
  bool powered = true;  // as after a start
  int writes = 0;
  LedFrame frame = {};
};

struct Setup {
  FakeStrip strip;
  DeviceRegistry registry;
  LedBar bar{registry, strip};
  uint32_t nowMs = 0xFFFFFF00;  // the clock runs over soon

  Setup() {
    TEST_ASSERT_TRUE(bar.begin());
    run(100);
  }
  void run(uint32_t ms) {
    for (uint32_t passed = 0; passed < ms; passed += 10) {
      nowMs += 10;
      registry.update(nowMs);
    }
  }
  RgbCapability& rgb() { return *bar.as<RgbCapability>(); }
  LightShowCapability& show() { return *bar.as<LightShowCapability>(); }
};

void test_registry() {
  Setup s;
  TEST_ASSERT_EQUAL_PTR(&s.bar, s.registry.findOnly(CapabilityType::LightShow));
  TEST_ASSERT_EQUAL_STRING("lightShow", capabilityName(CapabilityType::LightShow));
  FakeStrip none;
  none.present = false;
  DeviceRegistry empty;
  LedBar missing(empty, none);
  TEST_ASSERT_FALSE(missing.begin());
  TEST_ASSERT_EQUAL(0, empty.count());
}

void test_supply_only_while_it_shines() {
  Setup s;
  TEST_ASSERT_FALSE(s.strip.powered);
  TEST_ASSERT_EQUAL(0, s.strip.writes);
  s.rgb().setColor(Color::Red);
  s.run(50);
  TEST_ASSERT_TRUE(s.strip.powered);
  TEST_ASSERT_TRUE(s.strip.uniform());
  TEST_ASSERT_EQUAL(kLedLimit, s.strip.frame[0].red);
  TEST_ASSERT_EQUAL(0, s.strip.frame[0].green);
  s.rgb().setColor(Color::Off);
  s.run(10);
  TEST_ASSERT_TRUE(s.strip.dark());
  s.run(100);
  TEST_ASSERT_FALSE(s.strip.powered);
}

void test_steady_color_is_only_repeated() {
  Setup s;
  s.rgb().setColor(Color::Blue);
  s.run(100);
  const int before = s.strip.writes;
  s.run(3000);
  TEST_ASSERT_INT_WITHIN(1, 3, s.strip.writes - before);
  s.rgb().setColor(Color::Green);  // at once, not with the next repetition
  s.run(10);
  TEST_ASSERT_EQUAL(kLedLimit, s.strip.frame[9].green);
}

void test_never_brighter_than_the_limit() {
  LedFrame frame;
  for (int effect = 0; effect <= static_cast<int>(LightEffect::Rainbow); ++effect) {
    for (int color = 0; color <= static_cast<int>(Color::Off); ++color) {
      for (uint32_t ms = 0; ms < 7000; ms += 10) {
        renderLeds(static_cast<LightEffect>(effect), static_cast<Color>(color), ms, frame);
        for (const Pixel& pixel : frame) {
          TEST_ASSERT_LESS_OR_EQUAL(kLedLimit, pixel.red);
          TEST_ASSERT_LESS_OR_EQUAL(kLedLimit, pixel.green);
          TEST_ASSERT_LESS_OR_EQUAL(kLedLimit, pixel.blue);
        }
      }
    }
  }
}

void test_blink() {
  Setup s;
  s.show().show(LightEffect::Blink, Color::Red);
  int changes = 0;
  bool dark = true;
  for (int i = 0; i < 200; ++i) {
    s.run(10);
    if (s.strip.dark() != dark) ++changes;
    dark = s.strip.dark();
  }
  TEST_ASSERT_INT_WITHIN(1, 8, changes);
  // Stopped in a dark moment, the light still stays on.
  while (!s.strip.dark()) s.run(10);
  s.show().freeze();
  s.run(1500);
  TEST_ASSERT_EQUAL(kLedLimit, s.strip.frame[0].red);
}

void test_pulse_never_goes_out() {
  LedFrame frame;
  int lowest = 255, highest = 0;
  for (uint32_t ms = 0; ms < kLedPulseMs; ms += 10) {
    renderLeds(LightEffect::Pulse, Color::Red, ms, frame);
    if (frame[0].red < lowest) lowest = frame[0].red;
    if (frame[0].red > highest) highest = frame[0].red;
  }
  TEST_ASSERT_GREATER_THAN(0, lowest);
  TEST_ASSERT_LESS_THAN(kLedLimit / 4, lowest);
  TEST_ASSERT_EQUAL(kLedLimit, highest);
}

void test_chase_runs_on_both_sides() {
  LedFrame frame;
  for (uint32_t step = 0; step < 12; ++step) {
    renderLeds(LightEffect::Chase, Color::Green, step * kLedChaseStepMs, frame);
    for (size_t i = 0; i < kLedCount; ++i) {
      TEST_ASSERT_TRUE(frame[i] == frame[kLedCount - 1 - i]);
    }
    TEST_ASSERT_EQUAL(kLedLimit, frame[step % 5].green);
    TEST_ASSERT_EQUAL(0, frame[(step + 1) % 5].green);
  }
}

void test_rainbow() {
  Setup s;
  s.show().show(LightEffect::Rainbow, Color::Off);
  s.run(500);
  TEST_ASSERT_TRUE(s.strip.powered);
  TEST_ASSERT_FALSE(s.strip.uniform());
  LedFrame before;
  memcpy(before, s.strip.frame, sizeof(before));
  s.run(200);
  TEST_ASSERT_NOT_EQUAL(0, memcmp(before, s.strip.frame, sizeof(before)));
  // Stands still, but keeps its colors.
  s.show().freeze();
  s.run(100);
  memcpy(before, s.strip.frame, sizeof(before));
  s.run(2500);
  TEST_ASSERT_EQUAL_MEMORY(before, s.strip.frame, sizeof(before));
  TEST_ASSERT_FALSE(s.strip.uniform());
  s.rgb().setColor(Color::Off);
  s.run(100);
  TEST_ASSERT_FALSE(s.strip.powered);
}

void test_dark_during_an_update() {
  Setup s;
  s.rgb().setColor(Color::Yellow);
  s.run(100);
  s.bar.setEnabled(false);
  s.run(100);
  TEST_ASSERT_FALSE(s.strip.powered);
  s.bar.setEnabled(true);
  s.run(100);
  TEST_ASSERT_EQUAL(kLedLimit, s.strip.frame[0].red);
}

void test_missing_supply_and_busy_output() {
  Setup s;
  s.strip.hasSupply = false;  // the battery is empty
  s.rgb().setColor(Color::Red);
  s.run(3000);
  TEST_ASSERT_EQUAL(0, s.strip.writes);
  TEST_ASSERT_INT_WITHIN(1, 3, s.bar.failures());  // not in every tick
  s.strip.hasSupply = true;
  s.run(1100);
  TEST_ASSERT_FALSE(s.strip.dark());
  s.strip.busy = true;
  s.rgb().setColor(Color::Green);
  s.run(20);
  TEST_ASSERT_EQUAL(0, s.strip.frame[0].green);
  s.strip.busy = false;
  s.run(10);
  TEST_ASSERT_EQUAL(kLedLimit, s.strip.frame[0].green);
}

class NoPrompt : public selftest::Prompt {
 public:
  bool hasTouch() const override { return true; }
  void showTarget(const selftest::Rect&) override {}
  void showQuestion(selftest::Question question) override {
    asked = question == selftest::Question::SeenLeds;
  }
  void showInstruction(selftest::Instruction, int) override {}
  void clear() override {}
  bool takeTouch(selftest::Point&) override { return false; }
  selftest::Answer takeAnswer() override { return answer; }
  selftest::Answer answer = selftest::Answer::None;
  bool asked = false;
};

void test_self_test() {
  Setup s;
  s.bar.setEnabled(false);  // like the app
  NoPrompt prompt;
  LedOutputStep output(s.bar);
  SeenLedsStep seen(s.bar, 60000);
  selftest::Step* const steps[] = {&output, &seen};
  const selftest::Suite suite = {"leds", steps, 2};
  selftest::Runner runner(&suite, 1, prompt);
  const auto run = [&](uint32_t ms) {
    for (uint32_t passed = 0; passed < ms; passed += 10) {
      s.run(10);
      runner.tick(s.nowMs);
    }
  };
  runner.start(s.nowMs);
  run(500);
  TEST_ASSERT_EQUAL(kLedLimit, s.strip.frame[0].red);
  run(1000);
  TEST_ASSERT_EQUAL(kLedLimit, s.strip.frame[0].green);
  run(5500);
  TEST_ASSERT_TRUE(prompt.asked);
  TEST_ASSERT_TRUE(s.strip.powered);  // goes on while the question is shown
  prompt.answer = selftest::Answer::Yes;
  run(200);
  TEST_ASSERT_TRUE_MESSAGE(runner.passed(), output.detail());
  TEST_ASSERT_FALSE(s.strip.powered);

  prompt.answer = selftest::Answer::None;
  s.strip.hasSupply = false;
  runner.start(s.nowMs);
  run(7000);
  TEST_ASSERT_EQUAL(1, runner.failCount());
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_registry);
  RUN_TEST(test_supply_only_while_it_shines);
  RUN_TEST(test_steady_color_is_only_repeated);
  RUN_TEST(test_never_brighter_than_the_limit);
  RUN_TEST(test_blink);
  RUN_TEST(test_pulse_never_goes_out);
  RUN_TEST(test_chase_runs_on_both_sides);
  RUN_TEST(test_rainbow);
  RUN_TEST(test_dark_during_an_update);
  RUN_TEST(test_missing_supply_and_busy_output);
  RUN_TEST(test_self_test);
  return UNITY_END();
}
