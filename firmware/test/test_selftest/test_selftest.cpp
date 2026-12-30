#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/log.h"
#include "selftest/self_test.h"

using namespace lpu;
using namespace lpu::selftest;

namespace {

class FakePrompt : public Prompt {
 public:
  bool hasTouch() const override { return touchPanel; }
  void showTarget(const Rect&) override { ++targets; }
  void showQuestion(Question) override { ++questions; }
  void showInstruction(Instruction, int) override {}
  void clear() override { ++clears; }
  bool takeTouch(Point& point) override {
    if (!touched) return false;
    touched = false;
    point = touch;
    return true;
  }
  Answer takeAnswer() override {
    const Answer taken = answer;
    answer = Answer::None;
    return taken;
  }
  void touchAt(int x, int y) {
    touch = {static_cast<int16_t>(x), static_cast<int16_t>(y)};
    touched = true;
  }

  bool touchPanel = true;
  bool touched = false;
  Point touch = {0, 0};
  Answer answer = Answer::None;
  int targets = 0;
  int questions = 0;
  int clears = 0;
};

class LogLines : public LogSink {
 public:
  void write(const LogRecord& record) override { lines.push_back(record.text); }
  std::vector<std::string> lines;
};

Status pass(Step& step) {
  step.setDetail("value %d", 7);
  return Status::Pass;
}
Status fail(Step& step) {
  step.setDetail("too low");
  return Status::Fail;
}
Status skip(Step&) { return Status::Skip; }

constexpr Rect kTarget = {100, 50, 60, 60};

void runUntilFinished(Runner& runner, uint32_t& now) {
  for (int i = 0; i < 100 && !runner.finished(); ++i) runner.tick(now += 10);
}

void test_automatic_run_and_log_protocol() {
  FakePrompt prompt;
  LogLines log;
  Logger::instance().addSink(log);
  CheckStep a("heap", pass);
  CheckStep b("touchic", skip);
  Step* steps[] = {&a, &b};
  const Suite suite = {"test", steps, 2};
  Runner runner(&suite, 1, prompt);
  uint32_t now = 0;
  runner.start(now);
  TEST_ASSERT_TRUE(runner.running());
  runUntilFinished(runner, now);
  Logger::instance().removeSink(log);

  TEST_ASSERT_TRUE(runner.passed());
  TEST_ASSERT_FALSE(runner.running());
  const std::vector<std::string> expected = {"START test, 2 steps", "PASS heap: value 7",
                                             "SKIP touchic: ", "RESULT PASS pass=1 fail=0 skip=1"};
  TEST_ASSERT_TRUE(expected == log.lines);
}

void test_one_failure_fails_the_run() {
  FakePrompt prompt;
  CheckStep a("bad", fail);
  CheckStep b("good", pass);
  Step* steps[] = {&a, &b};
  const Suite suite = {"test", steps, 2};
  Runner runner(&suite, 1, prompt);
  uint32_t now = 0;
  runner.start(now);
  runUntilFinished(runner, now);
  TEST_ASSERT_TRUE(runner.finished());
  TEST_ASSERT_FALSE(runner.passed());

  char report[200];
  const size_t length = runner.report(report, sizeof(report));
  TEST_ASSERT_EQUAL_STRING(
      "FAIL bad: too low\nPASS good: value 7\nRESULT FAIL pass=1 fail=1 skip=0\n", report);
  TEST_ASSERT_EQUAL(strlen(report), length);

  char tiny[10];
  TEST_ASSERT_EQUAL(9, runner.report(tiny, sizeof(tiny)));
  TEST_ASSERT_EQUAL_STRING("FAIL bad:", tiny);
}

void test_all_skipped_is_not_a_pass() {
  FakePrompt prompt;
  CheckStep a("x", skip);
  Step* steps[] = {&a};
  const Suite suite = {"test", steps, 1};
  Runner runner(&suite, 1, prompt);
  uint32_t now = 0;
  runner.start(now);
  runUntilFinished(runner, now);
  TEST_ASSERT_FALSE(runner.passed());
}

// Runs a single touch step; `touches` are applied one per tick.
Status runTouch(const std::vector<Point>& touches, FakePrompt& prompt) {
  TouchTargetStep step("corner", kTarget, 1000);
  Step* steps[] = {&step};
  const Suite suite = {"test", steps, 1};
  Runner runner(&suite, 1, prompt);
  prompt.touchAt(110, 60);  // left over from before, must be ignored
  uint32_t now = 0;
  runner.start(now);
  runner.tick(now += 10);
  for (const Point& point : touches) {
    prompt.touchAt(point.x, point.y);
    runner.tick(now += 10);
  }
  runUntilFinished(runner, now);
  return runner.finished() ? runner.status(0) : Status::Running;
}

void test_touch_target() {
  FakePrompt prompt;
  TEST_ASSERT_TRUE(runTouch({{100, 50}}, prompt) == Status::Pass);
  TEST_ASSERT_TRUE(runTouch({{159, 109}}, prompt) == Status::Pass);
  TEST_ASSERT_TRUE(runTouch({{160, 60}, {110, 110}, {120, 70}}, prompt) == Status::Pass);
  TEST_ASSERT_TRUE(runTouch({{160, 60}, {160, 60}, {160, 60}}, prompt) == Status::Fail);
  prompt.touchPanel = false;
  TEST_ASSERT_TRUE(runTouch({}, prompt) == Status::Skip);
}

void test_timeout_fails() {
  FakePrompt prompt;
  QuestionStep step("display", Question::DisplayOk, 500);
  Step* steps[] = {&step};
  const Suite suite = {"test", steps, 1};
  Runner runner(&suite, 1, prompt);
  runner.start(0);
  runner.tick(10);
  runner.tick(509);
  TEST_ASSERT_TRUE(runner.running());
  runner.tick(510);
  TEST_ASSERT_TRUE(runner.status(0) == Status::Fail);
  TEST_ASSERT_EQUAL_STRING("timeout", step.detail());
}

void test_manual_steps_can_be_skipped() {
  FakePrompt prompt;
  CheckStep automatic("auto", pass);
  QuestionStep question("picture", Question::DisplayOk, 500);
  TouchTargetStep corner("corner", kTarget, 500);
  Step* steps[] = {&question, &corner, &automatic};
  const Suite suite = {"test", steps, 3};
  Runner runner(&suite, 1, prompt);
  uint32_t now = 0;
  RunOptions automaticOnly;
  automaticOnly.skipManual = true;
  runner.start(now, automaticOnly);
  runUntilFinished(runner, now);
  TEST_ASSERT_TRUE(runner.passed());
  TEST_ASSERT_EQUAL(2, runner.skipCount());
  TEST_ASSERT_EQUAL(0, prompt.questions + prompt.targets);

  // Nobody answers the first one: that fails, but the others are not waited for.
  runner.start(now);
  runUntilFinished(runner, now);
  TEST_ASSERT_FALSE(runner.passed());
  TEST_ASSERT_EQUAL(1, runner.failCount());
  TEST_ASSERT_EQUAL(1, runner.skipCount());
  TEST_ASSERT_EQUAL(0, prompt.targets);
}

void test_question_and_restart() {
  FakePrompt prompt;
  QuestionStep step("display", Question::DisplayOk, 500);
  Step* steps[] = {&step};
  const Suite suite = {"test", steps, 1};
  Runner runner(&suite, 1, prompt);
  prompt.answer = Answer::Yes;  // stale
  uint32_t now = 0;
  runner.start(now);
  runner.tick(now += 10);
  runner.tick(now += 10);
  TEST_ASSERT_TRUE(runner.running());
  prompt.answer = Answer::No;
  runUntilFinished(runner, now);
  TEST_ASSERT_FALSE(runner.passed());

  runner.start(now);
  runner.tick(now += 10);
  prompt.answer = Answer::Yes;
  runUntilFinished(runner, now);
  TEST_ASSERT_TRUE(runner.passed());
  TEST_ASSERT_EQUAL(0, runner.failCount());
  TEST_ASSERT_EQUAL(2, prompt.questions);
}

// Like a motor: must be switched off whatever happens.
class RunningStep : public Step {
 public:
  explicit RunningStep(const char* id) : Step(id, 500) {}
  Status begin(Prompt&, uint32_t) override {
    ++begun;
    return Status::Running;
  }
  Status poll(Prompt&, uint32_t) override { return result; }
  void end() override { ++ended; }
  Status result = Status::Running;
  int begun = 0;
  int ended = 0;
};

void test_every_begun_step_is_ended_once() {
  FakePrompt prompt;
  RunningStep step("motor");
  Step* steps[] = {&step};
  const Suite suite = {"test", steps, 1};
  Runner runner(&suite, 1, prompt);
  uint32_t now = 0;
  runner.start(now);
  runner.start(now);  // nothing has begun yet
  TEST_ASSERT_EQUAL(0, step.ended);
  runner.tick(now += 10);
  runner.start(now);  // in the middle of the step
  TEST_ASSERT_EQUAL(1, step.ended);
  runUntilFinished(runner, now);  // timeout
  TEST_ASSERT_EQUAL(2, step.ended);
  step.result = Status::Pass;
  runner.start(now);
  runUntilFinished(runner, now);
  TEST_ASSERT_EQUAL(3, step.ended);
  TEST_ASSERT_EQUAL(3, step.begun);
}

void test_abort_ends_the_run() {
  FakePrompt prompt;
  RunningStep motor("motor");
  RunningStep next("next");
  Step* steps[] = {&motor, &next};
  const Suite suite = {"test", steps, 2};
  Runner runner(&suite, 1, prompt);
  uint32_t now = 0;
  runner.abort();  // nothing is running
  runner.start(now);
  runner.tick(now += 10);
  TEST_ASSERT_TRUE(runner.running());
  motor.result = Status::Pass;  // too late
  runner.abort();
  runner.tick(now += 10);
  TEST_ASSERT_TRUE(runner.finished());
  TEST_ASSERT_FALSE(runner.passed());
  TEST_ASSERT_TRUE(runner.status(0) == Status::Fail);
  TEST_ASSERT_TRUE(runner.status(1) == Status::Skip);
  TEST_ASSERT_EQUAL(1, motor.ended);
  TEST_ASSERT_EQUAL(0, next.begun);
}

void test_suites_and_groups() {
  FakePrompt prompt;
  CheckStep basic("basic", pass);
  CheckStep keyA("keys-a", fail);
  CheckStep keyB("keys-b", fail);
  CheckStep keyboard("keyboard", pass);
  CheckStep motor("motor-stop", fail);
  Step* first[] = {&basic};
  Step* second[] = {&keyA, &keyB, &keyboard, &motor};
  const Suite suites[] = {{"basic", first, 1}, {"lego", second, 4}};
  Runner runner(suites, 2, prompt);
  TEST_ASSERT_EQUAL(1, runner.findSuite("lego"));
  TEST_ASSERT_EQUAL(2, runner.findSuite("other"));

  uint32_t now = 0;
  RunOptions options;
  options.suite = 1;
  strcpy(options.skipGroups, "motor,keys");
  runner.start(now, options);
  runUntilFinished(runner, now);
  TEST_ASSERT_TRUE(runner.passed());
  TEST_ASSERT_EQUAL(1, runner.passCount());
  TEST_ASSERT_EQUAL(3, runner.skipCount());
  TEST_ASSERT_EQUAL_STRING("passed before", motor.detail());

  runner.start(now);
  runUntilFinished(runner, now);
  TEST_ASSERT_EQUAL(1, runner.stepCount());
  options.suite = 2;
  runner.start(now, options);
  TEST_ASSERT_FALSE(runner.running());
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_automatic_run_and_log_protocol);
  RUN_TEST(test_one_failure_fails_the_run);
  RUN_TEST(test_all_skipped_is_not_a_pass);
  RUN_TEST(test_touch_target);
  RUN_TEST(test_timeout_fails);
  RUN_TEST(test_manual_steps_can_be_skipped);
  RUN_TEST(test_question_and_restart);
  RUN_TEST(test_every_begun_step_is_ended_once);
  RUN_TEST(test_abort_ends_the_run);
  RUN_TEST(test_suites_and_groups);
  return UNITY_END();
}
