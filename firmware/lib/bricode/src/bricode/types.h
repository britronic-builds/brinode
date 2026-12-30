// Public types of the engine, apart from the engine itself.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace bricode {

// Limits of the program format, see docs/program-format.md.
constexpr size_t kMaxProgramBytes = 16384;
constexpr uint8_t kMaxRules = 16;
constexpr uint16_t kMaxSteps = 256;
constexpr uint8_t kMaxDepth = 8;
constexpr uint8_t kMaxDevices = 32;
constexpr uint8_t kMaxArguments = 4;
// One index per nested step and one per branch between them.
constexpr uint8_t kMaxPathLength = 2 * kMaxDepth - 1;
// Highest level this engine executes; the manifest may allow less.
constexpr uint8_t kMaxLevel = 2;

// The codes of the runtime API (docs/runtime-api.md) that the engine itself reports.
enum class ErrorCode : uint8_t {
  None,
  BadJson,
  BadVersion,
  BadField,
  TooLarge,
  TooManyRules,
  TooManySteps,
  TooDeep,
  UnknownOp,
  UnknownTrigger,
  UnknownRole,
  AmbiguousRole,
  MissingCapability,
  UnknownValue,
  OutOfRange,
  DuplicateName,
  UnsupportedLevel,
  Busy,
  Failed,
};

// Name of the code in the runtime API, e.g. "unknown-role"; "" for None.
const char* errorName(ErrorCode code);

// Place of a step: indices from the `do` of the rule, see docs/runtime-api.md.
struct StepPath {
  uint8_t length = 0;
  uint16_t index[kMaxPathLength] = {};
};

// Result of loading a manifest or a program: a code and where the problem is.
struct LoadResult {
  ErrorCode code = ErrorCode::None;
  int16_t device = -1;          // index in the manifest, -1: none
  int16_t rule = -1;            // index in the program, -1: none
  StepPath path;                // empty: the rule or the whole document
  const char* field = nullptr;  // nullptr: none; valid until the next setManifest()

  bool ok() const { return code == ErrorCode::None; }
};

enum class Op : uint8_t {
  MotorRun,     // value: percent, negative = backwards
  MotorStop,    //
  LightSet,     // value: percent
  RgbSet,       // name: colour
  SoundPlay,    // name: sound
  SoundStop,    // only from the engine to the host, on stop
  PositionSet,  // value: position in the unit of the device
  Act,          // name: custom action, args
  StopAll,      // only for Engine::perform(), never reaches the host
};

// Parameter of a custom action. The host receives `text` for colours, otherwise `number`
// (percent, seconds, position, count).
struct Argument {
  const char* name;
  const char* text;  // for Engine::perform() also a symbol such as "slow"; nullptr: number
  float number;
};

// Something a device does. The host always receives resolved values and a device; all texts
// belong to the engine and stay valid until the next setManifest(), `args` only during the
// call.
struct Action {
  Op op;
  const char* dev = nullptr;  // for Engine::perform(): nullptr = the only suitable device
  int32_t value = 0;
  const char* name = nullptr;
  const Argument* args = nullptr;
  uint8_t argCount = 0;

  // Only for Engine::perform(), never set for the host:
  const char* symbol = nullptr;  // "slow", "bright", "left" … instead of `value`
  bool reverse = false;          // `dir` is "rev"
};

// Something a device noticed. The texts are only read during Engine::notify().
struct Event {
  enum class Type : uint8_t { Color, Value, Button, Custom };

  Type type;
  const char* dev;
  const char* name;  // colour, reading, button or custom event
  float value;       // only for readings

  // `color` is a name from the manifest, "none" if no colour is recognised.
  static Event color(const char* dev, const char* color) { return {Type::Color, dev, color, 0}; }
  static Event reading(const char* dev, const char* key, float value) {
    return {Type::Value, dev, key, value};
  }
  static Event button(const char* dev, const char* button) {
    return {Type::Button, dev, button, 0};
  }
  static Event custom(const char* dev, const char* name) { return {Type::Custom, dev, name, 0}; }
};

struct ActiveRule {
  uint8_t rule;
  StepPath path;  // the step the rule is waiting at
};

struct FailedAction {
  const char* dev;
  bool hasRule;  // false: the action came from a stop
  uint8_t rule;
  StepPath path;
};

class Engine;

// View on the run state of an engine; shows the present state at each call.
class RunState {
 public:
  explicit RunState(const Engine& engine) : engine_(engine) {}

  bool running() const;
  // Running rules in program order, each with its present step.
  uint8_t ruleCount() const;
  ActiveRule rule(uint8_t index) const;
  // The latest failed action of each device, in manifest order.
  uint8_t failedCount() const;
  FailedAction failed(uint8_t index) const;

 private:
  const Engine& engine_;
};

// Implemented by the embedding project. Inside the callbacks the engine may be started,
// stopped, notified and given actions; tick() does nothing there, load() and setManifest()
// return Busy.
class Host {
 public:
  // Carries out the action without blocking; false: the device could not be reached.
  virtual bool perform(const Action& action) = 0;
  // Called after every change, not more often than once per tick() and per call that has an
  // effect at once.
  virtual void onRunState(const RunState& state) { (void)state; }

 protected:
  ~Host() = default;
};

}  // namespace bricode
