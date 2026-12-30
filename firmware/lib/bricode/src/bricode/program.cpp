// Checks a program against the manifest and brings it into its compact form.
// SPDX-License-Identifier: GPL-3.0-only
#include <string.h>

#include "json.h"
#include "values.h"

namespace bricode {
namespace detail {

namespace {

struct OpName {
  const char* name;
  StepType type;
  const char* valueField;  // field with the only value of an action, nullptr: none
};

const OpName kOps[] = {
    {"motor.run", StepType::MotorRun, "speed"},
    {"motor.stop", StepType::MotorStop, nullptr},
    {"light.set", StepType::LightSet, "level"},
    {"rgb.set", StepType::RgbSet, "color"},
    {"sound.play", StepType::SoundPlay, "sound"},
    {"position.set", StepType::PositionSet, "pos"},
    {"act", StepType::Act, "name"},
    {"stop.all", StepType::StopAll, nullptr},
    {"wait", StepType::Wait, nullptr},
    {"wait.until", StepType::WaitUntil, nullptr},
    {"repeat", StepType::Repeat, nullptr},
};

// Valid, but this engine stops at level 2. Their fields are not looked at.
const char* const kLevel3Ops[] = {"if", "var.set", "var.change", "send"};

Value toValue(JsonVariantConst source) {
  Value value;
  if (!present(source)) return value;
  if (source.is<JsonString>()) {
    const JsonString text = source.as<JsonString>();
    value.kind = Value::Kind::Text;
    value.text = {text.c_str(), text.size()};
  } else if (source.is<double>()) {
    value.kind = Value::Kind::Number;
    value.number = source.as<double>();
  } else if (source.is<JsonObjectConst>()) {
    value.kind = Value::Kind::Expression;
  } else {
    value.kind = Value::Kind::Other;
  }
  return value;
}

class JsonArguments : public ArgumentSource {
 public:
  explicit JsonArguments(JsonObjectConst args) : args_(args) {}
  Value get(const char* name) const override { return toValue(args_[name]); }

 private:
  JsonObjectConst args_;
};

struct Counts {
  uint16_t steps = 0;
  uint16_t loops = 0;
  uint16_t args = 0;
  uint16_t holds = 0;
};

// Arrays to fill; all nullptr while only checking and counting.
struct Target {
  Rule* rules = nullptr;
  Step* steps = nullptr;
  Loop* loops = nullptr;
  int32_t* args = nullptr;
  Hold* holds = nullptr;
};

class ProgramLoader {
 public:
  ProgramLoader(const Manifest& manifest, const Target& target)
      : manifest_(manifest), resolver_(manifest), target_(target) {}

  LoadResult load(JsonVariantConst root) {
    if (program(root)) {
      const uint8_t limit = manifest_.maxLevel < kMaxLevel ? manifest_.maxLevel : kMaxLevel;
      if (level_ > limit) {
        at_ = levelAt_;
        at_.code = ErrorCode::UnsupportedLevel;
      } else {
        at_ = LoadResult();
      }
    }
    return at_;
  }

  const Counts& counts() const { return counts_; }
  bool hasTriggers() const { return hasTriggers_; }

 private:
  bool fail(ErrorCode code, const char* field) {
    at_.code = code;
    at_.field = field;
    return false;
  }

  // Remembers the first element that needs the highest level.
  void need(uint8_t level, const char* field) {
    if (level <= level_) return;
    level_ = level;
    levelAt_ = at_;
    levelAt_.field = field;
  }

  // Takes over what the resolver found. `field`: where it does not name one itself, or for
  // conditions, whose fields belong to `until`.
  bool take(bool ok, const char* field) {
    const Finding finding = resolver_.finding();
    resolver_.reset();
    const char* place = finding.field != nullptr ? finding.field : field;
    if (!ok) return fail(finding.code, place);
    need(finding.level, place);
    return true;
  }

  bool program(JsonVariantConst root) {
    if (!root.is<JsonObjectConst>()) return fail(ErrorCode::BadField, nullptr);
    if (!isVersion(root["v"])) return fail(ErrorCode::BadVersion, "v");
    if (present(root["name"]) && !isText(root["name"], 40)) {
      return fail(ErrorCode::BadField, "name");
    }
    if (!root["rules"].is<JsonArrayConst>()) return fail(ErrorCode::BadField, "rules");
    const JsonArrayConst rules = root["rules"].as<JsonArrayConst>();
    if (rules.size() > kMaxRules) {
      at_.rule = kMaxRules;
      return fail(ErrorCode::TooManyRules, nullptr);
    }
    uint8_t index = 0;
    for (JsonVariantConst item : rules) {
      at_.rule = index;
      at_.path.length = 0;
      if (!rule(item, index)) return false;
      ++index;
    }
    return true;
  }

