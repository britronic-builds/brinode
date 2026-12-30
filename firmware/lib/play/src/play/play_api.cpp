#include "play/play_api.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace lpu {

namespace {

constexpr char kTag[] = "play";
constexpr char kLanguageKey[] = "play_lang";
constexpr char kLevelKey[] = "play_level";
constexpr int kDepth = 4;  // of the steps in a program
// A light that shines in several colors at once.
constexpr char kNoColor[] = "none";
constexpr uint32_t kBlinkMs = 250;  // on, and as long off: twice a second

struct Symbol {
  const char* name;
  int percent;
};
// Defaults of the manifest, which does not list them for that reason.
constexpr Symbol kLevels[] = {{"off", 0}, {"dim", 30}, {"bright", 100}};

bool is(const char* a, const char* b) { return strcmp(a, b) == 0; }

// Symbol or whole number between `low` and 100. nullptr if it is fine, otherwise the error code.
const char* readPercent(JsonVariantConst value, const Symbol (&symbols)[3], int low, int& percent) {
  if (value.is<const char*>()) {
    for (const Symbol& symbol : symbols) {
      if (!is(symbol.name, value.as<const char*>())) continue;
      percent = symbol.percent;
      return nullptr;
    }
    return "unknown-value";
  }
  if (!value.is<int>()) return "bad-field";
  percent = value.as<int>();
  return percent < low || percent > 100 ? "out-of-range" : nullptr;
}

bool isId(JsonVariantConst id) { return id.is<uint32_t>(); }

}  // namespace

// --- Clients ------------------------------------------------------------------------------

void PlayApi::begin() {
  library_.begin(text_, sizeof(text_));
  registry_.addListener(*this);
}

void PlayApi::onClientJoined(uint32_t client) {
  uint32_t* slot = nullptr;
  for (uint32_t& known : clients_) {
    if (known == 0 && !slot) slot = &known;
  }
  if (!slot) return;  // the channel does not let in more
  *slot = client;
  LOG_I(kTag, "editor %u connected", static_cast<unsigned>(client));

  JsonDocument message;
  message["t"] = "hello";
  message["v"] = 1;
  message["engine"] = BRICODE_VERSION;
  JsonObject limits = message["limits"].to<JsonObject>();
  limits["bytes"] = ProgramRunner::kMaxProgram;
  limits["rules"] = bricode::kMaxRules;
  limits["steps"] = bricode::kMaxSteps;
  limits["depth"] = kDepth;
  limits["variables"] = 0;
  send(client, message);

  syncRoles();
  sendManifest(client);

  sendPrograms(client, JsonVariantConst());
  sendRun(client);

  for (Role& role : roles_) {
    if (role.name[0]) sendStates(client, role, true);
  }
  sendStates(client, leds_, true);
}

void PlayApi::onClientLeft(uint32_t client) {
  for (uint32_t& known : clients_) {
    if (known == client) known = 0;
  }
  LOG_I(kTag, "editor %u gone", static_cast<unsigned>(client));
  for (Role& role : roles_) {
    if (!role.name[0] || role.driver != client) continue;
    role.driver = 0;
    const Device* device = registry_.find(role.driven);
    MotorCapability* motor = device ? device->as<MotorCapability>() : nullptr;
    // Somebody else may have taken over with the remote control or at the display.
    if (!motor || motor->commandCount() != role.command || motor->speed() == 0) continue;
    LOG_I(kTag, "%s stopped with it", role.name);
    motor->stop();
  }
}

bool PlayApi::hasClients() const {
  for (const uint32_t known : clients_) {
    if (known != 0) return true;
  }
  return false;
}

void PlayApi::onMessageLost() {
  LOG_W(kTag, "a message got lost, everything stops");
  engine_.stopAll();
}

