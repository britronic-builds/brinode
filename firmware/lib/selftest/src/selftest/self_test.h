// Self-test runner: executes the hardware checklist of a work package, judges each
// step itself and only asks a person what no sensor can tell.
//
// Independent of hardware and display. A firmware module provides the steps, a
// Prompt implementation shows targets and questions. Every result is logged as
//   PASS <id>: <detail>
// and the run ends with "RESULT PASS|FAIL ..." for scripts/hw_check.py. The report
// stays available as text (for /diag).
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {
namespace selftest {

enum class Status : uint8_t { Running, Pass, Fail, Skip };
const char* statusName(Status status);  // "PASS", "FAIL", ...

struct Rect {
  int16_t x, y, w, h;
  bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

struct Point {
  int16_t x, y;
};

enum class Answer : uint8_t { None, Yes, No };

// Questions are shown in the language of the user interface, so steps refer to them
// by key.
enum class Question : uint8_t {
  DisplayOk,
  HoldTrain,      // the motor is about to start: train held, ready?
  TrainMoved,     // forwards, backwards, then slowly and fast?
  LightsOk,       // hub green, remote control red?
  TrainReversed,  // forwards, then backwards?
  SameColor,      // hub and remote control?
  TouchBetter,    // than with the firmware before?
  OnBattery,      // USB cable out, device on the table?
  HeardHorn,
  HeardTrain,  // starting, running, and squealing brakes?
  SeenLeds,    // both sides: red, green, blue, white, running light, rainbow?
};

// Something to do that the step notices by itself.
enum class Instruction : uint8_t {
  SwitchOnDevices,  // detail: 1 = hub missing, 2 = remote control missing, 3 = both
  SwitchOnHub,
  PressKey,       // detail: number of the button, see RemoteKey
  PressKeyTimes,  // detail: keyTimes()
  MotorRuns,
  UnplugCable,  // USB
  PlugCable,
  DarkTap,    // the display is about to turn off, then one tap
  Measuring,  // hands off, the display turns off meanwhile
};

// Button and how often it still has to be pressed, in one number.
constexpr int keyTimes(int key, int times) { return times * 16 + key; }
constexpr int keyOf(int detail) { return detail % 16; }
constexpr int timesOf(int detail) { return detail / 16; }

// What the user interface made of one touch while showTapTarget() is on the display. Times as
// in millis().
struct TapOutcome {
  enum class Kind : uint8_t { Click, Scrolled, Beside };
  Kind kind = Kind::Click;
  uint32_t pressMs = 0;  // when the user interface noticed the touch
  bool drawn = false;    // the target was on the display as pressed, at drawnMs
  uint32_t drawnMs = 0;
  // How far beyond the visible edge of the target the finger came down; 0: on it.
  int16_t beyondX = 0;
  int16_t beyondY = 0;
};

// What a step needs from a person. Implemented by the user interface.
class Prompt {
 public:
  virtual ~Prompt() = default;
  virtual bool hasTouch() const = 0;
  virtual void showTarget(const Rect& target) = 0;
  virtual void showQuestion(Question question) = 0;
  virtual void showInstruction(Instruction instruction, int detail) = 0;
  virtual void clear() = 0;
  // Start of a touch since the last call; true at most once per touch.
  virtual bool takeTouch(Point& point) = 0;
  virtual Answer takeAnswer() = 0;
  // A real button on a page that scrolls, like on the screens; for tap `number` of `total`.
  virtual void showTapTarget(const Rect&, int /*number*/, int /*total*/) {}
  // The next touch since then, in order; false if there is none.
  virtual bool takeTap(TapOutcome&) { return false; }
};

class Step {
 public:
  static constexpr size_t kDetailSize = 72;

  Step(const char* id, uint32_t timeoutMs) : id_(id), timeoutMs_(timeoutMs) {}
  virtual ~Step() = default;

  const char* id() const { return id_; }
  uint32_t timeoutMs() const { return timeoutMs_; }
  const char* detail() const { return detail_; }

  // begin() may already decide; poll() is called every tick while Running.
  virtual Status begin(Prompt& prompt, uint32_t nowMs) = 0;
  virtual Status poll(Prompt& prompt, uint32_t nowMs) = 0;
  // Called after every begin(), however the step ended: result, timeout or a new run.
  virtual void end() {}

  // Waits for someone in front of the display.
  virtual bool needsPerson() const { return false; }

  void setDetail(const char* format, ...) __attribute__((format(printf, 2, 3)));

 private:
  const char* id_;
  uint32_t timeoutMs_;
  char detail_[kDetailSize] = "";
};

// A measurement that is decided at once.
class CheckStep : public Step {
 public:
  using Check = Status (*)(Step& step);
  CheckStep(const char* id, Check check) : Step(id, 0), check_(check) {}
  Status begin(Prompt& prompt, uint32_t nowMs) override;
  Status poll(Prompt& prompt, uint32_t nowMs) override;

 private:
  Check check_;
};

// Shows a target and checks that the touch lands on it. Skipped without touch.
class TouchTargetStep : public Step {
 public:
  static constexpr int kMaxMisses = 2;  // a third touch beside the target fails

  TouchTargetStep(const char* id, const Rect& target, uint32_t timeoutMs)
      : Step(id, timeoutMs), target_(target) {}
  Status begin(Prompt& prompt, uint32_t nowMs) override;
  Status poll(Prompt& prompt, uint32_t nowMs) override;
  bool needsPerson() const override { return true; }

 private:
  Rect target_;
  int misses_ = 0;
};

// Yes/no question to the person in front of the display.
class QuestionStep : public Step {
 public:
  QuestionStep(const char* id, Question question, uint32_t timeoutMs)
      : Step(id, timeoutMs), question_(question) {}
  Status begin(Prompt& prompt, uint32_t nowMs) override;
  Status poll(Prompt& prompt, uint32_t nowMs) override;
  bool needsPerson() const override { return true; }

 private:
  Question question_;
};

// A checklist that is run as a whole.
struct Suite {
  const char* name;
  Step* const* steps;
  size_t count;
};

struct RunOptions {
  size_t suite = 0;
  // Leaves out all steps that need a person. They are also left out once a person did not
  // react.
  bool skipManual = false;
  // Groups to leave out because they passed before, separated by commas. The group is the
  // part of the step ID before the first hyphen: "motor" stands for "motor-forward" etc.
  char skipGroups[64] = "";
};

class Runner {
 public:
  static constexpr size_t kMaxSteps = 48;

  // Everything passed here must outlive the runner.
  Runner(const Suite* suites, size_t suiteCount, Prompt& prompt);

  // Starts from the first step; restarts if a run is active.
  void start(uint32_t nowMs, const RunOptions& options = RunOptions());
  void tick(uint32_t nowMs);
  // Ends the run with the next tick(), before any step can do anything else: the present step
  // fails, the others are left out.
  void abort() { abortRequested_ = running_; }

  size_t suiteCount() const { return suiteCount_; }
  // Number of the suite with this name, or suiteCount().
  size_t findSuite(const char* name) const;
  const RunOptions& options() const { return options_; }

  bool running() const { return running_; }
  bool finished() const { return finished_; }
  bool passed() const { return finished_ && failCount_ == 0 && passCount_ > 0; }

  // Of the suite that was started last.
  size_t stepCount() const { return count_; }
  size_t currentStep() const { return current_; }
  Step& step(size_t index) const { return *steps_[index]; }
  Status status(size_t index) const { return status_[index]; }
  size_t passCount() const { return passCount_; }
  size_t failCount() const { return failCount_; }
  size_t skipCount() const { return skipCount_; }

  // One line per step plus the result. Returns the length, cut off at outSize - 1.
  size_t report(char* out, size_t outSize) const;

 private:
  void beginStep(uint32_t nowMs);
  void finishStep(Status status);
  void abortSteps();

  bool isSkipped(const Step& step) const;

  const Suite* suites_;
  size_t suiteCount_;
  Prompt& prompt_;
  RunOptions options_;
  Step* const* steps_ = nullptr;
  size_t count_ = 0;
  Status status_[kMaxSteps] = {};
  size_t current_ = 0;
  uint32_t stepStartMs_ = 0;
  bool running_ = false;
  bool finished_ = false;
  bool stepActive_ = false;
  bool abortRequested_ = false;
  size_t passCount_ = 0;
  size_t failCount_ = 0;
  size_t skipCount_ = 0;
};

}  // namespace selftest
}  // namespace lpu
