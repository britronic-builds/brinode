// Checks a manifest and brings it into its compact form.
// SPDX-License-Identifier: GPL-3.0-only
#include <string.h>

#include "json.h"
#include "values.h"

namespace bricode {
namespace detail {

const char* NameList::at(uint16_t index) const {
  const char* name = text;
  while (index-- > 0) name += strlen(name) + 1;
  return name;
}

int32_t NameList::find(const char* name, size_t length) const {
  const char* candidate = text;
  for (uint16_t i = 0; i < count; ++i) {
    const size_t size = strlen(candidate);
    if (size == length && memcmp(candidate, name, length) == 0) return i;
    candidate += size + 1;
  }
  return -1;
}

namespace {

// More names in one list cannot be told apart from kColorOther and kColorUnknown.
constexpr size_t kMaxNames = 0xFFF0;

class ManifestLoader {
 public:
  ManifestLoader(Arena& arena, Manifest& manifest) : arena_(arena), manifest_(manifest) {}

  LoadResult load(JsonVariantConst root) {
    if (!root.is<JsonObjectConst>()) {
      fail(ErrorCode::BadField, nullptr);
    } else if (!isVersion(root["v"])) {
      fail(ErrorCode::BadVersion, "v");
    } else if (!isName(root["project"]["id"])) {
      fail(ErrorCode::BadField, "project");
    } else if (!whole(root["maxLevel"], 0, 3)) {
      fail(ErrorCode::BadField, "maxLevel");
    } else if (durations(root["durations"])) {
      manifest_.maxLevel = root["maxLevel"].as<uint8_t>();
      devices(root["devices"]);
    }
    if (result_.ok() && arena_.full()) fail(ErrorCode::TooLarge, nullptr);
    return result_;
  }

 private:
  bool fail(ErrorCode code, const char* field) {
    result_.code = code;
    result_.field = field;
    return false;
  }

  static bool number(JsonVariantConst value) { return value.is<double>(); }

  static bool whole(JsonVariantConst value, int32_t min, int32_t max) {
    if (!number(value)) return false;
    const double number = value.as<double>();
    return isWhole(number) && number >= min && number <= max;
  }

  // An optional truth value.
  bool flag(JsonVariantConst value, const char* field, bool& target) {
    if (!present(value)) return true;
    if (!value.is<bool>()) return fail(ErrorCode::BadField, field);
    target = value.as<bool>();
    return true;
  }

  // How long a command stays at least, in seconds.
  bool hold(JsonVariantConst value, const char* field, uint8_t& target) {
    if (!present(value)) return true;
    if (!number(value) || value.as<double>() < 0 || value.as<double>() > 10) {
      return fail(ErrorCode::BadField, field);
    }
    target = static_cast<uint8_t>(toTenths(value.as<double>()));
    return true;
  }

  // What a custom action changes: a capability of the core.
  bool property(JsonVariantConst name, const char* field, Property& target) {
    static const char* const kNames[] = {"motor", "light", "rgb", "sound", "position"};
    if (!present(name)) return true;
    for (uint8_t i = 0; i < kPropertyCount - 1; ++i) {
      if (name != kNames[i]) continue;
      target = static_cast<Property>(i);
      return true;
    }
    return fail(ErrorCode::BadField, field);
  }

  bool durations(JsonVariantConst table) {
    if (!present(table)) return true;
    for (uint8_t i = 0; i < 3; ++i) {
      const JsonVariantConst value = table[kDurationSymbols[i]];
      if (!number(value) || value.as<double>() < 0.1 || value.as<double>() > 3600) {
        return fail(ErrorCode::BadField, "durations");
      }
      manifest_.durations[i] = toTenths(value.as<double>());
    }
    return true;
  }

  bool devices(JsonVariantConst list) {
    const JsonArrayConst array = list.as<JsonArrayConst>();
    if (array.isNull() || array.size() > kMaxDevices) return fail(ErrorCode::BadField, "devices");
    Device* devices = arena_.make<Device>(array.size());
    manifest_.states = arena_.make<DeviceState>(array.size());
    manifest_.devices = devices;
    manifest_.deviceCount = static_cast<uint8_t>(array.size());
    uint8_t index = 0;
    for (JsonVariantConst item : array) {
      Device entry;
      result_.device = index;
      if (!device(item, entry)) return false;
      for (uint8_t i = 0; i < index; ++i) {
        if (item["role"] == array[i]["role"]) return fail(ErrorCode::DuplicateName, "role");
      }
      if (devices != nullptr) devices[index] = entry;
      ++index;
    }
    result_.device = -1;
    return true;
  }