void PlayApi::onClientMessage(uint32_t client, const char* text, size_t length) {
  bool known = false;
  for (const uint32_t other : clients_) known = known || other == client;
  if (!known || client == 0) return;

  JsonDocument document;
  if (deserializeJson(document, text, length,
                      DeserializationOption::NestingLimit(ProgramRunner::kNesting)) ||
      !document.is<JsonObject>()) {
    LOG_W(kTag, "unreadable message");
    return answer(client, JsonVariantConst(), {"bad-json", "not a JSON object", nullptr});
  }
  const JsonObjectConst message = document.as<JsonObjectConst>();
  const JsonVariantConst id = message["id"];
  const char* type = message["t"] | "";

  if (is(type, "stop") || is(type, "program.stop")) {
    engine_.stopAll();
    answer(client, id, {});
  } else if (is(type, "do")) {
    answer(client, id, act(client, message));
  } else if (is(type, "settings.get")) {
    if (isId(id)) sendSettings(client, id);
  } else if (is(type, "settings.set")) {
    const Result result = changeSettings(message["settings"]);
    answer(client, id, result);
    if (!result.code) sendSettings(0, JsonVariantConst());
  } else if (strncmp(type, "program.", 8) == 0) {
    onProgramMessage(client, type + 8, message);
  } else {
    answer(client, id, {"bad-message", "unknown type of message", nullptr});
  }
}

void PlayApi::setEnabled(bool enabled) {
  enabled_ = enabled;
  onlyMotor_[0] = '\0';
  if (enabled) return;
  if (runner_.running()) runner_.stopProgram();
  endActions();
}

void PlayApi::enableOnly(const char* motorId) {
  enabled_ = true;
  snprintf(onlyMotor_, sizeof(onlyMotor_), "%s", motorId);
}

// --- Actions ------------------------------------------------------------------------------

PlayApi::Result PlayApi::act(uint32_t client, JsonObjectConst message) {
  const char* op = message["op"] | "";
  if (is(op, "stop.all")) {
    engine_.stopAll();
    return {};
  }
  const bool isMotor = is(op, "motor.run") || is(op, "motor.stop");
  const bool isLight = is(op, "light.set");
  const bool isRgb = is(op, "rgb.set");
  const bool isAct = is(op, "act");
  const bool isSound = is(op, "sound.play");
  if (!isMotor && !isLight && !isRgb && !isAct && !isSound) {
    // Actions of the format for which there is no device here.
    if (is(op, "position.set")) {
      return {"missing-capability", "no device can do that", "op"};
    }
    return {"unknown-op", "unknown action", "op"};
  }
  if (!message["dev"].isNull() && !message["dev"].is<const char*>()) {
    return {"bad-field", "not a role", "dev"};
  }
  const char* wanted = message["dev"] | static_cast<const char*>(nullptr);
  const char* action = message["name"] | "";
  if (isAct && (wanted ? is(wanted, kDisplayRole) : sceneOf(action) != Scene::None)) {
    return tryScene(action);
  }

  syncRoles();
  const auto fits = [&](const RoleDevices& devices) {
    return isMotor   ? devices.motor != nullptr
           : isSound ? devices.motor != nullptr && speaker() != nullptr
           : isLight ? devices.light != nullptr
                     : devices.rgb != nullptr;
  };
  const char* target = nullptr;
  RoleDevices devices;
  bool ambiguous = false;
  const auto consider = [&](const char* name, const RoleDevices& candidate) {
    // Without a role, an effect means whoever has it: only the lamps of this device have them all.
    const bool offered =
        fits(candidate) && (!isAct || candidate.show || !effectOf(action) || is(action, kBlink));
    if (!candidate.usable() || (wanted ? !is(wanted, name) : !offered)) return;
    ambiguous = target != nullptr;
    target = name;
    devices = candidate;
  };
  const DeviceConfig& config = pairings_.config();
  for (size_t i = 0; i < config.count(); ++i) {
    consider(config.at(i).role, lpu::devicesOf(config.at(i), registry_));
  }
  consider(kLedsRole, ledsOf(pairings_, registry_));
  if (ambiguous) return {"ambiguous-role", "several devices can do that", "dev"};
  if (!target) {
    return wanted ? Result{"unknown-role", "no such device", "dev"}
                  : Result{"missing-capability", "no device can do that", "op"};
  }
  if (!fits(devices)) return {"missing-capability", "the device cannot do that", "op"};
  Role* role = roleOf(target);
  if (!role) return {"failed", "no room", nullptr};

  if (is(op, "motor.stop")) {
    devices.motor->stop();
    role->heldSpeed = 0;
    return {};
  }
  if (!enabled_) return {"busy", "update or self-test is running", nullptr};
  if (!devices.online()) return {"failed", "the device is not connected", nullptr};
  if (isMotor) return runMotor(client, message, devices, *role);
  if (isLight) return setLight(message, *devices.light);
  if (isAct && devices.show) return startEffect(message, *devices.show, *role);
  if (isAct) return startBlinking(message, *devices.rgb, *role);
  if (isSound) return playSound(message, *speaker(), devices.motorDevice);
  return setColor(message, *devices.rgb, *role);
}

