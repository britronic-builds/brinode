// SPDX-License-Identifier: GPL-3.0-only
#include "engine.h"

#include <string.h>

#include "arena.h"
#include "json.h"
#include "values.h"

namespace bricode {

using namespace detail;

namespace {

// Passes of a `repeat` begin at least this far apart, so that no loop blocks the device.
constexpr uint32_t kMinPassMs = 100;

constexpr size_t kAlignment = alignof(max_align_t);

// Marks that the engine or a callback of the host is working. While the depth is above zero, the
// engine neither ticks nor loads, and it reports the run state only once at the end.
class DepthGuard {
 public:
  explicit DepthGuard(uint8_t& depth) : depth_(depth) { ++depth_; }
  ~DepthGuard() { --depth_; }
  DepthGuard(const DepthGuard&) = delete;
  DepthGuard& operator=(const DepthGuard&) = delete;

 private:
  uint8_t& depth_;
};

LoadResult failure(ErrorCode code) {
  LoadResult result;
  result.code = code;
  return result;
}

Text toText(const char* text) {
  Text result;
  if (text != nullptr) {
    result.data = text;
    result.size = strlen(text);
  }
  return result;
}

Value textValue(const char* text) {
  Value value;
  if (text != nullptr) {
    value.kind = Value::Kind::Text;
    value.text = toText(text);
  }
  return value;
}

Value numberValue(double number) {
  Value value;
  value.kind = Value::Kind::Number;
  value.number = number;
  return value;
}

// The arguments of an immediate action, in the form the resolver reads.
class ActionArguments : public ArgumentSource {
 public:
  explicit ActionArguments(const Action& action) : action_(action) {}

  Value get(const char* name) const override {
    for (uint8_t i = 0; i < action_.argCount; ++i) {
      const Argument& argument = action_.args[i];
      if (strcmp(argument.name, name) != 0) continue;
      return argument.text != nullptr ? textValue(argument.text) : numberValue(argument.number);
    }
    return Value();
  }

