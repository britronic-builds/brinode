// Resolves the values of steps and immediate actions against the manifest.
// SPDX-License-Identifier: GPL-3.0-only
#include "values.h"

#include <string.h>

namespace bricode {
namespace detail {

// The three symbols of each amount, and the values a device has if its manifest names none.
const char* const kSpeedSymbols[3] = {"slow", "medium", "fast"};
const char* const kLevelSymbols[3] = {"off", "dim", "bright"};
const char* const kDurationSymbols[3] = {"short", "medium", "long"};
const uint8_t kDefaultSpeeds[3] = {30, 60, 90};
const uint8_t kDefaultLevels[3] = {0, 30, 100};

uint16_t toTenths(double seconds) { return static_cast<uint16_t>(seconds * 10 + 0.5); }

namespace {

bool same(const Text& text, const char* other) {
  return text.size == strlen(other) && memcmp(text.data, other, text.size) == 0;
}

// Index in a list of custom actions or events, -1: not there.
template <typename T>
int32_t indexOf(const Text& name, const T* items, uint16_t count) {
  for (uint16_t i = 0; i < count; ++i) {
    if (same(name, items[i].name)) return i;
  }
  return -1;
}

}  // namespace

bool Resolver::fail(ErrorCode code, const char* field) {
  finding_.code = code;
  finding_.field = field;
  return false;
}

// Remembers the first field that needs the highest level.
void Resolver::need(uint8_t level, const char* field) {
  if (level <= finding_.level) return;
  finding_.level = level;
  finding_.field = field;
}

// Finds the device of a step. With `dev` it has to exist and have the capability; without it,
// exactly one device may fit.
bool Resolver::device(const Value& dev, Capability cap, Lookup lookup, const Text& name,
                      uint8_t& index) {
  if (dev.kind != Value::Kind::Missing) {
    if (dev.kind != Value::Kind::Text) return fail(ErrorCode::BadField, "dev");
    for (uint8_t i = 0; i < manifest_.deviceCount; ++i) {
      if (!same(dev.text, manifest_.devices[i].role)) continue;
      index = i;
      return (manifest_.devices[i].caps & cap) != 0 || fail(ErrorCode::MissingCapability, "dev");
    }
    return fail(ErrorCode::UnknownRole, "dev");
  }

  // No `dev`: count the devices with the capability and, for custom actions and events, with this
  // name.
  int16_t able = -1;
  uint8_t matches = 0;
  for (uint8_t i = 0; i < manifest_.deviceCount; ++i) {
    const Device& device = manifest_.devices[i];
    if ((device.caps & cap) == 0) continue;
    if (able < 0) able = i;
    if (lookup == Lookup::Action && indexOf(name, device.actions, device.actionCount) < 0) continue;
    if (lookup == Lookup::Event && indexOf(name, device.events, device.eventCount) < 0) continue;
    if (matches++ == 0) index = i;
  }
  if (able < 0) return fail(ErrorCode::MissingCapability, nullptr);
  if (matches > 1) return fail(ErrorCode::AmbiguousRole, nullptr);
  // No device knows the name: the caller finds that out with any of them.
  if (matches == 0) index = static_cast<uint8_t>(able);
  return true;
}

bool Resolver::choice(const Value& value, const NameList& names, const char* field,
                      int32_t& index) {
  if (value.kind != Value::Kind::Text) return fail(ErrorCode::BadField, field);
  index = names.find(value.text.data, value.text.size);
  return index >= 0 || fail(ErrorCode::UnknownValue, field);
}

bool Resolver::event(const Value& name, const Device& device, uint16_t& index) {
  if (name.kind != Value::Kind::Text) return fail(ErrorCode::BadField, "name");
  const int32_t found = indexOf(name.text, device.events, device.eventCount);
  if (found < 0) return fail(ErrorCode::UnknownValue, "name");
  need(device.events[found].level, nullptr);
  index = static_cast<uint16_t>(found);
  return true;
}

// Everything that is not a symbol: a number, or an expression, which needs level 3.
bool Resolver::number(const Value& value, double min, double max, bool whole, const char* field) {
  if (value.kind == Value::Kind::Expression) {
    need(3, field);
    return true;
  }
  if (value.kind != Value::Kind::Number) return fail(ErrorCode::BadField, field);
  if (!(value.number >= min && value.number <= max)) return fail(ErrorCode::OutOfRange, field);
  if (whole && value.number != static_cast<double>(static_cast<int32_t>(value.number))) {
    return fail(ErrorCode::BadField, field);
  }
  need(2, field);
  return true;
}

bool Resolver::percent(const Value& value, const SymbolTable& table,
                       const char* const (&symbols)[3], int32_t min, const char* field,
                       int32_t& result) {
  if (value.kind != Value::Kind::Text) {
    if (!number(value, min, 100, true, field)) return false;
    result = static_cast<int32_t>(value.number);
    return true;
  }
  for (uint8_t i = 0; i < 3; ++i) {
    if (!same(value.text, symbols[i]) || table.percent[i] == kNoSymbol) continue;
    result = table.percent[i];
    return true;
  }
  return fail(ErrorCode::UnknownValue, field);
}

bool Resolver::speed(const Value& value, const SymbolTable& table, bool canReverse, bool reverse,
                     const char* field, int32_t& result) {
  if (!percent(value, table, kSpeedSymbols, -100, field, result)) return false;
  if (reverse) result = -result;
  if (result < 0 && !canReverse) {
    return fail(ErrorCode::OutOfRange, reverse ? "dir" : field);
  }
  return true;
}

bool Resolver::position(const Value& value, const Positions& positions, const char* field,
                        int32_t& result) {
  if (value.kind == Value::Kind::Text) {
    int32_t index = 0;
    if (!choice(value, positions.names, field, index)) return false;
    result = positions.values[index];
    return true;
  }
  if (!number(value, positions.min, positions.max, true, field)) return false;
  result = static_cast<int32_t>(value.number);
  return true;
}

bool Resolver::duration(const Value& value, const char* field, int32_t& result) {
  if (value.kind == Value::Kind::Text) {
    for (uint8_t i = 0; i < 3; ++i) {
      if (!same(value.text, kDurationSymbols[i])) continue;
      result = manifest_.durations[i];
      return true;
    }
    return fail(ErrorCode::UnknownValue, field);
  }
  if (!number(value, 0.1, 3600, false, field)) return false;
  result = toTenths(value.number);
  return true;
}

bool Resolver::count(const Value& value, const char* field, int32_t& result) {
  if (value.kind == Value::Kind::Text) return fail(ErrorCode::UnknownValue, field);
  if (!number(value, 1, 99, true, field)) return false;
  result = static_cast<int32_t>(value.number);
  return true;
}

bool Resolver::argument(const Value& value, const Param& param, int32_t& result) {
  switch (param.type) {
    case ParamType::Speed:
      return speed(value, param.speeds, param.reverse, false, param.name, result);
    case ParamType::Time:
      return duration(value, param.name, result);
    case ParamType::Color:
      return choice(value, param.colors, param.name, result);
    case ParamType::Position:
      return position(value, param.positions, param.name, result);
    case ParamType::Count:
      return count(value, param.name, result);
  }
  return false;
}

bool Resolver::action(const ActionSource& source, Step& step, int32_t (&args)[kMaxArguments],
                      uint8_t& argCount) {
  argCount = 0;
  step.type = source.type;
  step.value = 0;
  Capability cap = kMotor;
  Lookup lookup = Lookup::Capability;
  switch (source.type) {
    case StepType::LightSet:
      cap = kLight;
      break;
    case StepType::RgbSet:
      cap = kRgb;
      break;
    case StepType::SoundPlay:
      cap = kSound;
      break;
    case StepType::PositionSet:
      cap = kPosition;
      break;
    case StepType::Act:
      cap = kCustom;
      lookup = Lookup::Action;
      break;
    case StepType::StopAll:
      need(2, nullptr);
      return true;
    default:
      break;
  }
  uint8_t index = 0;
  if (!device(source.dev, cap, lookup, source.value.text, index)) return false;
  step.device = index;
  const Device& target = manifest_.devices[index];

  switch (source.type) {
    case StepType::MotorRun: {
      int32_t percent = 0;
      if (!speed(source.value, target.speeds, target.reverse, source.reverse, "speed", percent)) {
        return false;
      }
      const int32_t max = target.maxSpeed;
      step.value = percent > max ? max : percent < -max ? -max : percent;
      return true;
    }
    case StepType::LightSet:
      return percent(source.value, target.levels, kLevelSymbols, 0, "level", step.value);
    case StepType::RgbSet:
      return choice(source.value, target.lightColors, "color", step.value);
    case StepType::SoundPlay:
      return choice(source.value, target.sounds, "sound", step.value);
    case StepType::PositionSet:
      need(2, nullptr);
      return position(source.value, target.positions, "pos", step.value);
    case StepType::Act: {
      if (source.value.kind != Value::Kind::Text) return fail(ErrorCode::BadField, "name");
      const int32_t found = indexOf(source.value.text, target.actions, target.actionCount);
      if (found < 0) return fail(ErrorCode::UnknownValue, "name");
      const CustomAction& action = target.actions[found];
      need(action.level, nullptr);
      for (uint8_t i = 0; i < action.paramCount; ++i) {
        const Param& param = action.params[i];
        if (!argument(source.args->get(param.name), param, args[i])) return false;
      }
      argCount = action.paramCount;
      step.act.action = static_cast<uint16_t>(found);
      return true;
    }
    default:
      return true;
  }
}

}  // namespace detail
}  // namespace bricode
