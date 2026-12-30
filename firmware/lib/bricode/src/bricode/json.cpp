// SPDX-License-Identifier: GPL-3.0-only
#include "json.h"

#include <string.h>

namespace bricode {
namespace detail {

namespace {

// Deep enough for every valid program with its expressions, shallow enough for a small stack.
constexpr uint8_t kMaxNesting = 32;

// Feeds ArduinoJson and remembers how far it has read.
class Reader {
 public:
  Reader(const char* text, size_t length) : next_(text), end_(text + length) {}

  int read() { return next_ < end_ ? static_cast<unsigned char>(*next_++) : -1; }

  size_t readBytes(char* buffer, size_t length) {
    size_t count = 0;
    while (count < length && next_ < end_) buffer[count++] = *next_++;
    return count;
  }

  bool onlySpaceLeft() const {
    for (const char* c = next_; c < end_; ++c) {
      if (*c != ' ' && *c != '\t' && *c != '\r' && *c != '\n') return false;
    }
    return true;
  }

 private:
  const char* next_;
  const char* end_;
};

}  // namespace

ErrorCode parseJson(const char* json, size_t length, JsonDocument& document) {
  Reader reader(json, length);
  const DeserializationError error =
      deserializeJson(document, reader, DeserializationOption::NestingLimit(kMaxNesting));
  switch (error.code()) {
    case DeserializationError::Ok:
      return reader.onlySpaceLeft() ? ErrorCode::None : ErrorCode::BadJson;
    case DeserializationError::NoMemory:
      return ErrorCode::TooLarge;
    case DeserializationError::TooDeep:
      return ErrorCode::TooDeep;
    default:
      return ErrorCode::BadJson;
  }
}

bool isNameChar(char c, bool first) {
  return (c >= 'a' && c <= 'z') || (!first && ((c >= '0' && c <= '9') || c == '-'));
}

bool isName(JsonVariantConst value) {
  const JsonString name = value.as<JsonString>();
  if (name.isNull() || name.size() < 1 || name.size() > 24) return false;
  for (size_t i = 0; i < name.size(); ++i) {
    if (!isNameChar(name.c_str()[i], i == 0)) return false;
  }
  return true;
}

bool isText(JsonVariantConst value, size_t max) {
  const JsonString text = value.as<JsonString>();
  if (text.isNull()) return false;
  size_t characters = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    // Bytes that continue a UTF-8 character do not count.
    if ((static_cast<unsigned char>(text.c_str()[i]) & 0xC0) != 0x80) ++characters;
  }
  return characters >= 1 && characters <= max;
}

bool equals(JsonString text, const char* other) {
  return !text.isNull() && text.size() == strlen(other) &&
         memcmp(text.c_str(), other, text.size()) == 0;
}

bool isWhole(double value) {
  return value >= -2147483648.0 && value <= 2147483647.0 &&
         value == static_cast<double>(static_cast<int32_t>(value));
}

bool isVersion(JsonVariantConst value) { return value.is<double>() && value.as<double>() == 1; }

const char* copyName(JsonString name, Arena& arena) {
  char* copy = arena.make<char>(name.size() + 1);
  if (copy != nullptr) memcpy(copy, name.c_str(), name.size());
  return copy;
}

}  // namespace detail
}  // namespace bricode