  bool rule(JsonVariantConst item, uint8_t index) {
    if (!item.is<JsonObjectConst>()) return fail(ErrorCode::BadField, nullptr);
    if (index > 0) need(2, nullptr);

    Rule rule;
    if (!trigger(item["when"], "when", false, rule.trigger, rule.device, rule.index)) return false;
    if (rule.trigger != TriggerType::Start) hasTriggers_ = true;

    const JsonVariantConst mode = item["mode"];
    if (mode == "ignore" || mode == "queue") {
      need(3, "mode");
    } else if (present(mode) && mode != "restart") {
      return fail(ErrorCode::BadField, "mode");
    }

    rule.first = counts_.steps;
    rule.firstHold = counts_.holds;
    memset(changed_, 0, sizeof(changed_));
    if (!sequence(item["do"], kNone16, true)) return false;
    rule.end = counts_.steps;
    rule.endHold = counts_.holds;
    if (target_.rules != nullptr) target_.rules[index] = rule;
    return true;
  }

  // `field` is "when" or "until", `waiting` tells them apart.
  bool trigger(JsonVariantConst node, const char* field, bool waiting, TriggerType& type,
               uint8_t& device, uint16_t& index) {
    const JsonVariantConst name = node["type"];
    if (!name.is<JsonString>()) return fail(ErrorCode::BadField, field);
    if (name == "start" || name == "timer") {
      if (waiting) return fail(ErrorCode::BadField, field);
      type = TriggerType::Start;
      if (name == "timer") need(3, field);
      return true;
    }
    if (name == "message") {
      need(3, field);
      return true;
    }

    const Value dev = toValue(node["dev"]);
    Capability cap;
    if (name == "color") {
      type = TriggerType::Color;
      cap = kColorSensor;
    } else if (name == "near" || name == "far") {
      type = name == "near" ? TriggerType::Near : TriggerType::Far;
      cap = kDistanceSensor;
    } else if (name == "button") {
      type = TriggerType::Button;
      cap = kButtons;
    } else if (name == "event") {
      type = TriggerType::Custom;
      cap = kCustom;
    } else {
      return fail(ErrorCode::UnknownTrigger, field);
    }
    need(2, field);

    const Value eventName = toValue(node["name"]);
    const Resolver::Lookup lookup =
        cap == kCustom ? Resolver::Lookup::Event : Resolver::Lookup::Capability;
    if (!take(resolver_.device(dev, cap, lookup, eventName.text, device), field)) return false;
    const Device& found = manifest_.devices[device];
    int32_t choice = 0;
    bool ok = true;
    if (type == TriggerType::Color) {
      ok = resolver_.choice(toValue(node["color"]), found.sensorColors, "color", choice);
      index = static_cast<uint16_t>(choice);
    } else if (type == TriggerType::Button) {
      ok = resolver_.choice(toValue(node["button"]), found.buttons, "button", choice);
      index = static_cast<uint16_t>(choice);
    } else if (type == TriggerType::Custom) {
      ok = resolver_.event(eventName, found, index);
    }
    return take(ok, field);
  }

  // `loop`: the innermost `repeat` around the steps.
  bool sequence(JsonVariantConst list, uint16_t loop, bool top) {
    if (!list.is<JsonArrayConst>()) return fail(ErrorCode::BadField, "do");
    const JsonArrayConst steps = list.as<JsonArrayConst>();
    const bool alone = top && steps.size() == 1;
    const uint8_t depth = at_.path.length;  // without `if` every index is one level
    uint16_t index = 0;
    for (JsonVariantConst item : steps) {
      if (depth >= kMaxDepth || counts_.steps >= kMaxSteps) {
        // The place of the first step that is too much.
        at_.path.index[depth] = index;
        at_.path.length = depth + 1;
        return fail(depth >= kMaxDepth ? ErrorCode::TooDeep : ErrorCode::TooManySteps, nullptr);
      }
      at_.path.index[depth] = index++;
      at_.path.length = depth + 1;
      if (!step(item, loop, alone)) return false;
      at_.path.length = depth;
    }
    return true;
  }

  bool step(JsonVariantConst item, uint16_t loop, bool alone) {
    if (!item.is<JsonObjectConst>()) return fail(ErrorCode::BadField, nullptr);
    const JsonVariantConst op = item["op"];
    if (!op.is<JsonString>()) return fail(ErrorCode::BadField, "op");
    const uint16_t number = counts_.steps++;
    for (const char* name : kLevel3Ops) {
      if (op != name) continue;
      need(3, nullptr);
      return true;
    }
    const OpName* found = nullptr;
    for (const OpName& candidate : kOps) {
      if (op == candidate.name) found = &candidate;
    }
    if (found == nullptr) return fail(ErrorCode::UnknownOp, "op");

    Step step;
    step.type = found->type;
    bool ok = true;
    if (found->type == StepType::Wait) {
      ok = take(resolver_.duration(toValue(item["time"]), "time", step.value), "time");
      step.value *= 100;
    } else if (found->type == StepType::WaitUntil) {
      need(2, nullptr);
      TriggerType trigger = TriggerType::Start;
      uint16_t index = 0;
      ok = this->trigger(item["until"], "until", true, trigger, step.device, index);
      step.until.trigger = trigger;
      step.until.index = index;
    } else if (found->type == StepType::Repeat) {
      ok = repeat(item, number, loop, alone, step);
    } else {
      ok = action(item, *found, step);
    }
    if (!ok) return false;
    step.end = counts_.steps;
    if (target_.steps != nullptr) target_.steps[number] = step;
    return true;
  }

