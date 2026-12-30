// Resolves devices, symbols and numbers with the manifest. Used for the steps of a program
// and for immediate actions. Internal.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "model.h"

namespace bricode {
namespace detail {

extern const char* const kSpeedSymbols[3];
extern const char* const kLevelSymbols[3];
extern const char* const kDurationSymbols[3];
extern const uint8_t kDefaultSpeeds[3];
extern const uint8_t kDefaultLevels[3];

uint16_t toTenths(double seconds);

// A piece of text, not necessarily with a terminating zero.
struct Text {
  const char* data = nullptr;
  size_t size = 0;
};

// A value as written in the document or given to Engine::perform().
struct Value {
  enum class Kind : uint8_t { Missing, Text, Number, Expression, Other };

  Kind kind = Kind::Missing;
  Text text;
  double number = 0;
};

// Gives the value of a parameter by its name.
class ArgumentSource {
 public:
  virtual Value get(const char* name) const = 0;

 protected:
  ~ArgumentSource() = default;
};

struct ActionSource {
  StepType type;
  Value dev;
  Value value;  // speed, level, colour, sound, position or name of the custom action
  bool reverse;
  const ArgumentSource* args;
};

// Problem or level of a value, and the field it belongs to.
struct Finding {
  ErrorCode code = ErrorCode::None;
  const char* field = nullptr;
  uint8_t level = 1;
};

class Resolver {
 public:
  explicit Resolver(const Manifest& manifest) : manifest_(manifest) {}

  // `list` says whether a missing `dev` is found by an action or an event of this name.
  enum class Lookup : uint8_t { Capability, Action, Event };
  bool device(const Value& dev, Capability cap, Lookup lookup, const Text& name, uint8_t& index);

  bool action(const ActionSource& source, Step& step, int32_t (&args)[kMaxArguments],
              uint8_t& argCount);
  // Tenths of a second.
  bool duration(const Value& value, const char* field, int32_t& result);
  // A name out of a list.
  bool choice(const Value& value, const NameList& names, const char* field, int32_t& index);
  bool event(const Value& name, const Device& device, uint16_t& index);
  bool count(const Value& value, const char* field, int32_t& result);

  const Finding& finding() const { return finding_; }
  void reset() { finding_ = Finding(); }

 private:
  bool fail(ErrorCode code, const char* field);
  void need(uint8_t level, const char* field);
  bool number(const Value& value, double min, double max, bool whole, const char* field);
  bool percent(const Value& value, const SymbolTable& table, const char* const (&symbols)[3],
               int32_t min, const char* field, int32_t& result);
  bool speed(const Value& value, const SymbolTable& table, bool canReverse, bool reverse,
             const char* field, int32_t& result);
  bool position(const Value& value, const Positions& positions, const char* field, int32_t& result);
  bool argument(const Value& value, const Param& param, int32_t& result);

  const Manifest& manifest_;
  Finding finding_;
};

}  // namespace detail
}  // namespace bricode