PlayApi::Result PlayApi::runMotor(uint32_t client, JsonObjectConst message,
                                  const RoleDevices& devices, Role& role) {
  if (onlyMotor_[0] && !is(devices.motorDevice->id(), onlyMotor_)) {
    return {"busy", "self-test with another motor is running", nullptr};
  }
  int percent = 0;
  Symbol speeds[SpeedTable::kCount];
  const PairedDevice* paired = pairings_.find(*devices.hub);
  const SpeedTable table = paired ? paired->speeds : SpeedTable();
  for (int i = 0; i < SpeedTable::kCount; ++i) speeds[i] = {kSpeedNames[i], table.percent[i]};
  if (const char* code = readPercent(message["speed"], speeds, -100, percent)) {
    return {code, "speed", "speed"};
  }
  if (!message["dir"].isNull()) {
    const char* direction = message["dir"] | "";
    if (is(direction, "rev")) {
      percent = -percent;
    } else if (!is(direction, "fwd")) {
      return {"bad-field", "direction", "dir"};
    }
  }
  devices.motor->setSpeed(percent);  // within its top speed
  role.driver = client;
  role.command = devices.motor->commandCount();
  snprintf(role.driven, sizeof(role.driven), "%s", devices.motorDevice->id());
  return {};
}

PlayApi::Result PlayApi::setLight(JsonObjectConst message, LightCapability& light) {
  int percent = 0;
  if (const char* code = readPercent(message["level"], kLevels, 0, percent)) {
    return {code, "brightness", "level"};
  }
  light.setBrightness(percent);
  return {};
}

// The one speaker belongs to every train that has a motor.
SoundCapability* PlayApi::speaker() const {
  const Device* device = registry_.findOnly(CapabilityType::Sound);
  return device ? device->as<SoundCapability>() : nullptr;
}

PlayApi::Result PlayApi::playSound(JsonObjectConst message, SoundCapability& sound,
                                   const Device* train) {
  const char* wanted = message["sound"] | static_cast<const char*>(nullptr);
  if (!wanted) return {"bad-field", "sound", "sound"};
  for (const char* name : kPlaySounds) {
    if (is(name, wanted) && sound.play(name, train)) return {};
  }
  return {"unknown-value", "sound", "sound"};
}

PlayApi::Result PlayApi::setColor(JsonObjectConst message, RgbCapability& rgb, Role& role) {
  const char* name = message["color"] | static_cast<const char*>(nullptr);
  if (!name) return {"bad-field", "color", "color"};
  if (!setColor(name, rgb, role)) return {"unknown-value", "color", "color"};
  return {};
}

bool PlayApi::setColor(const char* name, RgbCapability& rgb, Role& role) {
  for (const Color color : kPlayColors) {
    if (!is(name, colorName(color))) continue;
    role.blinks = false;
    rgb.setColor(color);
    role.color = colorName(color);
    return true;
  }
  return false;
}

PlayApi::Result PlayApi::startBlinking(JsonObjectConst message, RgbCapability& rgb, Role& role) {
  if (!is(message["name"] | "", kBlink)) return {"unknown-value", "action", "name"};
  const char* color = message["args"]["color"] | static_cast<const char*>(nullptr);
  if (!color) return {"bad-field", "color", "color"};
  if (!startBlinking(color, rgb, role)) return {"unknown-value", "color", "color"};
  return {};
}

bool PlayApi::startBlinking(const char* color, RgbCapability& rgb, Role& role) {
  if (is(color, colorName(Color::Off)) || !setColor(color, rgb, role)) return false;
  role.blinks = role.lit = true;
  role.nextBlinkMs = nowMs_ + kBlinkMs;
  return true;
}

PlayApi::Result PlayApi::startEffect(JsonObjectConst message, LightShowCapability& show,
                                     Role& role) {
  const char* name = message["name"] | "";
  const EffectAction* effect = effectOf(name);
  if (!effect) return {"unknown-value", "action", "name"};
  const char* color = message["args"]["color"] | static_cast<const char*>(nullptr);
  if (!color && effect->effect != LightEffect::Rainbow) return {"bad-field", "color", "color"};
  if (!startEffect(name, color, show, role)) return {"unknown-value", "color", "color"};
  return {};
}