  bool device(JsonVariantConst item, Device& target) {
    if (!isName(item["role"])) return fail(ErrorCode::BadField, "role");
    target.role = copyName(item["role"].as<JsonString>(), arena_);
    const JsonObjectConst caps = item["caps"].as<JsonObjectConst>();
    if (caps.isNull() || caps.size() == 0) return fail(ErrorCode::BadField, "caps");
    return capability(caps, "motor", kMotor, target, &ManifestLoader::motor) &&
           capability(caps, "light", kLight, target, &ManifestLoader::light) &&
           capability(caps, "rgb", kRgb, target, &ManifestLoader::rgb) &&
           capability(caps, "sound", kSound, target, &ManifestLoader::sound) &&
           capability(caps, "position", kPosition, target, &ManifestLoader::position) &&
           capability(caps, "color-sensor", kColorSensor, target, &ManifestLoader::colorSensor) &&
           capability(caps, "distance-sensor", kDistanceSensor, target,
                      &ManifestLoader::distanceSensor) &&
           capability(caps, "buttons", kButtons, target, &ManifestLoader::buttons) &&
           capability(caps, "custom", kCustom, target, &ManifestLoader::custom);
  }

  using CapabilityLoader = bool (ManifestLoader::*)(JsonObjectConst, const char*, Device&);

  bool capability(JsonObjectConst caps, const char* name, Capability bit, Device& target,
                  CapabilityLoader loader) {
    const JsonVariantConst cap = caps[name];
    if (!present(cap)) return true;
    if (!cap.is<JsonObjectConst>()) return fail(ErrorCode::BadField, name);
    target.caps |= bit;
    return (this->*loader)(cap.as<JsonObjectConst>(), name, target);
  }

  // Percent per symbol. A table in the manifest replaces the default completely.
  bool symbols(JsonVariantConst table, const char* field, const char* const (&names)[3],
               const uint8_t (&defaults)[3], int32_t min, SymbolTable& target) {
    if (!present(table)) {
      memcpy(target.percent, defaults, sizeof(target.percent));
      return true;
    }
    const JsonObjectConst object = table.as<JsonObjectConst>();
    size_t known = 0;
    for (uint8_t i = 0; i < 3; ++i) {
      const JsonVariantConst value = object[names[i]];
      if (!present(value)) continue;
      if (!whole(value, min, 100)) return fail(ErrorCode::BadField, field);
      target.percent[i] = value.as<uint8_t>();
      ++known;
    }
    // Other symbols than these have no picture, and an empty table offers nothing.
    if (known == 0 || known != object.size()) return fail(ErrorCode::BadField, field);
    return true;
  }

  bool colors(JsonVariantConst list, const char* field, bool sensor, NameList& target) {
    const JsonArrayConst array = list.as<JsonArrayConst>();
    if (array.size() == 0 || array.size() > kMaxNames) return fail(ErrorCode::BadField, field);
    size_t index = 0;
    for (JsonVariantConst item : array) {
      if (!isName(item) || item == "none" || (sensor && item == "off")) {
        return fail(ErrorCode::BadField, field);
      }
      size_t other = 0;
      for (JsonVariantConst earlier : array) {
        if (other++ == index) break;
        if (earlier == item) return fail(ErrorCode::BadField, field);
      }
      const char* name = copyName(item.as<JsonString>(), arena_);
      if (index++ == 0) target.text = name;
    }
    target.count = static_cast<uint16_t>(index);
    return true;
  }

  // The names of a list of objects have to be unique.
  bool uniqueNames(JsonArrayConst array, const char* field) {
    size_t index = 0;
    for (JsonVariantConst item : array) {
      if (!isName(item["name"])) return fail(ErrorCode::BadField, field);
      size_t other = 0;
      for (JsonVariantConst earlier : array) {
        if (other++ == index) break;
        if (earlier["name"] == item["name"]) return fail(ErrorCode::DuplicateName, field);
      }
      ++index;
    }
    return true;
  }

  bool namedItems(JsonVariantConst list, const char* field, NameList& target) {
    const JsonArrayConst array = list.as<JsonArrayConst>();
    if (array.size() == 0 || array.size() > kMaxNames) return fail(ErrorCode::BadField, field);
    if (!uniqueNames(array, field)) return false;
    bool first = true;
    for (JsonVariantConst item : array) {
      const char* name = copyName(item["name"].as<JsonString>(), arena_);
      if (first) target.text = name;
      first = false;
    }
    target.count = static_cast<uint16_t>(array.size());
    return true;
  }

