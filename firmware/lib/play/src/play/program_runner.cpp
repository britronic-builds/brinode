#include "play/program_runner.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace lpu {

namespace {
constexpr char kTag[] = "program";

uint8_t bitOf(const RemoteButton& button) {
  return static_cast<uint8_t>(1u << static_cast<uint8_t>(button.key));
}
}  // namespace

void writePath(JsonArray out, const bricode::StepPath& path) {
  for (uint8_t i = 0; i < path.length; ++i) out.add(path.index[i]);
}

void ProgramRunner::followDevices() {
  const uint32_t signature = abilitySignature(pairings_, registry_);
  if (hasManifest_ && signature == signature_) return;
  signature_ = signature;
  hasManifest_ = true;  // not again before the next change, even if it fails
  if (running()) LOG_W(kTag, "stopped, the devices have changed");
  const size_t length =
      writeManifest(pairings_, registry_, ManifestForm::Alone, manifest_, sizeof(manifest_));
  if (length == 0) {
    LOG_E(kTag, "manifest too long");
    engine_.stop();
    return;
  }
  for (bricode::Engine* engine : {&engine_, &checker_}) {
    const bricode::LoadResult result = engine->setManifest(manifest_, length);
    if (!result.ok()) LOG_E(kTag, "manifest: %s", bricode::errorName(result.code));
  }
}

bricode::LoadResult ProgramRunner::check(const char* text, size_t length) {
  followDevices();
  return checker_.load(text, length);
}

bricode::LoadResult ProgramRunner::run(const char* id, const char* text, size_t length) {
  followDevices();
  const bricode::LoadResult result = engine_.load(text, length);
  if (!result.ok()) return result;
  snprintf(id_, sizeof(id_), "%s", id);
  memset(buttons_, 0, sizeof(buttons_));
  JsonDocument program;
  deserializeJson(program, text, length, DeserializationOption::NestingLimit(kNesting));
  collectButtons(program);
  target_.endActions();
  engine_.start();
  LOG_I(kTag, "started \"%s\", %u bytes", id_, static_cast<unsigned>(length));
  return result;
}

// Triggers stand in front of a rule and in the step "wait.until".
void ProgramRunner::collectButtons(JsonVariantConst node) {
  for (JsonVariantConst item : node.as<JsonArrayConst>()) collectButtons(item);
  const JsonObjectConst object = node.as<JsonObjectConst>();
  for (JsonPairConst item : object) collectButtons(item.value());
  if (strcmp(object["type"] | "", "button") != 0) return;
  const RemoteButton* button = remoteButtonOf(object["button"] | "");
  if (!button) return;
  // Without "dev" there is only one remote control, otherwise the engine had refused the program.
  const char* role = object["dev"] | "";
  const DeviceConfig& config = pairings_.config();
  for (size_t i = 0; i < config.count(); ++i) {
    if (!role[0] || strcmp(config.at(i).role, role) == 0) buttons_[i] |= bitOf(*button);
  }
}

bool ProgramRunner::usesButton(const char* role, const RemoteButton& button) const {
  if (!running()) return false;
  const DeviceConfig& config = pairings_.config();
  for (size_t i = 0; i < config.count(); ++i) {
    if (strcmp(config.at(i).role, role) == 0) return buttons_[i] & bitOf(button);
  }
  return false;
}

void ProgramRunner::tickProgram(uint32_t nowMs) {
  followDevices();
  engine_.tick(nowMs);
}

bool ProgramRunner::takeChange() {
  const bool changed = changed_;
  changed_ = false;
  return changed;
}

void ProgramRunner::writeState(JsonDocument& message) const {
  const bricode::RunState state = engine_.runState();
  message["t"] = "run";
  message["state"] = state.running() ? "running" : "stopped";
  if (state.running() && id_[0]) message["program"] = id_;
  JsonArray rules = message["rules"].to<JsonArray>();
  for (uint8_t i = 0; i < state.ruleCount(); ++i) {
    const bricode::ActiveRule active = state.rule(i);
    JsonObject entry = rules.add<JsonObject>();
    entry["rule"] = active.rule;
    writePath(entry["path"].to<JsonArray>(), active.path);
  }
  JsonArray failed = message["failed"].to<JsonArray>();
  for (uint8_t i = 0; i < state.failedCount(); ++i) {
    const bricode::FailedAction action = state.failed(i);
    JsonObject entry = failed.add<JsonObject>();
    entry["dev"] = action.dev;
    if (!action.hasRule) continue;
    entry["rule"] = action.rule;
    writePath(entry["path"].to<JsonArray>(), action.path);
  }
}

}  // namespace lpu