// `color` may be nullptr, which only the rainbow accepts.
bool PlayApi::startEffect(const char* name, const char* color, LightShowCapability& show,
                          Role& role) {
  const EffectAction* effect = effectOf(name);
  if (!effect) return false;
  if (effect->effect == LightEffect::Rainbow) {
    show.show(effect->effect, Color::Off);
    role.color = kNoColor;
    return true;
  }
  for (const Color known : kPlayColors) {
    if (!color || known == Color::Off || !is(color, colorName(known))) continue;
    show.show(effect->effect, known);
    role.color = colorName(known);
    return true;
  }
  return false;
}

void PlayApi::blink(uint32_t nowMs) {
  for (Role& role : roles_) {
    if (!role.blinks || static_cast<int32_t>(nowMs - role.nextBlinkMs) < 0) continue;
    role.nextBlinkMs = nowMs + kBlinkMs;
    const RoleDevices devices = devicesOf(role.name);
    if (!devices.online() || !devices.rgb) {
      role.blinks = false;
      continue;
    }
    role.lit = !role.lit;
    for (const Color color : kPlayColors) {
      if (is(role.color, colorName(color))) devices.rgb->setColor(role.lit ? color : Color::Off);
    }
  }
}

PlayApi::Result PlayApi::tryScene(const char* name) {
  const Scene scene = sceneOf(name);
  if (scene == Scene::None) return {"unknown-value", "action", "name"};
  if (!enabled_) return {"busy", "update or self-test is running"};
  if (programWaits_) return {"busy", "a program shows a scene"};
  scenes_.show(scene, kTryoutMs);
  return {};
}

void PlayApi::showScene(Scene scene) {
  scenes_.show(scene);
  programWaits_ = true;
  release_ = false;
  for (Role& role : roles_) {
    const RoleDevices devices = devicesOf(role.name);
    // A train that the scene before has stopped is still held.
    if (!devices.motor || devices.motor->speed() == 0) continue;
    role.heldSpeed = devices.motor->speed();
    devices.motor->setSpeed(0);
    role.heldCommand = devices.motor->commandCount();
    snprintf(role.held, sizeof(role.held), "%s", devices.motorDevice->id());
  }
}

void PlayApi::updateScene(uint32_t nowMs) {
  if (release_) releaseTrains();
  if (!scenes_.update(nowMs) || !programWaits_) return;
  programWaits_ = false;
  runner_.report(kDisplayRole, kTappedEvent);
  // First the program goes on: perhaps its next step stops the train or shows another scene.
  release_ = true;
}

void PlayApi::releaseTrains() {
  release_ = false;
  for (Role& role : roles_) {
    if (role.heldSpeed == 0) continue;
    const Device* device = registry_.find(role.held);
    MotorCapability* motor = device ? device->as<MotorCapability>() : nullptr;
    // Not if somebody has driven it by hand or stopped it meanwhile.
    if (motor && motor->commandCount() == role.heldCommand) motor->setSpeed(role.heldSpeed);
    role.heldSpeed = 0;
  }
}

void PlayApi::endActions() {
  scenes_.close();
  programWaits_ = release_ = false;
  if (const Device* lamps = registry_.findOnly(CapabilityType::LightShow)) {
    lamps->as<LightShowCapability>()->freeze();
  }
  for (Role& role : roles_) role.heldSpeed = 0;
  for (Role& role : roles_) {
    if (!role.blinks) continue;
    const RoleDevices devices = devicesOf(role.name);
    role.blinks = false;
    if (!role.lit && devices.online() && devices.rgb) setColor(role.color, *devices.rgb, role);
  }
}

RoleDevices PlayApi::devicesOf(const char* role) const {
  if (is(role, kLedsRole)) return ledsOf(pairings_, registry_);
  const DeviceConfig& config = pairings_.config();
  for (size_t i = 0; i < config.count(); ++i) {
    if (is(config.at(i).role, role)) return lpu::devicesOf(config.at(i), registry_);
  }
  return {};
}

// --- Programs -----------------------------------------------------------------------------

