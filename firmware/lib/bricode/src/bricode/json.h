// ArduinoJson and helpers for reading documents. Only the loaders include this. Internal.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Without the Arduino parts ArduinoJson does not include Arduino.h. The namespace of its own
// keeps this configuration apart from the one an embedding project uses.
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 0
#define ARDUINOJSON_ENABLE_ARDUINO_STREAM 0
#define ARDUINOJSON_ENABLE_ARDUINO_PRINT 0
#define ARDUINOJSON_ENABLE_PROGMEM 0
#define ARDUINOJSON_VERSION_NAMESPACE BriCodeJson
#include <ArduinoJson.h>

#include "arena.h"
#include "model.h"

namespace bricode {
namespace detail {

// Reads the document. The JsonDocument lives on the heap while loading.
ErrorCode parseJson(const char* json, size_t length, JsonDocument& document);

inline bool present(JsonVariantConst value) { return !value.isUnbound(); }

// A technical name: lower case letters, digits and "-", at most 24 characters.
bool isName(JsonVariantConst value);
bool isNameChar(char c, bool first);
// Text of 1 to `max` characters (not bytes).
bool isText(JsonVariantConst value, size_t max);
bool equals(JsonString text, const char* other);
bool isWhole(double value);
bool isVersion(JsonVariantConst value);  // the major version this engine knows

const char* copyName(JsonString name, Arena& arena);

LoadResult loadManifest(JsonVariantConst root, Arena& arena, Manifest& manifest);
LoadResult loadProgram(JsonVariantConst root, const Manifest& manifest, Arena& arena,
                       Program& program);

}  // namespace detail
}  // namespace bricode