 private:
  const Action& action_;
};

// Index of the item with this name, -1 if there is none.
template <typename T>
int32_t findNamed(const T* items, uint16_t count, const char* name) {
  for (uint16_t i = 0; i < count; ++i) {
    if (strcmp(items[i].name, name) == 0) return i;
  }
  return -1;
}

}  // namespace

const char* errorName(ErrorCode code) {
  switch (code) {
    case ErrorCode::None:
      return "";
    case ErrorCode::BadJson:
      return "bad-json";
    case ErrorCode::BadVersion:
      return "bad-version";
    case ErrorCode::BadField:
      return "bad-field";
    case ErrorCode::TooLarge:
      return "too-large";
    case ErrorCode::TooManyRules:
      return "too-many-rules";
    case ErrorCode::TooManySteps:
      return "too-many-steps";
    case ErrorCode::TooDeep:
      return "too-deep";
    case ErrorCode::UnknownOp:
      return "unknown-op";
    case ErrorCode::UnknownTrigger:
      return "unknown-trigger";
    case ErrorCode::UnknownRole:
      return "unknown-role";
    case ErrorCode::AmbiguousRole:
      return "ambiguous-role";
    case ErrorCode::MissingCapability:
      return "missing-capability";
    case ErrorCode::UnknownValue:
      return "unknown-value";
    case ErrorCode::OutOfRange:
      return "out-of-range";
    case ErrorCode::DuplicateName:
      return "duplicate-name";
    case ErrorCode::UnsupportedLevel:
      return "unsupported-level";
    case ErrorCode::Busy:
      return "busy";
    case ErrorCode::Failed:
      return "failed";
  }
  return "";
}

constexpr uint8_t Engine::kMaxPendingEvents;

Engine::Engine(Host& host, void* memory, size_t size) : host_(host) {
  // The arena needs memory that is aligned for any type; skip the bytes in front of it.
  const uintptr_t start = reinterpret_cast<uintptr_t>(memory);
  padding_ = (kAlignment - start % kAlignment) % kAlignment;
  if (padding_ > size) padding_ = size;
  memory_ = static_cast<uint8_t*>(memory) + padding_;
  size_ = size - padding_;
}

size_t Engine::memoryUsed() const { return padding_ + programEnd_; }

// ------------------------------------------------------------------------------ loading

LoadResult Engine::setManifest(const char* json, size_t length) {
  if (depth_ > 0) return failure(ErrorCode::Busy);
  JsonDocument document;
  const ErrorCode parsed = parseJson(json, length, document);
  if (parsed != ErrorCode::None) return failure(parsed);

  const JsonVariantConst root = document.as<JsonVariantConst>();
  Arena measure(memory_, size_, 0, false);
  Manifest scratch;
  const LoadResult result = loadManifest(root, measure, scratch);
  if (!result.ok()) return result;

  // The document is valid and fits: only now give up what was loaded and write the new one.
  if (running_) stop();
  cancelStart();
  for (uint8_t i = 0; i < manifest_.deviceCount; ++i) clearFailure(i);
  Arena arena(memory_, size_, 0, true);
  Manifest manifest;
  loadManifest(root, arena, manifest);
  manifest_ = manifest;
  program_ = Program();
  manifestEnd_ = programEnd_ = arena.used();
  dropEvents();
  publish();
  return result;
}

LoadResult Engine::load(const char* json, size_t length) {
  if (depth_ > 0) return failure(ErrorCode::Busy);
  if (length > kMaxProgramBytes) return failure(ErrorCode::TooLarge);
  JsonDocument document;
  const ErrorCode parsed = parseJson(json, length, document);
  if (parsed != ErrorCode::None) return failure(parsed);

  const JsonVariantConst root = document.as<JsonVariantConst>();
  // The program is stored behind the manifest. First pass: check and measure only.
  Arena measure(memory_, size_, manifestEnd_, false);
  Program scratch;
  const LoadResult result = loadProgram(root, manifest_, measure, scratch);
  if (!result.ok()) return result;

  if (running_) stop();
  cancelStart();
  // These failures name steps of the old program.
  for (uint8_t i = 0; i < manifest_.deviceCount; ++i) {
    if (manifest_.states[i].failure == Failure::Step) clearFailure(i);
  }
  Arena arena(memory_, size_, manifestEnd_, true);
  Program program;
  loadProgram(root, manifest_, arena, program);
  program_ = program;
  programEnd_ = arena.used();
  publish();
  return result;
}

// ------------------------------------------------------------------------ start and stop

void Engine::start() {
  if (!program_.loaded) return;
  // The rules begin in the next tick(), so that the host is never called back from start().
  if (running_) halt();
  dropEvents();
  for (uint8_t i = 0; i < manifest_.deviceCount; ++i) clearFailure(i);
  ++generation_;
  running_ = true;
  startPending_ = true;
  changed_ = true;
  publish();
}

void Engine::stop() {
  halt();
  publish();
}

// Before the program is replaced: a callback of the preceding stop may have started it again.
void Engine::cancelStart() {
  if (!running_) return;
  running_ = false;
  startPending_ = false;
  changed_ = true;
  dropEvents();
}

// Ends all rules and puts motors, sounds and positions into their safe state.
void Engine::halt() {
  if (halting_) return;  // the host calls stop() while it is being stopped
  halting_ = true;
  const DepthGuard guard(depth_);
  ++generation_;
  if (running_) changed_ = true;
  running_ = false;
  startPending_ = false;
  for (uint8_t i = 0; i < program_.ruleCount; ++i) program_.states[i].phase = Phase::Idle;
  dropEvents();

  for (uint8_t i = 0; i < manifest_.deviceCount; ++i) {
    const Device& device = manifest_.devices[i];
    Step step;
    step.device = i;
    if ((device.caps & kMotor) != 0) {
      step.type = StepType::MotorStop;
      execute(step, nullptr, 0, kNone16);
    }
    if ((device.caps & kSound) != 0) {
      step.type = StepType::SoundStop;
      execute(step, nullptr, 0, kNone16);
    }
    if ((device.caps & kPosition) != 0 && device.positions.safe >= 0) {
      step.type = StepType::PositionSet;
      step.value = device.positions.values[device.positions.safe];
      execute(step, nullptr, 0, kNone16);
    }
  }
  halting_ = false;
}

// A program ends when no rule runs and none can be started any more.
void Engine::finishIfDone() {
  if (!running_ || startPending_ || program_.hasTriggers) return;
  for (uint8_t i = 0; i < program_.ruleCount; ++i) {
    if (program_.states[i].phase != Phase::Idle) return;
  }
  running_ = false;
  changed_ = true;
  dropEvents();
}

// ------------------------------------------------------------------------------- running

// One round: start rules, hand the waiting events to them, then continue every rule whose
// waiting time is over. Each loop ends early if the host stopped or restarted the program in a
// callback, which changes the generation.
void Engine::tick(uint32_t nowMs) {
  if (depth_ > 0) return;
  now_ = nowMs;
  if (running_) {
    const DepthGuard guard(depth_);
    const uint32_t generation = generation_;
    // Events that the host reports from now on wait for the next tick.
    const uint8_t waiting = eventCount_;
    if (startPending_) {
      startPending_ = false;
      for (uint8_t i = 0; i < program_.ruleCount && generation == generation_; ++i) {
        if (program_.rules[i].trigger == TriggerType::Start) begin(i);
      }
    }
    for (uint8_t left = waiting; left > 0 && generation == generation_; --left) {
      const Signal signal = events_[firstEvent_];
      firstEvent_ = static_cast<uint8_t>((firstEvent_ + 1) % kMaxPendingEvents);
      --eventCount_;
      handle(signal);
    }
    if (generation == generation_ && missedEvents_ && eventCount_ == 0) dropEvents();
    for (uint8_t i = 0; i < program_.ruleCount && generation == generation_; ++i) {
      RuleState& state = program_.states[i];
      if (state.phase == Phase::Waiting) {
        const Step& step = program_.steps[state.step];
        if (now_ - state.since < static_cast<uint32_t>(step.value)) continue;
        state.step = step.end;
        release(i);
      } else if (state.phase == Phase::NextPass) {
        if (now_ - state.since < kMinPassMs) continue;
      } else if (state.phase != Phase::Holding) {
        continue;
      }
      run(i);
    }
    finishIfDone();
  }
  publish();
}

// Starts a rule from its first step, also if it is running already.
void Engine::begin(uint8_t rule) {
  RuleState& state = program_.states[rule];
  state.step = program_.rules[rule].first;
  state.loop = kNone16;
  release(rule);
  run(rule);
}

// Whether an earlier command of the rule has to stay a little longer before `next`, nullptr: before
// the rule ends.
bool Engine::mustHold(uint8_t rule, const Step* next) const {
  for (uint16_t i = program_.rules[rule].firstHold; i < program_.rules[rule].endHold; ++i) {
    const Hold& hold = program_.holds[i];
    if (now_ - hold.since >= hold.tenths * 100u) continue;
    if (next == nullptr) {
      // The host may end custom actions with the program. Everything else stays as it is.
      if (hold.custom) return true;
    } else if (endingEvent(*next) != kNone16) {
      // It interrupts whatever is going on, perhaps also on other devices.
      return true;
    } else if (hold.device == next->device &&
               hold.property == propertyOf(*next, manifest_.devices[next->device])) {
      return true;
    }
  }
  return false;
}

// Notes that a command was carried out.
void Engine::hold(uint8_t rule, uint16_t number) {
  program_.states[rule].last = number;
  const Step& step = program_.steps[number];
  const Device& device = manifest_.devices[step.device];
  const Property property = propertyOf(step, device);
  for (uint16_t i = program_.rules[rule].firstHold; i < program_.rules[rule].endHold; ++i) {
    Hold& hold = program_.holds[i];
    if (hold.device != step.device || hold.property != property) continue;
    hold.since = now_;
    hold.custom = step.type == StepType::Act;
    hold.tenths = hold.custom ? device.actions[step.act.action].hold
                              : device.holds[static_cast<uint8_t>(property)];
    return;
  }
}

// The program itself has let time pass, or the rule begins: nothing has to stay any longer.
void Engine::release(uint8_t rule) {
  for (uint16_t i = program_.rules[rule].firstHold; i < program_.rules[rule].endHold; ++i) {
    program_.holds[i].tenths = 0;
  }
}

// Executes steps until one needs time or the rule ends.
void Engine::run(uint8_t rule) {
  RuleState& state = program_.states[rule];
  const uint32_t generation = generation_;
  state.phase = Phase::Running;
  while (true) {
    const uint16_t end = state.loop == kNone16
                             ? program_.rules[rule].end
                             : program_.steps[program_.loops[state.loop].step].end;
    if (state.step == end) {
      if (state.loop == kNone16) {
        state.phase = mustHold(rule, nullptr) ? Phase::Holding : Phase::Idle;
        return;
      }
      if (!nextPass(state)) return;
      continue;
    }

    const uint16_t number = state.step;
    const Step& step = program_.steps[number];
    switch (step.type) {
      case StepType::Wait:
        state.phase = Phase::Waiting;
        state.since = now_;
        return;
      case StepType::WaitUntil: {
        const bool near = manifest_.states[step.device].seen.proximity == Proximity::Near;
        if ((step.until.trigger == TriggerType::Near && near) ||
            (step.until.trigger == TriggerType::Far && !near)) {
          release(rule);
          break;
        }
        state.phase = Phase::Until;
        return;
      }
      case StepType::Repeat: {
        Loop& loop = program_.loops[step.loop];
        loop.passStart = now_;
        loop.remaining = static_cast<uint8_t>(step.count - 1);
        state.loop = step.loop;
        state.step = number + 1;
        continue;
      }
      case StepType::StopAll:
        halt();
        return;
      default: {
        if (mustHold(rule, &step)) {
          state.phase = Phase::Holding;
          return;
        }
        const bool done =
            execute(step, step.type == StepType::Act ? program_.args + step.act.args : nullptr,
                    rule, number);
        // The host may have stopped or restarted the program.
        if (generation != generation_) return;
        if (done) hold(rule, number);
        // An action that failed will not report its end either.
        if (done && endingEvent(step) != kNone16) {
          state.phase = Phase::Until;
          return;
        }
      }
    }
    state.step = step.end;
  }
}

// At the end of a `repeat`: goes on behind it or with the next pass. False: that has to wait.
bool Engine::nextPass(RuleState& state) {
  Loop& loop = program_.loops[state.loop];
  const Step& step = program_.steps[loop.step];
  if (step.count != 0 && loop.remaining == 0) {
    state.step = step.end;
    state.loop = loop.outer;
    return true;
  }
  if (now_ - loop.passStart < kMinPassMs) {
    state.phase = Phase::NextPass;
    state.since = loop.passStart;
    return false;
  }
  if (step.count != 0) --loop.remaining;
  loop.passStart = now_;
  state.step = loop.step + 1;
  return true;
}

// -------------------------------------------------------------------------------- events

// Looks up the names of an event. Sensor events only count if they change what was reported
// before, so a sensor that repeats its value does not restart rules.
void Engine::notify(const Event& event) {
  if (event.dev == nullptr || event.name == nullptr) return;
  Signal signal;
  while (signal.device < manifest_.deviceCount &&
         strcmp(manifest_.devices[signal.device].role, event.dev) != 0) {
    ++signal.device;
  }
  if (signal.device == manifest_.deviceCount) return;
  const Device& device = manifest_.devices[signal.device];
  SensorState& reported = manifest_.states[signal.device].reported;

  switch (event.type) {
    case Event::Type::Color: {
      if ((device.caps & kColorSensor) == 0) return;
      const int32_t index = device.sensorColors.find(event.name, strlen(event.name));
      signal.type = TriggerType::Color;
      signal.index = index < 0 ? kColorOther : static_cast<uint16_t>(index);
      if (signal.index == reported.color) return;
      reported.color = signal.index;
      break;
    }
    case Event::Type::Value: {
      if ((device.caps & kDistanceSensor) == 0 || strcmp(event.name, "distance") != 0 ||
          event.value != event.value) {  // not a number
        return;
      }
      // Between the two limits the state stays as it is (hysteresis).
      Proximity proximity = reported.proximity;
      if (event.value <= device.nearLimit) {
        proximity = Proximity::Near;
      } else if (event.value > device.farLimit || proximity == Proximity::Unknown) {
        proximity = Proximity::Far;
      }
      if (proximity == reported.proximity) return;
      reported.proximity = proximity;
      signal.type = proximity == Proximity::Near ? TriggerType::Near : TriggerType::Far;
      break;
    }
    case Event::Type::Button: {
      if ((device.caps & kButtons) == 0) return;
      const int32_t index = device.buttons.find(event.name, strlen(event.name));
      if (index < 0) return;
      signal.type = TriggerType::Button;
      signal.index = static_cast<uint16_t>(index);
      break;
    }
    case Event::Type::Custom: {
      const int32_t index = findNamed(device.events, device.eventCount, event.name);
      if (index < 0) return;
      signal.type = TriggerType::Custom;
      signal.index = static_cast<uint16_t>(index);
      break;
    }
  }
  enqueue(signal);
}

// Keeps an event for the next tick; without a running program it only updates the sensor state.
void Engine::enqueue(const Signal& signal) {
  if (!running_) {
    apply(signal);
  } else if (missedEvents_ || eventCount_ == kMaxPendingEvents) {
    // The sensor state is brought up to date after the events that did fit.
    missedEvents_ = true;
  } else {
    events_[(firstEvent_ + eventCount_) % kMaxPendingEvents] = signal;
    ++eventCount_;
  }
}

// Forgets the waiting events but keeps what the sensors see.
void Engine::dropEvents() {
  eventCount_ = 0;
  missedEvents_ = false;
  for (uint8_t i = 0; i < manifest_.deviceCount; ++i) {
    manifest_.states[i].seen = manifest_.states[i].reported;
  }
}

// Updates what the rules see of the sensors.
void Engine::apply(const Signal& signal) {
  SensorState& seen = manifest_.states[signal.device].seen;
  if (signal.type == TriggerType::Color) seen.color = signal.index;
  if (signal.type == TriggerType::Near) seen.proximity = Proximity::Near;
  if (signal.type == TriggerType::Far) seen.proximity = Proximity::Far;
}

// The event that ends a custom action, kNone16 if the step takes no time.
uint16_t Engine::endingEvent(const Step& step) const {
  if (step.type != StepType::Act) return kNone16;
  return manifest_.devices[step.device].actions[step.act.action].until;
}

bool Engine::matches(TriggerType type, uint8_t device, uint16_t index, const Signal& signal) const {
  return type == signal.type && device == signal.device && index == signal.index;
}

// Starts the rules this event triggers and continues those that were waiting for it.
void Engine::handle(const Signal& signal) {
  apply(signal);
  const uint32_t generation = generation_;
  for (uint8_t i = 0; i < program_.ruleCount && generation == generation_; ++i) {
    const Rule& rule = program_.rules[i];
    RuleState& state = program_.states[i];
    if (matches(rule.trigger, rule.device, rule.index, signal)) {
      begin(i);
    } else if (state.phase == Phase::Until) {
      const Step& step = program_.steps[state.step];
      const bool over = step.type == StepType::Act
                            ? matches(TriggerType::Custom, step.device, endingEvent(step), signal)
                            : matches(step.until.trigger, step.device, step.until.index, signal);
      if (!over) continue;
      state.step = step.end;
      release(i);
      run(i);
    }
  }
}

// ------------------------------------------------------------------------------- actions

ErrorCode Engine::perform(const Action& action) {
  if (action.op == Op::SoundStop || action.op > Op::StopAll) return ErrorCode::UnknownOp;
  if (action.op == Op::StopAll) {
    stop();
    return ErrorCode::None;
  }

  const ActionArguments arguments(action);
  ActionSource source;
  source.type = static_cast<StepType>(action.op);
  source.dev = textValue(action.dev);
  source.reverse = action.op == Op::MotorRun && action.reverse;
  source.args = &arguments;
  if (action.op == Op::RgbSet || action.op == Op::SoundPlay || action.op == Op::Act) {
    source.value = textValue(action.name);
  } else {
    source.value = action.symbol != nullptr ? textValue(action.symbol) : numberValue(action.value);
  }

  Resolver resolver(manifest_);
  Step step;
  int32_t args[kMaxArguments] = {};
  uint8_t argCount = 0;
  if (!resolver.action(source, step, args, argCount)) return resolver.finding().code;

  const uint32_t generation = generation_;
  bool done = false;
  {
    const DepthGuard guard(depth_);
    done = deliver(step, args);
  }
  if (done) succeeded(step.device, generation);
  publish();
  return done ? ErrorCode::None : ErrorCode::Failed;
}

// False if the host could not do it. An action of a program or, with `number` = kNone16, of a stop.
bool Engine::execute(const Step& step, const int32_t* args, uint8_t rule, uint16_t number) {
  const uint32_t generation = generation_;
  if (deliver(step, args)) {
    succeeded(step.device, generation);
    return true;
  }
  // If the host stopped or restarted the program meanwhile, the step belongs to the past.
  if (number != kNone16 && generation != generation_) return false;
  DeviceState& state = manifest_.states[step.device];
  const Failure failure = number == kNone16 ? Failure::Stop : Failure::Step;
  if (state.failure == failure &&
      (failure == Failure::Stop || (state.failedRule == rule && state.failedStep == number))) {
    return false;
  }
  state.failure = failure;
  state.failedRule = rule;
  state.failedStep = number;
  changed_ = true;
  return false;
}

// `generation` is the one from before the action. If the host stopped the program during the
// action, a failed stop is newer than this success and has to stay visible.
void Engine::succeeded(uint8_t device, uint32_t generation) {
  if (generation != generation_ && manifest_.states[device].failure == Failure::Stop) return;
  clearFailure(device);
}

void Engine::clearFailure(uint8_t device) {
  DeviceState& state = manifest_.states[device];
  if (state.failure == Failure::None) return;
  state.failure = Failure::None;
  changed_ = true;
}

// Translates a step into an action for the host.
bool Engine::deliver(const Step& step, const int32_t* args) {
  const Device& device = manifest_.devices[step.device];
  Argument arguments[kMaxArguments];
  Action action{};
  action.op = static_cast<Op>(step.type);
  action.dev = device.role;
  switch (step.type) {
    case StepType::RgbSet:
      action.name = device.lightColors.at(static_cast<uint16_t>(step.value));
      break;
    case StepType::SoundPlay:
      action.name = device.sounds.at(static_cast<uint16_t>(step.value));
      break;
    case StepType::Act: {
      const CustomAction& custom = device.actions[step.act.action];
      action.name = custom.name;
      action.args = arguments;
      action.argCount = custom.paramCount;
      for (uint8_t i = 0; i < custom.paramCount; ++i) {
        const Param& param = custom.params[i];
        arguments[i].name = param.name;
        arguments[i].text = nullptr;
        arguments[i].number = static_cast<float>(args[i]);
        if (param.type == ParamType::Color) {
          arguments[i].text = param.colors.at(static_cast<uint16_t>(args[i]));
          arguments[i].number = 0;
        } else if (param.type == ParamType::Time) {
          arguments[i].number /= 10;
        }
      }
      break;
    }
    default:
      action.value = step.value;
  }
  return host_.perform(action);
}

// ----------------------------------------------------------------------------- run state

// The step a rule is waiting at, kNone16 if it does not run. While a command has to stay, that is
// the latest action and not the next one.
uint16_t Engine::activeStep(uint8_t rule) const {
  const RuleState& state = program_.states[rule];
  if (!running_ || state.phase == Phase::Idle) return kNone16;
  if (state.phase == Phase::Holding) return state.last;
  return state.phase == Phase::NextPass ? program_.loops[state.loop].step : state.step;
}

// Tells the host if something is different from what it knows.
void Engine::publish() {
  if (depth_ > 0) return;
  for (uint8_t i = 0; i < program_.ruleCount; ++i) {
    const uint16_t step = activeStep(i);
    if (program_.states[i].shown != step) changed_ = true;
    program_.states[i].shown = step;
  }
  if (!changed_) return;
  changed_ = false;
  // What the callback changes is told after the next call.
  const DepthGuard guard(depth_);
  host_.onRunState(RunState(*this));
}

// The path of a step as the runtime API names it: walks from the first step of the rule, skipping
// the steps in front of it and descending into the `repeat` that contains it.
StepPath Engine::pathOf(uint8_t rule, uint16_t step) const {
  StepPath path;
  uint16_t current = program_.rules[rule].first;
  uint16_t index = 0;
  while (path.length < kMaxPathLength) {
    const uint16_t end = program_.steps[current].end;
    if (current != step && step >= end) {
      current = end;
      ++index;
      continue;
    }
    path.index[path.length++] = index;
    if (current == step) break;
    ++current;
    index = 0;
  }
  return path;
}

bool RunState::running() const { return engine_.running_; }

uint8_t RunState::ruleCount() const {
  uint8_t count = 0;
  for (uint8_t i = 0; i < engine_.program_.ruleCount; ++i) {
    if (engine_.activeStep(i) != kNone16) ++count;
  }
  return count;
}

ActiveRule RunState::rule(uint8_t index) const {
  ActiveRule result{};
  for (uint8_t i = 0; i < engine_.program_.ruleCount; ++i) {
    const uint16_t step = engine_.activeStep(i);
    if (step == kNone16 || index-- > 0) continue;
    result.rule = i;
    result.path = engine_.pathOf(i, step);
    break;
  }
  return result;
}

uint8_t RunState::failedCount() const {
  uint8_t count = 0;
  for (uint8_t i = 0; i < engine_.manifest_.deviceCount; ++i) {
    if (engine_.manifest_.states[i].failure != Failure::None) ++count;
  }
  return count;
}

FailedAction RunState::failed(uint8_t index) const {
  FailedAction result{};
  for (uint8_t i = 0; i < engine_.manifest_.deviceCount; ++i) {
    const DeviceState& state = engine_.manifest_.states[i];
    if (state.failure == Failure::None || index-- > 0) continue;
    result.dev = engine_.manifest_.devices[i].role;
    result.hasRule = state.failure == Failure::Step;
    if (result.hasRule) {
      result.rule = state.failedRule;
      result.path = engine_.pathOf(state.failedRule, state.failedStep);
    }
    break;
  }
  return result;
}

}  // namespace bricode