void PlayApi::onProgramMessage(uint32_t client, const char* type, JsonObjectConst message) {
  const JsonVariantConst id = message["id"];
  if (is(type, "list")) {
    if (isId(id)) sendPrograms(client, id);
  } else if (is(type, "run")) {
    answer(client, id, runProgram(message));
  } else if (is(type, "put")) {
    ProgramId program;
    const Result result = putProgram(message, program);
    answer(client, id, result, program.text);
    if (!result.code) sendPrograms(0, JsonVariantConst());
  } else if (is(type, "get")) {
    const char* program = message["program"] | "";
    const size_t length = library_.read(program, text_, sizeof(text_));
    if (length == 0) return answer(client, id, {"not-found", "no such program"});
    if (!isId(id)) return;
    JsonDocument reply;
    reply["t"] = "program";
    reply["id"] = id;
    reply["program"] = program;
    reply["data"] = serialized(static_cast<const char*>(text_), length);
    send(client, reply);
  } else if (is(type, "delete")) {
    const char* program = message["program"] | "";
    if (!enabled_) return answer(client, id, {"busy", "update or self-test is running"});
    if (!program[0] || !library_.contains(program)) {
      return answer(client, id, {"not-found", "no such program"});
    }
    if (!library_.remove(program)) return answer(client, id, {"failed", "not deleted"});
    answer(client, id, {});
    sendPrograms(0, JsonVariantConst());
  } else {
    answer(client, id, {"bad-message", "unknown type of message"});
  }
}

PlayApi::Result PlayApi::takeText(JsonVariantConst program, size_t& length) {
  if (!program.is<JsonObjectConst>()) return {"bad-message", "data is not a program"};
  length = measureJson(program);
  if (length > ProgramRunner::kMaxProgram) return {"too-large", "program too long"};
  serializeJson(program, text_, sizeof(text_));
  return {};
}

namespace {

// `Result` of what the engine says.
template <typename Result>
Result resultOf(const bricode::LoadResult& loaded) {
  if (loaded.ok()) return {};
  Result result;
  result.code = bricode::errorName(loaded.code);
  result.text = "program not accepted";
  result.field = loaded.field;
  result.rule = loaded.rule;
  result.path = loaded.path;
  return result;
}

}  // namespace

PlayApi::Result PlayApi::putProgram(JsonObjectConst message, ProgramId& id) {
  if (!enabled_) return {"busy", "update or self-test is running"};
  if (message["program"].isNull()) {
    id = library_.newId();
  } else {
    const char* wanted = message["program"] | "";
    if (!ProgramLibrary::isValidId(wanted)) return {"bad-message", "program is not an ID"};
    snprintf(id.text, sizeof(id.text), "%s", wanted);
  }
  size_t length = 0;
  const Result taken = takeText(message["data"], length);
  if (taken.code) return taken;
  const bricode::LoadResult checked = runner_.check(text_, length);
  if (!checked.ok()) return resultOf<Result>(checked);
  if (!library_.write(id.text, message["data"], text_, length)) {
    return {"storage-full", "program not stored"};
  }
  return {};
}

PlayApi::Result PlayApi::runProgram(JsonObjectConst message) {
  if (message["program"].isNull() == message["data"].isNull()) {
    return {"bad-message", "either program or data"};
  }
  if (!enabled_) return {"busy", "update or self-test is running"};
  size_t length = 0;
  const char* id = message["program"] | "";
  if (message["data"].isNull()) {
    length = library_.read(id, text_, sizeof(text_));
    if (length == 0) return {"not-found", "no such program"};
  } else {
    const Result taken = takeText(message["data"], length);
    if (taken.code) return taken;
  }
  return resultOf<Result>(runner_.run(id, text_, length));
}

ProgramShelf::StartResult PlayApi::startProgram(const char* id) {
  if (!enabled_) return StartResult::Busy;
  const size_t length = library_.read(id, text_, sizeof(text_));
  if (length == 0) return StartResult::Missing;
  const bricode::LoadResult result = runner_.run(id, text_, length);
  if (result.ok()) return StartResult::Started;
  LOG_W(kTag, "\"%s\" not started: %s", id, bricode::errorName(result.code));
  return StartResult::Refused;
}