  bool positionTable(JsonObjectConst source, const char* field, Positions& target) {
    const JsonObjectConst table = source["positions"].as<JsonObjectConst>();
    if (table.size() == 0 || table.size() > kMaxNames ||
        !whole(source["min"], INT32_MIN, INT32_MAX) ||
        !whole(source["max"], INT32_MIN, INT32_MAX)) {
      return fail(ErrorCode::BadField, field);
    }
    target.min = static_cast<int32_t>(source["min"].as<double>());
    target.max = static_cast<int32_t>(source["max"].as<double>());
    if (target.min >= target.max) return fail(ErrorCode::OutOfRange, field);
    int32_t* values = arena_.make<int32_t>(table.size());
    target.values = values;
    uint16_t index = 0;
    for (JsonPairConst pair : table) {
      const JsonString key = pair.key();
      for (size_t i = 0; i < key.size(); ++i) {
        if (!isNameChar(key.c_str()[i], i == 0)) return fail(ErrorCode::BadField, field);
      }
      if (key.size() < 1 || key.size() > 24 || !whole(pair.value(), INT32_MIN, INT32_MAX)) {
        return fail(ErrorCode::BadField, field);
      }
      const int32_t value = static_cast<int32_t>(pair.value().as<double>());
      if (value < target.min || value > target.max) return fail(ErrorCode::OutOfRange, field);
      if (values != nullptr) values[index] = value;
      const char* name = copyName(key, arena_);
      if (index++ == 0) target.names.text = name;
    }
    target.names.count = index;
    return true;
  }

  bool motor(JsonObjectConst cap, const char* field, Device& target) {
    const JsonVariantConst max = cap["max"];
    if (present(max)) {
      if (!whole(max, 1, 100)) return fail(ErrorCode::BadField, field);
      target.maxSpeed = max.as<uint8_t>();
    }
    return hold(cap["hold"], field, target.holds[static_cast<uint8_t>(Property::Motor)]) &&
           flag(cap["reverse"], field, target.reverse) &&
           symbols(cap["speeds"], field, kSpeedSymbols, kDefaultSpeeds, 1, target.speeds);
  }

  bool light(JsonObjectConst cap, const char* field, Device& target) {
    return hold(cap["hold"], field, target.holds[static_cast<uint8_t>(Property::Light)]) &&
           symbols(cap["levels"], field, kLevelSymbols, kDefaultLevels, 0, target.levels);
  }

  bool rgb(JsonObjectConst cap, const char* field, Device& target) {
    return hold(cap["hold"], field, target.holds[static_cast<uint8_t>(Property::Rgb)]) &&
           colors(cap["colors"], field, false, target.lightColors);
  }

  bool sound(JsonObjectConst cap, const char* field, Device& target) {
    return hold(cap["hold"], field, target.holds[static_cast<uint8_t>(Property::Sound)]) &&
           namedItems(cap["sounds"], field, target.sounds);
  }

  bool position(JsonObjectConst cap, const char* field, Device& target) {
    if (!hold(cap["hold"], field, target.holds[static_cast<uint8_t>(Property::Position)]))
      return false;
    if (!positionTable(cap, field, target.positions)) return false;
    const JsonVariantConst safe = cap["safe"];
    if (!present(safe)) return true;
    if (!isName(safe)) return fail(ErrorCode::BadField, field);
    // From the document, because the first pass has not written the names.
    int32_t index = 0;
    for (JsonPairConst pair : cap["positions"].as<JsonObjectConst>()) {
      if (safe == pair.key()) {
        target.positions.safe = index;
        return true;
      }
      ++index;
    }
    return fail(ErrorCode::UnknownValue, field);
  }

  bool colorSensor(JsonObjectConst cap, const char* field, Device& target) {
    return colors(cap["colors"], field, true, target.sensorColors);
  }

  bool distanceSensor(JsonObjectConst cap, const char* field, Device& target) {
    static const char* const kReserved[] = {"online",   "motor", "light", "rgb",
                                            "position", "color", "button"};
    const JsonObjectConst values = cap["values"].as<JsonObjectConst>();
    if (!present(values["distance"])) return fail(ErrorCode::BadField, field);
    for (JsonPairConst pair : values) {
      const JsonVariantConst reading = pair.value();
      for (const char* reserved : kReserved) {
        if (equals(pair.key(), reserved)) return fail(ErrorCode::BadField, field);
      }
      const JsonString unit = reading["unit"].as<JsonString>();
      if (unit.isNull() || (unit.size() > 0 && !isText(reading["unit"], 8))) {
        return fail(ErrorCode::BadField, field);
      }
      if (!number(reading["min"]) || !number(reading["max"])) {
        return fail(ErrorCode::BadField, field);
      }
      if (reading["min"].as<double>() >= reading["max"].as<double>()) {
        return fail(ErrorCode::OutOfRange, field);
      }
    }
    const JsonVariantConst near = cap["near"];
    const JsonVariantConst far = present(cap["far"]) ? cap["far"] : near;
    if (!number(near) || !number(far)) return fail(ErrorCode::BadField, field);
    const JsonVariantConst distance = values["distance"];
    if (near.as<double>() < distance["min"].as<double>() ||
        far.as<double>() > distance["max"].as<double>() || far.as<double>() < near.as<double>()) {
      return fail(ErrorCode::OutOfRange, field);
    }
    target.nearLimit = near.as<float>();
    target.farLimit = far.as<float>();
    return true;
  }