  bool repeat(JsonVariantConst item, uint16_t number, uint16_t outer, bool alone, Step& step) {
    const JsonVariantConst count = item["count"];
    int32_t passes = 0;
    if (count != "forever") {
      if (!resolver_.count(toValue(count), "count", passes)) return take(false, "count");
      const uint8_t level = resolver_.finding().level;
      resolver_.reset();
      // Level 1 knows only the arrow at the end of the row: 2 to 6 times or forever.
      if (level > 2) {
        need(level, "count");
      } else if (!alone || passes < 2 || passes > 6) {
        need(2, nullptr);
      }
    } else if (!alone) {
      need(2, nullptr);
    }
    const uint16_t own = counts_.loops++;
    step.count = static_cast<uint8_t>(passes);
    step.loop = own;
    if (target_.loops != nullptr) {
      target_.loops[own].step = number;
      target_.loops[own].outer = outer;
    }
    return sequence(item["do"], own, false);
  }

  bool action(JsonVariantConst item, const OpName& op, Step& step) {
    ActionSource source;
    source.type = op.type;
    source.dev = toValue(item["dev"]);
    if (op.valueField != nullptr) source.value = toValue(item[op.valueField]);
    source.reverse = false;
    if (op.type == StepType::MotorRun) {
      const JsonVariantConst dir = item["dir"];
      source.reverse = dir == "rev";
      if (present(dir) && dir != "rev" && dir != "fwd") return fail(ErrorCode::BadField, "dir");
    }
    const JsonVariantConst list = item["args"];
    if (op.type == StepType::Act && present(list) && !list.is<JsonObjectConst>()) {
      return fail(ErrorCode::BadField, "args");
    }
    const JsonArguments arguments(list.as<JsonObjectConst>());
    source.args = &arguments;

    int32_t args[kMaxArguments] = {};
    uint8_t argCount = 0;
    if (!take(resolver_.action(source, step, args, argCount), nullptr)) return false;
    if (op.type == StepType::Act) step.act.args = counts_.args;
    for (uint8_t i = 0; i < argCount; ++i) {
      if (target_.args != nullptr) target_.args[counts_.args] = args[i];
      ++counts_.args;
    }
    if (op.type != StepType::StopAll) changes(step);
    return true;
  }

  // One Hold for each property of a device that the rule changes.
  void changes(const Step& step) {
    const Property property = propertyOf(step, manifest_.devices[step.device]);
    const uint8_t bit = static_cast<uint8_t>(1 << static_cast<uint8_t>(property));
    if ((changed_[step.device] & bit) != 0) return;
    changed_[step.device] |= bit;
    if (target_.holds != nullptr) {
      target_.holds[counts_.holds].device = step.device;
      target_.holds[counts_.holds].property = property;
    }
    ++counts_.holds;
  }

  const Manifest& manifest_;
  Resolver resolver_;
  Target target_;
  Counts counts_;
  LoadResult at_;  // place that is being checked, at the end the result
  LoadResult levelAt_;
  uint8_t level_ = 1;
  bool hasTriggers_ = false;
  uint8_t changed_[kMaxDevices] = {};  // by the current rule, one bit per Property
};

}  // namespace

LoadResult loadProgram(JsonVariantConst root, const Manifest& manifest, Arena& arena,
                       Program& program) {
  ProgramLoader checker(manifest, Target());
  LoadResult result = checker.load(root);
  if (!result.ok()) return result;

  const uint8_t ruleCount = static_cast<uint8_t>(root["rules"].size());
  Target target;
  target.rules = arena.make<Rule>(ruleCount);
  target.steps = arena.make<Step>(checker.counts().steps);
  target.loops = arena.make<Loop>(checker.counts().loops);
  target.args = arena.make<int32_t>(checker.counts().args);
  target.holds = arena.make<Hold>(checker.counts().holds);
  program.rules = target.rules;
  program.states = arena.make<RuleState>(ruleCount);
  program.steps = target.steps;
  program.loops = target.loops;
  program.holds = target.holds;
  program.args = target.args;
  program.ruleCount = ruleCount;
  program.hasTriggers = checker.hasTriggers();
  program.loaded = true;
  if (arena.full()) {
    result.code = ErrorCode::TooLarge;
  } else if (target.rules != nullptr) {
    ProgramLoader(manifest, target).load(root);
  }
  return result;
}

}  // namespace detail
}  // namespace bricode