bool PlayApi::perform(const bricode::Action& action) {
  syncRoles();
  if (is(action.dev, kDisplayRole)) {
    const Scene scene = action.op == bricode::Op::Act ? sceneOf(action.name) : Scene::None;
    if (scene != Scene::None) showScene(scene);
    return scene != Scene::None;
  }
  const RoleDevices devices = devicesOf(action.dev);
  Role* role = roleOf(action.dev);
  if (!role) return false;
  if (action.op == bricode::Op::MotorStop) {  // is repeated once the hub is back
    role->heldSpeed = 0;
    if (devices.motor) devices.motor->stop();
    return devices.motor && devices.online();
  }
  if (action.op == bricode::Op::SoundStop) {
    if (SoundCapability* sound = speaker()) sound->stop();
    return true;
  }
  if (!devices.online()) return false;
  switch (action.op) {
    case bricode::Op::SoundPlay:
      return speaker() && speaker()->play(action.name, devices.motorDevice);
    case bricode::Op::MotorRun:
      if (!devices.motor) return false;
      if (onlyMotor_[0] && !is(devices.motorDevice->id(), onlyMotor_)) return false;
      devices.motor->setSpeed(action.value);
      role->driver = 0;  // goes on without the tablet
      return true;
    case bricode::Op::LightSet:
      if (!devices.light) return false;
      devices.light->setBrightness(action.value);
      return true;
    case bricode::Op::RgbSet:
      return devices.rgb && setColor(action.name, *devices.rgb, *role);
    case bricode::Op::Act:
      if (devices.show) {
        return startEffect(action.name, action.argCount == 1 ? action.args[0].text : nullptr,
                           *devices.show, *role);
      }
      return devices.rgb && is(action.name, kBlink) && action.argCount == 1 &&
             action.args[0].text && startBlinking(action.args[0].text, *devices.rgb, *role);
    default:
      return false;
  }
}

// --- Settings -----------------------------------------------------------------------------

const char* PlayApi::language() {
  if (!language_[0]) {
    char stored[sizeof(language_)];
    const bool known = store_.getString(kLanguageKey, stored, sizeof(stored)) && is(stored, "en");
    snprintf(language_, sizeof(language_), "%s", known ? "en" : "de");
  }
  return language_;
}

int PlayApi::level() {
  if (level_ < 0) {
    char stored[4] = "";
    const bool known = store_.getString(kLevelKey, stored, sizeof(stored));
    level_ = known && stored[0] >= '0' && stored[0] <= '0' + kMaxPlayLevel ? stored[0] - '0' : 0;
  }
  return level_;
}

PlayApi::Result PlayApi::changeSettings(JsonObjectConst settings) {
  if (settings.isNull()) return {"bad-message", "settings are missing", nullptr};
  // First look at everything, then change: all or nothing.
  const char* chosen = nullptr;
  int chosenLevel = level();
  for (const JsonPairConst entry : settings) {
    if (is(entry.key().c_str(), "level")) {
      if (!entry.value().is<int>()) return {"bad-field", "level", "level"};
      chosenLevel = entry.value().as<int>();
      if (chosenLevel < 0 || chosenLevel > kMaxPlayLevel) {
        return {"unsupported-level", "level", "level"};
      }
    } else if (is(entry.key().c_str(), "lang")) {
      chosen = entry.value() | "";
      if (!is(chosen, "de") && !is(chosen, "en")) return {"unknown-value", "language", "lang"};
    } else if (is(entry.key().c_str(), "devices")) {
      const Result result = readDevices(entry.value(), nullptr);
      if (result.code) return result;
    } else {
      return {"bad-field", "this setting cannot be changed here", nullptr};
    }
  }
  if (!settings["devices"].isNull()) readDevices(settings["devices"], &pairings_);
  if (chosen && !is(chosen, language())) {
    snprintf(language_, sizeof(language_), "%s", chosen);
    if (!store_.putString(kLanguageKey, chosen)) LOG_W(kTag, "language not stored");
  }
  if (chosenLevel != level()) {
    level_ = chosenLevel;
    const char text[] = {static_cast<char>('0' + chosenLevel), '\0'};
    if (!store_.putString(kLevelKey, text)) LOG_W(kTag, "level not stored");
  }
  return {};
}