  bool buttons(JsonObjectConst cap, const char* field, Device& target) {
    return namedItems(cap["buttons"], field, target.buttons);
  }

  bool custom(JsonObjectConst cap, const char* field, Device& target) {
    const JsonArrayConst actions = cap["actions"].as<JsonArrayConst>();
    const JsonArrayConst events = cap["events"].as<JsonArrayConst>();
    if ((present(cap["actions"]) && actions.isNull()) ||
        (present(cap["events"]) && events.isNull()) || actions.size() > kMaxNames ||
        events.size() > kMaxNames) {
      return fail(ErrorCode::BadField, field);
    }
    if (!uniqueNames(actions, field) || !uniqueNames(events, field)) return false;

    CustomAction* actionList = arena_.make<CustomAction>(actions.size());
    target.actions = actionList;
    target.actionCount = static_cast<uint16_t>(actions.size());
    for (JsonVariantConst item : actions) {
      CustomAction action;
      if (!level(item["level"], 1, field, action.level)) return false;
      action.name = copyName(item["name"].as<JsonString>(), arena_);
      if (!params(item["params"], field, action)) return false;
      if (!until(item["until"], events, field, action.until)) return false;
      if (!property(item["changes"], field, action.property)) return false;
      if (!hold(item["hold"], field, action.hold)) return false;
      if (actionList != nullptr) *actionList++ = action;
    }

    CustomEvent* eventList = arena_.make<CustomEvent>(events.size());
    target.events = eventList;
    target.eventCount = static_cast<uint16_t>(events.size());
    for (JsonVariantConst item : events) {
      CustomEvent event;
      if (!level(item["level"], 2, field, event.level)) return false;
      event.name = copyName(item["name"].as<JsonString>(), arena_);
      if (eventList != nullptr) *eventList++ = event;
    }
    return true;
  }

  bool level(JsonVariantConst value, uint8_t min, const char* field, uint8_t& target) {
    if (!present(value)) return true;
    if (!whole(value, min, 3)) return fail(ErrorCode::BadField, field);
    target = value.as<uint8_t>();
    return true;
  }

  // An action may end with an event of the same device.
  bool until(JsonVariantConst name, JsonArrayConst events, const char* field, uint16_t& target) {
    if (!present(name)) return true;
    if (!isName(name)) return fail(ErrorCode::BadField, field);
    uint16_t index = 0;
    for (JsonVariantConst event : events) {
      if (event["name"] == name) {
        target = index;
        return true;
      }
      ++index;
    }
    return fail(ErrorCode::UnknownValue, field);
  }

  bool params(JsonVariantConst list, const char* field, CustomAction& action) {
    if (!present(list)) return true;
    const JsonArrayConst array = list.as<JsonArrayConst>();
    if (array.isNull() || array.size() > kMaxArguments) return fail(ErrorCode::BadField, field);
    if (!uniqueNames(array, field)) return false;
    Param* items = arena_.make<Param>(array.size());
    action.params = items;
    action.paramCount = static_cast<uint8_t>(array.size());
    for (JsonVariantConst item : array) {
      Param param;
      param.name = copyName(item["name"].as<JsonString>(), arena_);
      if (!this->param(item.as<JsonObjectConst>(), field, param)) return false;
      if (items != nullptr) *items++ = param;
    }
    return true;
  }

  bool param(JsonObjectConst item, const char* field, Param& target) {
    const JsonVariantConst type = item["type"];
    if (type == "speed") {
      target.type = ParamType::Speed;
      return flag(item["reverse"], field, target.reverse) &&
             symbols(item["speeds"], field, kSpeedSymbols, kDefaultSpeeds, 1, target.speeds);
    }
    if (type == "color") {
      target.type = ParamType::Color;
      return colors(item["colors"], field, false, target.colors);
    }
    if (type == "position") {
      target.type = ParamType::Position;
      return positionTable(item, field, target.positions);
    }
    if (type == "time") {
      target.type = ParamType::Time;
      return true;
    }
    if (type == "count") {
      target.type = ParamType::Count;
      return true;
    }
    return fail(ErrorCode::BadField, field);
  }

  Arena& arena_;
  Manifest& manifest_;
  LoadResult result_;
};

}  // namespace

LoadResult loadManifest(JsonVariantConst root, Arena& arena, Manifest& manifest) {
  return ManifestLoader(arena, manifest).load(root);
}

}  // namespace detail
}  // namespace bricode
