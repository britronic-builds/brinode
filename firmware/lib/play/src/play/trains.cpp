#include "play/trains.h"

#include <ArduinoJson.h>

#include <cstdio>
#include <cstring>

namespace lpu {

namespace {

constexpr size_t kMaxLabelLetters = 24;  // of a name in the manifest
// How long these stay in a program before the next one of their kind, in seconds. Driving and
// colors keep the 0.5 s of the engine.
constexpr float kSoundHoldS = 2;  // the longest of kPlaySounds, the bell, takes 1.9 s

uint32_t hash(uint32_t value, const void* data, size_t size) {  // FNV-1a
  const auto* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) value = (value ^ bytes[i]) * 16777619u;
  return value;
}

uint32_t hash(uint32_t value, const char* text) { return hash(value, text, strlen(text) + 1); }

// At most `letters` letters of UTF-8 text.
void copyLabel(char (&out)[kDisplayNameSize], const char* text, size_t letters) {
  size_t length = 0;
  for (; text[length] && length < sizeof(out) - 1; ++length) {
    const bool startsLetter = (static_cast<uint8_t>(text[length]) & 0xC0) != 0x80;
    if (startsLetter && letters-- == 0) break;
    out[length] = text[length];
  }
  out[length] = '\0';
}

// The picture sets of BriCode have only the train; without a name the editor takes the general
// picture of the capability.
const char* iconOf(DeviceSymbol symbol) {
  return symbol == DeviceSymbol::Train ? "train-red" : nullptr;
}

void addColors(JsonArray out, bool withOff) {
  for (const Color color : kPlayColors) {
    if (withOff || color != Color::Off) out.add(colorName(color));
  }
}

void addEffect(JsonArray actions, const EffectAction& effect) {
  JsonObject action = actions.add<JsonObject>();
  action["name"] = effect.name;
  action["icon"] = effect.icon;
  action["level"] = 1;
  action["changes"] = "rgb";
  action["hold"] = effect.holdS;
  if (effect.effect == LightEffect::Rainbow) return;
  JsonObject param = action["params"].to<JsonArray>().add<JsonObject>();
  param["name"] = "color";
  param["type"] = "color";
  addColors(param["colors"].to<JsonArray>(), false);
}

void addRemote(JsonObject entry, const PairedDevice& paired, bool online) {
  entry["role"] = paired.role;
  char label[kDisplayNameSize];
  copyLabel(label, paired.name, kMaxLabelLetters);
  if (label[0]) entry["name"] = label;
  entry["icon"] = "remote";
  entry["online"] = online;
  JsonArray buttons = entry["caps"]["buttons"]["buttons"].to<JsonArray>();
  for (const RemoteButton& known : kRemoteButtons) {
    JsonObject button = buttons.add<JsonObject>();
    button["name"] = known.name;
    char icon[24];
    snprintf(icon, sizeof(icon), "remote-%s", known.name);
    button["icon"] = icon;
  }
}

bool connected(const PairedDevice& paired, const DeviceRegistry& registry) {
  const Device* device = registry.find(paired.id);
  return device && device->connected();
}

}  // namespace

const RemoteButton* remoteButtonOf(const char* name) {
  for (const RemoteButton& known : kRemoteButtons) {
    if (strcmp(known.name, name) == 0) return &known;
  }
  return nullptr;
}

const RemoteButton* remoteButtonOf(RemoteKey key) {
  for (const RemoteButton& known : kRemoteButtons) {
    if (known.key == key) return &known;
  }
  return nullptr;
}

Scene sceneOf(const char* action) {
  for (const SceneAction& known : kSceneActions) {
    if (strcmp(known.name, action) == 0) return known.scene;
  }
  return Scene::None;
}

const EffectAction* effectOf(const char* action) {
  for (const EffectAction& known : kEffectActions) {
    if (strcmp(known.name, action) == 0) return &known;
  }
  return nullptr;
}

RoleDevices devicesOf(const PairedDevice& paired, const DeviceRegistry& registry) {
  RoleDevices found;
  if (paired.kind != DeviceKind::Hub) return found;
  found.hub = registry.find(paired.id);
  if (!found.hub) return found;
  found.rgb = found.hub->as<RgbCapability>();
  for (size_t i = 0; const Device* device = registry.at(i); ++i) {
    if (device->parent() != found.hub) continue;
    if (!found.motor && device->has(CapabilityType::Motor)) {
      found.motor = device->as<MotorCapability>();
      found.motorDevice = device;
    }
    if (!found.light) found.light = device->as<LightCapability>();
  }
  return found;
}

RoleDevices ledsOf(const Pairings& pairings, const DeviceRegistry& registry) {
  Device* lamps = registry.findOnly(CapabilityType::LightShow);
  if (!lamps) return {};
  const DeviceConfig& config = pairings.config();
  for (size_t i = 0; i < config.count(); ++i) {
    if (!devicesOf(config.at(i), registry).usable()) continue;
    RoleDevices found;
    found.hub = lamps;
    found.rgb = lamps->as<RgbCapability>();
    found.show = lamps->as<LightShowCapability>();
    return found;
  }
  return {};
}