// Checks the speeds of the trains and, if `target` is given, changes them.
PlayApi::Result PlayApi::readDevices(JsonVariantConst devices, Pairings* target) {
  if (!devices.is<JsonObjectConst>()) return {"bad-field", "devices", "devices"};
  for (const JsonPairConst entry : devices.as<JsonObjectConst>()) {
    const DeviceConfig& config = pairings_.config();
    const PairedDevice* paired = nullptr;
    for (size_t i = 0; i < config.count(); ++i) {
      const bool isHub = config.at(i).kind == DeviceKind::Hub;
      if (isHub && is(config.at(i).role, entry.key().c_str())) paired = &config.at(i);
    }
    if (!paired) return {"unknown-role", "no such device", "devices"};
    if (!entry.value().is<JsonObjectConst>()) return {"bad-field", "devices", "devices"};
    SpeedTable speeds = paired->speeds;
    for (const JsonPairConst value : entry.value().as<JsonObjectConst>()) {
      // The top speed is set at the display.
      if (!is(value.key().c_str(), "speeds") || !value.value().is<JsonObjectConst>()) {
        return {"bad-field", "only speeds can be changed here", "devices"};
      }
      for (const JsonPairConst speed : value.value().as<JsonObjectConst>()) {
        int index = 0;
        while (index < SpeedTable::kCount && !is(speed.key().c_str(), kSpeedNames[index])) ++index;
        if (index == SpeedTable::kCount) return {"unknown-value", "speed", "speeds"};
        if (!speed.value().is<int>()) return {"bad-field", "speed", "speeds"};
        const int percent = speed.value().as<int>();
        if (percent < 1 || percent > 100) return {"out-of-range", "speed", "speeds"};
        speeds.percent[index] = static_cast<uint8_t>(percent);
      }
    }
    if (target) target->setSpeeds(paired->id, speeds);
  }
  return {};
}

void PlayApi::sendSettings(uint32_t client, JsonVariantConst id) {
  JsonDocument message;
  message["t"] = "settings";
  if (isId(id)) message["id"] = id;
  message["settings"]["level"] = level();
  message["settings"]["lang"] = language();
  JsonObject devices = message["settings"]["devices"].to<JsonObject>();
  const DeviceConfig& config = pairings_.config();
  for (size_t i = 0; i < config.count(); ++i) {
    if (config.at(i).kind != DeviceKind::Hub) continue;
    JsonObject speeds = devices[config.at(i).role]["speeds"].to<JsonObject>();
    for (int k = 0; k < SpeedTable::kCount; ++k) {
      speeds[kSpeedNames[k]] = config.at(i).speeds.percent[k];
    }
  }
  send(client, message);
}

// --- State --------------------------------------------------------------------------------

PlayApi::Role* PlayApi::roleOf(const char* name) {
  if (is(name, leds_.name)) return &leds_;
  for (Role& role : roles_) {
    if (is(role.name, name)) return &role;
  }
  return nullptr;
}

// Entries for exactly the roles there are.
void PlayApi::syncRoles() {
  const DeviceConfig& config = pairings_.config();
  for (Role& role : roles_) {
    bool exists = false;
    for (size_t i = 0; i < config.count(); ++i) exists = exists || is(config.at(i).role, role.name);
    if (!exists) role = Role();
  }
  for (size_t i = 0; i < config.count(); ++i) {
    if (roleOf(config.at(i).role)) continue;
    if (Role* free = roleOf("")) {
      snprintf(free->name, sizeof(free->name), "%s", config.at(i).role);
    }
  }
}

void PlayApi::update(uint32_t nowMs) {
  nowMs_ = nowMs;
  blink(nowMs);
  updateScene(nowMs);
  if (static_cast<int32_t>(nowMs - nextRunMs_) >= 0 && runner_.takeChange()) {
    nextRunMs_ = nowMs + kRunReportMs;
    sendRun(0);
  }
  if (static_cast<int32_t>(nowMs - nextReportMs_) < 0) return;
  nextReportMs_ = nowMs + kReportMs;
  syncRoles();
  const uint32_t signature = manifestSignature(pairings_, registry_);
  if (signature != signature_) {
    signature_ = signature;
    sendManifest(0);
  }
  for (Role& role : roles_) {
    // Plugged in again, the motor counts its commands from the start.
    if (role.driver != 0 && !registry_.find(role.driven)) role.driver = 0;
    if (role.name[0]) sendStates(0, role, false);
  }
  sendStates(0, leds_, false);
}

