// Compact form of manifest and program in the memory given by the caller. Internal.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "types.h"

namespace bricode {
namespace detail {

constexpr uint16_t kNone16 = 0xFFFF;

// Names one after the other, each with a terminating zero.
struct NameList {
  const char* text = nullptr;
  uint16_t count = 0;

  const char* at(uint16_t index) const;
  int32_t find(const char* name, size_t length) const;  // -1: not in the list
};

enum Capability : uint16_t {
  kMotor = 1 << 0,
  kLight = 1 << 1,
  kRgb = 1 << 2,
  kSound = 1 << 3,
  kPosition = 1 << 4,
  kColorSensor = 1 << 5,
  kDistanceSensor = 1 << 6,
  kButtons = 1 << 7,
  kCustom = 1 << 8,
};

// What an action changes. Two commands for the same property of a device replace each other, so the
// first one stays for a minimum time ("hold" in the manifest).
enum class Property : uint8_t { Motor, Light, Rgb, Sound, Position, Custom };
constexpr uint8_t kPropertyCount = 6;
constexpr uint8_t kDefaultHold = 5;  // tenths of a second

constexpr uint8_t kNoSymbol = 0xFF;  // the device does not offer this symbol

// Values of the three symbols of an amount, in the order of the symbols.
struct SymbolTable {
  uint8_t percent[3] = {kNoSymbol, kNoSymbol, kNoSymbol};
};

struct Positions {
  NameList names;
  const int32_t* values = nullptr;
  int32_t min = 0;
  int32_t max = 0;
  int32_t safe = -1;  // index, -1: stays where it is
};

enum class ParamType : uint8_t { Speed, Time, Color, Position, Count };

struct Param {
  const char* name = nullptr;
  ParamType type = ParamType::Count;
  bool reverse = false;
  SymbolTable speeds;
  NameList colors;
  Positions positions;
};

struct CustomAction {
  const char* name = nullptr;
  const Param* params = nullptr;
  uint16_t until = kNone16;  // index of the event that ends it, kNone16: takes no time
  uint8_t paramCount = 0;
  uint8_t level = 1;
  Property property = Property::Custom;
  uint8_t hold = kDefaultHold;
};

struct CustomEvent {
  const char* name = nullptr;
  uint8_t level = 2;
};

struct Device {
  const char* role = nullptr;
  uint16_t caps = 0;
  bool reverse = false;
  uint8_t maxSpeed = 100;
  // By Property, tenths of a second. Custom actions have their own.
  uint8_t holds[kPropertyCount - 1] = {kDefaultHold, kDefaultHold, kDefaultHold, kDefaultHold,
                                       kDefaultHold};
  SymbolTable speeds;
  SymbolTable levels;
  NameList lightColors;
  NameList sounds;
  NameList sensorColors;
  NameList buttons;
  Positions positions;
  float nearLimit = 0;
  float farLimit = 0;
  const CustomAction* actions = nullptr;
  const CustomEvent* events = nullptr;
  uint16_t actionCount = 0;
  uint16_t eventCount = 0;
};

constexpr uint16_t kColorUnknown = 0xFFFF;  // nothing reported yet
constexpr uint16_t kColorOther = 0xFFFE;    // "none" or a colour that is not in the manifest

enum class Proximity : uint8_t { Unknown, Near, Far };

struct SensorState {
  uint16_t color = kColorUnknown;
  Proximity proximity = Proximity::Unknown;
};

enum class Failure : uint8_t { None, Step, Stop };

struct DeviceState {
  SensorState reported;  // as of the latest notify()
  SensorState seen;      // as of the event the rules are handling
  Failure failure = Failure::None;
  uint8_t failedRule = 0;
  uint16_t failedStep = 0;
};

struct Manifest {
  const Device* devices = nullptr;
  DeviceState* states = nullptr;
  uint8_t deviceCount = 0;
  uint8_t maxLevel = 0;
  uint16_t durations[3] = {10, 30, 50};  // tenths of a second
};

enum class StepType : uint8_t {
  // Actions, in the order of Op.
  MotorRun,
  MotorStop,
  LightSet,
  RgbSet,
  SoundPlay,
  SoundStop,
  PositionSet,
  Act,
  StopAll,
  // Steps of the program flow.
  Wait,
  WaitUntil,
  Repeat,
};

enum class TriggerType : uint8_t { Start, Color, Near, Far, Button, Custom };

// Steps are stored in reading order; the inner steps of a `repeat` follow it directly.
struct Step {
  StepType type = StepType::StopAll;
  union {
    uint8_t device = 0;
    uint8_t count;  // Repeat: passes, 0 = forever
  };
  uint16_t end = 0;  // index behind this step and its inner steps
  union {
    int32_t value = 0;  // percent, position, index of a name, milliseconds
    struct {
      uint16_t action;
      uint16_t args;  // index of the first argument
    } act;
    struct {
      TriggerType trigger;
      uint16_t index;  // of the colour, button or event
    } until;
    uint16_t loop;  // Repeat: index of its loop
  };
};

struct Rule {
  TriggerType trigger = TriggerType::Start;
  uint8_t device = 0;
  uint16_t index = 0;
  uint16_t first = 0;
  uint16_t end = 0;
  uint16_t firstHold = 0;
  uint16_t endHold = 0;
};

// The latest command of a rule for one property of a device. Every rule has one for each property
// it changes.
struct Hold {
  uint32_t since = 0;
  uint8_t device = 0;
  Property property = Property::Motor;
  uint8_t tenths = 0;   // how long the command stays, 0: nothing to wait for
  bool custom = false;  // a custom action
};

// A rule runs at most once at a time, so every `repeat` needs its state only once.
struct Loop {
  uint32_t passStart = 0;
  uint16_t step = 0;
  uint16_t outer = kNone16;
  uint8_t remaining = 0;  // passes after this one, unused if endless
};

enum class Phase : uint8_t { Idle, Running, Waiting, Until, NextPass, Holding };

struct RuleState {
  Phase phase = Phase::Idle;
  uint16_t step = 0;
  uint16_t loop = kNone16;
  uint16_t last = kNone16;   // the latest action that was carried out
  uint16_t shown = kNone16;  // step in the run state the host knows
  uint32_t since = 0;
};

struct Program {
  const Rule* rules = nullptr;
  RuleState* states = nullptr;
  const Step* steps = nullptr;
  Loop* loops = nullptr;
  Hold* holds = nullptr;
  const int32_t* args = nullptr;
  uint8_t ruleCount = 0;
  bool loaded = false;
  bool hasTriggers = false;  // something other than the start can start a rule
};

// An event after its names have been looked up.
struct Signal {
  TriggerType type = TriggerType::Start;
  uint8_t device = 0;
  uint16_t index = 0;
};

inline Property propertyOf(const Step& step, const Device& device) {
  switch (step.type) {
    case StepType::LightSet:
      return Property::Light;
    case StepType::RgbSet:
      return Property::Rgb;
    case StepType::SoundPlay:
      return Property::Sound;
    case StepType::PositionSet:
      return Property::Position;
    case StepType::Act:
      return device.actions[step.act.action].property;
    default:
      return Property::Motor;
  }
}

}  // namespace detail
}  // namespace bricode