uint32_t abilitySignature(const Pairings& pairings, const DeviceRegistry& registry) {
  uint32_t value = 2166136261u;
  const DeviceConfig& config = pairings.config();
  for (size_t i = 0; i < config.count(); ++i) {
    if (config.at(i).kind == DeviceKind::Remote) value = hash(value, config.at(i).role);
    const RoleDevices devices = devicesOf(config.at(i), registry);
    if (!devices.usable()) continue;
    value = hash(value, config.at(i).role);
    const uint8_t facts[] = {
        devices.motor ? static_cast<uint8_t>(devices.motor->maxSpeed() + 1) : uint8_t{0},
        devices.light != nullptr,
        devices.rgb != nullptr,
        registry.findOnly(CapabilityType::Sound) != nullptr,
        registry.findOnly(CapabilityType::LightShow) != nullptr,
    };
    value = hash(value, facts, sizeof(facts));
    value = hash(value, config.at(i).speeds.percent, SpeedTable::kCount);
  }
  return value;
}

uint32_t manifestSignature(const Pairings& pairings, const DeviceRegistry& registry) {
  uint32_t value = abilitySignature(pairings, registry);
  const DeviceConfig& config = pairings.config();
  for (size_t i = 0; i < config.count(); ++i) {
    const PairedDevice& paired = config.at(i);
    if (paired.kind != DeviceKind::Remote && !devicesOf(paired, registry).usable()) continue;
    value = hash(value, paired.name);
    const uint8_t facts[] = {static_cast<uint8_t>(paired.symbol), connected(paired, registry)};
    value = hash(value, facts, sizeof(facts));
  }
  return value;
}

size_t writeManifest(const Pairings& pairings, const DeviceRegistry& registry, ManifestForm form,
                     char* out, size_t outSize) {
  JsonDocument message;
  JsonObject manifest;
  if (form == ManifestForm::Message) {
    message["t"] = "manifest";
    manifest = message["manifest"].to<JsonObject>();
  } else {
    manifest = message.to<JsonObject>();
  }
  manifest["v"] = 1;
  manifest["project"]["id"] = "brinode";
  manifest["project"]["name"] = "BriNode";
  // Until this project has pictures of its own (WP-23).
  manifest["project"]["iconset"] = "example-train";
  manifest["maxLevel"] = kMaxProgramLevel;
  JsonArray list = manifest["devices"].to<JsonArray>();
  const DeviceConfig& config = pairings.config();
  for (size_t i = 0; i < config.count(); ++i) {
    const PairedDevice& paired = config.at(i);
    const RoleDevices devices = devicesOf(paired, registry);
    if (!devices.usable()) continue;
    JsonObject entry = list.add<JsonObject>();
    entry["role"] = paired.role;
    char label[kDisplayNameSize];
    copyLabel(label, paired.name, kMaxLabelLetters);
    if (label[0]) entry["name"] = label;
    if (const char* icon = iconOf(paired.symbol)) entry["icon"] = icon;
    entry["online"] = devices.online();
    JsonObject caps = entry["caps"].to<JsonObject>();
    if (devices.motor) {
      JsonObject motor = caps["motor"].to<JsonObject>();
      motor["reverse"] = true;
      for (int k = 0; k < SpeedTable::kCount; ++k) {
        motor["speeds"][kSpeedNames[k]] = paired.speeds.percent[k];
      }
      // 0 is not allowed; such a motor just does not run.
      motor["max"] = devices.motor->maxSpeed() > 0 ? devices.motor->maxSpeed() : 1;
    }
    if (devices.motor && registry.findOnly(CapabilityType::Sound)) {
      caps["sound"]["hold"] = kSoundHoldS;
      JsonArray sounds = caps["sound"]["sounds"].to<JsonArray>();
      for (const char* name : kPlaySounds) {
        JsonObject sound = sounds.add<JsonObject>();
        sound["name"] = name;
        char icon[24];
        snprintf(icon, sizeof(icon), "sound-%s", name);
        sound["icon"] = icon;
      }
    }
    if (devices.light) caps["light"].to<JsonObject>();
    if (devices.rgb) {
      addColors(caps["rgb"]["colors"].to<JsonArray>(), true);
      addEffect(caps["custom"]["actions"].to<JsonArray>(), *effectOf(kBlink));
    }
  }
  if (list.size() > 0) {
    // Without a train there is nothing that a button could start.
    for (size_t i = 0; i < config.count(); ++i) {
      const PairedDevice& paired = config.at(i);
      if (paired.kind != DeviceKind::Remote) continue;
      addRemote(list.add<JsonObject>(), paired, connected(paired, registry));
    }
    JsonObject entry = list.add<JsonObject>();
    entry["role"] = kDisplayRole;
    entry["icon"] = "display";
    JsonObject custom = entry["caps"]["custom"].to<JsonObject>();
    JsonArray actions = custom["actions"].to<JsonArray>();
    for (const SceneAction& known : kSceneActions) {
      JsonObject action = actions.add<JsonObject>();
      action["name"] = known.name;
      action["icon"] = known.icon;
      action["until"] = kTappedEvent;
    }
    JsonObject event = custom["events"].to<JsonArray>().add<JsonObject>();
    event["name"] = kTappedEvent;
    event["icon"] = "when-event";
    // The display can only be tapped while a picture is shown, so a row that begins with it would
    // seem to do nothing. Levels 1 and 2 use it through `until`.
    event["level"] = 3;
  }
  if (ledsOf(pairings, registry).usable()) {
    JsonObject entry = list.add<JsonObject>();
    entry["role"] = kLedsRole;
    entry["icon"] = "leds";
    addColors(entry["caps"]["rgb"]["colors"].to<JsonArray>(), true);
    JsonArray actions = entry["caps"]["custom"]["actions"].to<JsonArray>();
    for (const EffectAction& effect : kEffectActions) addEffect(actions, effect);
  }
  if (message.overflowed() || measureJson(message) >= outSize) return 0;
  return serializeJson(message, out, outSize);
}

}  // namespace lpu