// `all`: also what the others know already, for a new client.
void PlayApi::sendStates(uint32_t client, Role& role, bool all) {
  const RoleDevices devices = devicesOf(role.name);
  // A hub that comes back shows the color of its remote control or none.
  if (!devices.online() && &role != &leds_) role.color = role.reported = nullptr;

  JsonDocument value;
  if (devices.motor && (all || devices.motor->speed() != role.motor)) {
    if (!all) role.motor = devices.motor->speed();
    value.set(devices.motor->speed());
    sendState(client, role.name, "motor", value);
  }
  if (devices.light && (all || devices.light->brightness() != role.light)) {
    if (!all) role.light = devices.light->brightness();
    value.set(devices.light->brightness());
    sendState(client, role.name, "light", value);
  }
  if (devices.rgb && role.color && (all || role.color != role.reported)) {
    if (!all) role.reported = role.color;
    value.set(role.color);
    sendState(client, role.name, "rgb", value);
  }
}

const PairedDevice* PlayApi::remoteOf(const char* id) const {
  const DeviceConfig& config = pairings_.config();
  for (size_t i = 0; i < config.count(); ++i) {
    const PairedDevice& paired = config.at(i);
    if (paired.kind == DeviceKind::Remote && is(paired.id, id)) return &paired;
  }
  return nullptr;
}

void PlayApi::onDeviceEvent(const DeviceEvent& event) {
  if (event.type != DeviceEvent::Type::ButtonPressed) return;
  const PairedDevice* remote = remoteOf(event.device->id());
  const RemoteButton* button = remoteButtonOf(static_cast<RemoteKey>(event.value));
  if (!remote || !button) return;
  runner_.reportButton(remote->role, *button);
  JsonDocument value;
  value.set(button->name);
  sendState(0, remote->role, "button", value);
}

bool PlayApi::claims(const char* remote, RemoteKey key) const {
  const PairedDevice* paired = remoteOf(remote);
  const RemoteButton* button = remoteButtonOf(key);
  return paired && button && runner_.usesButton(paired->role, *button);
}

// --- Messages -----------------------------------------------------------------------------

void PlayApi::answer(uint32_t client, JsonVariantConst id, const Result& result,
                     const char* program) {
  if (result.code) LOG_W(kTag, "%s: %s", result.code, result.text);
  if (!isId(id)) return;
  JsonDocument message;
  message["t"] = result.code ? "error" : "ok";
  message["id"] = id;
  if (result.code) {
    message["code"] = result.code;
    message["msg"] = result.text;
    if (result.rule >= 0) message["at"]["rule"] = result.rule;
    if (result.path.length > 0) writePath(message["at"]["path"].to<JsonArray>(), result.path);
    if (result.field) message["at"]["field"] = result.field;
  } else if (program) {
    message["program"] = program;
  }
  send(client, message);
}

void PlayApi::sendPrograms(uint32_t client, JsonVariantConst id) {
  JsonDocument message;
  message["t"] = "programs";
  if (isId(id)) message["id"] = id;
  library_.writeList(message["programs"].to<JsonArray>());
  send(client, message);
}

void PlayApi::sendRun(uint32_t client) {
  JsonDocument message;
  runner_.writeState(message);
  send(client, message);
}

void PlayApi::sendState(uint32_t client, const char* role, const char* key,
                        JsonVariantConst value) {
  JsonDocument message;
  message["t"] = "state";
  message["dev"] = role;
  message["key"] = key;
  message["value"] = value;
  send(client, message);
}

void PlayApi::sendManifest(uint32_t client) {
  const size_t length =
      writeManifest(pairings_, registry_, ManifestForm::Message, out_, sizeof(out_));
  if (length == 0) {
    LOG_E(kTag, "manifest too long");
    return;
  }
  sendText(client, length);
}

void PlayApi::send(uint32_t client, const JsonDocument& message) {
  if (message.overflowed() || measureJson(message) >= sizeof(out_)) {
    LOG_E(kTag, "message too long");
    return;
  }
  sendText(client, serializeJson(message, out_, sizeof(out_)));
}

void PlayApi::sendText(uint32_t client, size_t length) {
  for (const uint32_t known : clients_) {
    if (known != 0 && (client == 0 || client == known)) channel_.send(known, out_, length);
  }
}

}  // namespace lpu
