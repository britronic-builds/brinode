#include "setup/setup_api.h"

#include <algorithm>
#include <cstring>

#include "core/log.h"

namespace lpu {

namespace {

constexpr char kTag[] = "setup";
constexpr char kPrefix[] = "x.brinode.";
constexpr size_t kPrefixLength = sizeof(kPrefix) - 1;

// In the order of DeviceSymbol.
constexpr const char* kSymbolNames[] = {"train", "remote", "car",    "truck",
                                        "ship",  "plane",  "rocket", "robot"};
static_assert(sizeof(kSymbolNames) / sizeof(kSymbolNames[0]) == kDeviceSymbolCount,
              "every picture needs a name");

// In the order of Locomotive.
constexpr const char* kLocomotiveNames[] = {"diesel", "steam"};
static_assert(sizeof(kLocomotiveNames) / sizeof(kLocomotiveNames[0]) == kLocomotiveCount,
              "every locomotive needs a name");

bool is(const char* a, const char* b) { return strcmp(a, b) == 0; }

const char* kindName(FoundDevice::Kind kind) {
  switch (kind) {
    case FoundDevice::Kind::Hub:
      return "hub";
    case FoundDevice::Kind::Remote:
      return "remote";
    case FoundDevice::Kind::Unknown:
      break;
  }
  return "unknown";
}

const char* stateName(FoundDevice::State state) {
  switch (state) {
    case FoundDevice::State::Connecting:
      return "connecting";
    case FoundDevice::State::Connected:
      return "connected";
    case FoundDevice::State::Failed:
      return "failed";
    case FoundDevice::State::Found:
      break;
  }
  return "found";
}

// As it is shown, without half a letter at the end.
void copyName(char (&out)[kDisplayNameSize], const FoundDevice& device) {
  copyDisplayName(out, device.name);
}

// What a side of a remote control can operate.
bool canBeOperated(const Device& device) {
  return device.has(CapabilityType::Motor) || device.has(CapabilityType::Light);
}

}  // namespace

void SetupApi::onClientMessage(uint32_t client, const char* text, size_t length) {
  ++messages_;
  // Most messages are not for this place, and need not be read twice.
  const char* end = text + length;
  if (std::search(text, end, kPrefix, kPrefix + kPrefixLength) == end) {
    return next_.onClientMessage(client, text, length);
  }
  JsonDocument document;
  const bool readable = !deserializeJson(document, text, length);
  const char* type = readable ? document["t"] | "" : "";
  if (strncmp(type, kPrefix, kPrefixLength) != 0) {
    return next_.onClientMessage(client, text, length);  // e.g. a program with such a name
  }
  type += kPrefixLength;
  const JsonVariantConst id = document["id"];
  if (is(type, "get")) {
    if (id.is<uint32_t>()) sendState(client, id);
    return;
  }
  const Result result = change(type, document.as<JsonObjectConst>());
  if (result.code) LOG_W(kTag, "%s: %s, %s", type, result.code, result.text);
  answer(client, id, result);
}

// --- Changes ------------------------------------------------------------------------------

SetupApi::Result SetupApi::change(const char* type, JsonObjectConst message) {
  using Handler = Result (SetupApi::*)(JsonObjectConst);
  static constexpr struct {
    const char* type;
    Handler handler;
  } kHandlers[] = {
      {"search", &SetupApi::search},       {"connect", &SetupApi::connect},
      {"device", &SetupApi::changeDevice}, {"motor", &SetupApi::changeMotor},
      {"volume", &SetupApi::changeVolume}, {"forget", &SetupApi::forget},
  };
  for (const auto& entry : kHandlers) {
    if (!is(type, entry.type)) continue;
    if (!enabled_) return {"busy", "update or self-test is running"};
    return (this->*entry.handler)(message);
  }
  return {"bad-message", "unknown type of message"};
}

// Searching and connecting take time on the radio, which a train that has to stop needs.
bool SetupApi::somethingRuns() const {
  if (engine_.programRunning()) return true;
  for (size_t i = 0; const Device* device = registry_.at(i); ++i) {
    const auto* motor = device->as<MotorCapability>();
    if (motor && motor->speed() != 0) return true;
  }
  return false;
}

SoundCapability* SetupApi::speaker() const {
  const Device* device = registry_.findOnly(CapabilityType::Sound);
  return device ? device->as<SoundCapability>() : nullptr;
}

SetupApi::Result SetupApi::search(JsonObjectConst message) {
  if (!message["on"].is<bool>()) return {"bad-field", "on"};
  if (!message["on"].as<bool>()) {
    discovery_.stopScan();
    return {};
  }
  if (somethingRuns()) return {"x.running", "a motor or a program is running"};
  return discovery_.startScan() ? Result() : Result{"failed", "Bluetooth does not work"};
}

SetupApi::Result SetupApi::connect(JsonObjectConst message) {
  if (!message["index"].is<unsigned>() || !message["name"].is<const char*>()) {
    return {"bad-field", "index or name"};
  }
  if (somethingRuns()) return {"x.running", "a motor or a program is running"};
  const size_t index = message["index"].as<unsigned>();
  // Somebody may have started another search meanwhile, then the list is a different one.
  char name[kDisplayNameSize] = "";
  if (index < discovery_.foundCount()) copyName(name, discovery_.found(index));
  if (index >= discovery_.foundCount() || !is(name, message["name"].as<const char*>())) {
    return {"not-found", "not in the list any more"};
  }
  return discovery_.connect(index) ? Result() : Result{"x.no-room", "no free connection"};
}

SetupApi::Result SetupApi::changeDevice(JsonObjectConst message) {
  const char* device = message["device"] | "";
  const PairedDevice* paired = pairings_.config().find(device);
  if (!paired) return {"not-found", "no such device"};

  // First look at everything, then change: all or nothing.
  const JsonVariantConst name = message["name"];
  if (!name.isNull()) {
    const char* text = name | "";
    if (text[strspn(text, " ")] == '\0') return {"bad-field", "name"};
  }
  const JsonVariantConst symbol = message["symbol"];
  int chosen = -1;
  for (int i = 0; i < kDeviceSymbolCount; ++i) {
    if (is(symbol | "", kSymbolNames[i])) chosen = i;
  }
  if (!symbol.isNull() && chosen < 0) return {"unknown-value", "symbol"};

  const JsonVariantConst locomotive = message["locomotive"];
  int engine = -1;
  for (int i = 0; i < kLocomotiveCount; ++i) {
    if (is(locomotive | "", kLocomotiveNames[i])) engine = i;
  }
  if (!locomotive.isNull()) {
    if (paired->kind != DeviceKind::Hub) return {"bad-field", "not a train"};
    if (!speaker()) return {"bad-field", "this device makes no sounds"};
    if (engine < 0) return {"unknown-value", "locomotive"};
  }

  const JsonVariantConst step = message["step"];
  const JsonVariantConst green = message["greenStops"];
  const JsonVariantConst side = message["side"];
  const JsonVariantConst target = message["target"];  // null: nothing
  const bool forRemote = !step.isNull() || !green.isNull() || !side.isNull();
  if (forRemote && paired->kind != DeviceKind::Remote) return {"bad-field", "not a remote control"};
  if (!step.isNull()) {
    if (!step.is<int>()) return {"bad-field", "step"};
    if (step.as<int>() < 1 || step.as<int>() > 100) return {"out-of-range", "step"};
  }
  if (!green.isNull() && !green.is<bool>()) return {"bad-field", "greenStops"};
  if (!side.isNull()) {
    if (!side.is<int>()) return {"bad-field", "side"};
    if (side.as<int>() < 0 || side.as<int>() >= PairedDevice::kSides) {
      return {"out-of-range", "side"};
    }
    if (!target.isNull()) {
      const Device* operated = registry_.find(target | "");
      if (!operated || !canBeOperated(*operated)) return {"not-found", "target"};
    }
  }

  if (!name.isNull()) pairings_.rename(device, name.as<const char*>());
  if (chosen >= 0) pairings_.setSymbol(device, static_cast<DeviceSymbol>(chosen));
  if (engine >= 0) {
    pairings_.setLocomotive(device, static_cast<Locomotive>(engine));
    speaker()->play("horn", registry_.find(device));  // to try it, also if it was chosen before
  }
  if (!step.isNull()) pairings_.setStep(device, step.as<int>());
  if (!green.isNull()) pairings_.setGreenStops(device, green.as<bool>());
  if (!side.isNull()) pairings_.setTarget(device, side.as<int>(), target | "");
  return {};
}

SetupApi::Result SetupApi::changeMotor(JsonObjectConst message) {
  const char* motor = message["motor"] | "";
  const Device* device = registry_.find(motor);
  if (!device || !device->has(CapabilityType::Motor)) return {"not-found", "no such motor"};
  if (!message["max"].is<int>()) return {"bad-field", "max"};
  const int max = message["max"].as<int>();
  if (max < kMinMotorLimit || max > kMaxMotorLimit) return {"out-of-range", "max"};
  pairings_.setMotorLimit(motor, max);
  return pairings_.config().motorLimit(motor) == max ? Result() : Result{"failed", "no room"};
}

SetupApi::Result SetupApi::changeVolume(JsonObjectConst message) {
  if (!volume_) return {"bad-message", "this device makes no sounds"};
  if (!message["volume"].is<int>()) return {"bad-field", "volume"};
  const int volume = message["volume"].as<int>();
  if (volume < 0 || volume > VolumeControl::kLoudest) return {"out-of-range", "volume"};
  volume_->setVolume(volume);
  return {};
}

SetupApi::Result SetupApi::forget(JsonObjectConst message) {
  const char* device = message["device"] | "";
  if (!pairings_.config().find(device)) return {"not-found", "no such device"};
  LOG_I(kTag, "%s is forgotten", device);
  pairings_.forget(device, discovery_);
  return {};
}

// --- State --------------------------------------------------------------------------------

void SetupApi::sendState(uint32_t client, JsonVariantConst id) {
  JsonDocument message;
  message["t"] = "x.brinode.state";
  message["id"] = id;
  message["busy"] = !enabled_;
  message["searching"] = discovery_.scanning();
  if (volume_) message["volume"] = volume_->volume();

  const JsonArray found = message["found"].to<JsonArray>();
  for (size_t i = 0; i < discovery_.foundCount(); ++i) {
    const FoundDevice& device = discovery_.found(i);
    const JsonObject entry = found.add<JsonObject>();
    char name[kDisplayNameSize];
    copyName(name, device);
    entry["name"] = name;
    entry["kind"] = kindName(device.kind);
    entry["state"] = stateName(device.state);
  }

  const JsonArray devices = message["devices"].to<JsonArray>();
  const DeviceConfig& config = pairings_.config();
  for (size_t i = 0; i < config.count(); ++i) addDevice(devices.add<JsonObject>(), config.at(i));

  const JsonArray targets = message["targets"].to<JsonArray>();
  for (size_t i = 0; const Device* device = registry_.at(i); ++i) {
    if (!canBeOperated(*device)) continue;
    const JsonObject entry = targets.add<JsonObject>();
    entry["id"] = device->id();
    entry["kind"] = device->has(CapabilityType::Motor) ? "motor" : "light";
    entry["port"] = device->name();
    if (device->parent()) entry["owner"] = device->parent()->id();
  }
  send(client, message);
}

void SetupApi::addDevice(JsonObject out, const PairedDevice& paired) const {
  const bool isRemote = paired.kind == DeviceKind::Remote;
  const Device* device = registry_.find(paired.id);
  out["id"] = paired.id;
  out["kind"] = isRemote ? "remote" : "hub";
  out["role"] = paired.role;
  out["name"] = paired.name;
  out["symbol"] = kSymbolNames[static_cast<int>(paired.symbol)];
  out["online"] = device && device->connected();
  if (device && device->connected()) {
    const auto* battery = device->as<BatteryCapability>();
    if (battery && battery->level() >= 0) out["battery"] = battery->level();
  }
  if (isRemote) {
    out["step"] = paired.stepPercent;
    out["greenStops"] = paired.greenStops;
    const JsonArray sides = out["sides"].to<JsonArray>();
    for (const SideTarget& side : paired.sides) addSide(sides.add<JsonObject>(), side);
    return;
  }
  if (speaker()) out["locomotive"] = kLocomotiveNames[static_cast<int>(paired.locomotive)];
  // Only known once the hub has been connected since the last restart.
  const JsonArray motors = out["motors"].to<JsonArray>();
  for (size_t i = 0; const Device* port = registry_.at(i); ++i) {
    if (!device || port->parent() != device || !port->has(CapabilityType::Motor)) continue;
    const JsonObject motor = motors.add<JsonObject>();
    motor["id"] = port->id();
    motor["port"] = port->name();
    motor["max"] = pairings_.config().motorLimit(port->id());
  }
}

// Its target may be missing in "targets": then the hub is off since the last restart.
void SetupApi::addSide(JsonObject out, const SideTarget& side) const {
  if (side.mode != SideTarget::Mode::Device) return;
  out["target"] = side.device;
  const DeviceConfig& config = pairings_.config();
  for (size_t i = 0; i < config.count(); ++i) {
    if (belongsTo(side.device, config.at(i).id)) out["owner"] = config.at(i).id;
  }
}

void SetupApi::answer(uint32_t client, JsonVariantConst id, const Result& result) {
  if (!id.is<uint32_t>()) return;
  JsonDocument message;
  message["t"] = result.code ? "error" : "ok";
  message["id"] = id;
  if (result.code) {
    message["code"] = result.code;
    message["msg"] = result.text;
  }
  send(client, message);
}

void SetupApi::send(uint32_t client, const JsonDocument& message) {
  if (message.overflowed() || measureJson(message) >= sizeof(out_)) {
    LOG_E(kTag, "no memory for a message");
    return;
  }
  channel_.send(client, out_, serializeJson(message, out_, sizeof(out_)));
}

}  // namespace lpu
