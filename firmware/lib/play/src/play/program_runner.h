// Runs programs with the engine of BriCode: gives it the manifest of the paired trains and
// checks programs without disturbing the running one. App loop only.
#pragma once

#include <ArduinoJson.h>
#include <BriCode.h>

#include <cstddef>
#include <cstdint>

#include "devices/device_registry.h"
#include "engine/engine.h"
#include "pairing/pairings.h"
#include "play/trains.h"
#include "storage/program_store.h"

namespace lpu {

class ProgramRunner : public ProgramControl, private bricode::Host {
 public:
  static constexpr size_t kMaxProgram = 4096;  // bytes of JSON
  // Four trains, four remote controls, display and lamps take 4.6 kB (test_play).
  static constexpr size_t kMaxManifest = 5120;
  static constexpr uint8_t kNesting = 16;  // of a message with a program: enough for kMaxDepth

  // Switches the devices for a program.
  class Target {
   public:
    virtual ~Target() = default;
    // false: the device cannot be reached.
    virtual bool perform(const bricode::Action& action) = 0;
    // A program has ended or another one begins, or everything stops: what an action has started
    // and nothing else ends must end now. Motors are stopped separately.
    virtual void endActions() = 0;
  };

  ProgramRunner(DeviceRegistry& registry, Pairings& pairings, Target& target)
      : registry_(registry), pairings_(pairings), target_(target) {}

  // Whether the program fits the devices. The running one goes on.
  bricode::LoadResult check(const char* text, size_t length);
  // Replaces the running program. If this one is not accepted, the running one goes on. `id` is
  // empty if the program is not stored.
  bricode::LoadResult run(const char* id, const char* text, size_t length);

  // Every tick: a train with other abilities ends the program, which was checked for the old ones.
  void followDevices();

  // Tells the program about an event of a device. It reacts in the next tick.
  void report(const char* role, const char* event) {
    engine_.notify({bricode::Event::Type::Custom, role, event, 0});
  }

  // The same for a button of a remote control.
  void reportButton(const char* role, const RemoteButton& button) {
    engine_.notify({bricode::Event::Type::Button, role, button.name, 0});
  }
  // Whether the running program waits for this button anywhere.
  bool usesButton(const char* role, const RemoteButton& button) const;

  bool running() const { return engine_.runState().running(); }
  // Of the program that was started last, empty if that one is not stored.
  const char* id() const { return id_; }
  bool failed() const { return engine_.runState().failedCount() > 0; }
  // true once after every change of what writeState() writes.
  bool takeChange();
  // Message "run" of the runtime API.
  void writeState(JsonDocument& message) const;

  // ProgramControl. Stopping also stops all motors of the paired trains.
  void tickProgram(uint32_t nowMs) override;
  void stopProgram() override {
    engine_.stop();
    target_.endActions();
  }
  bool programRunning() const override { return running(); }

 private:
  // Bytes for manifest and program, as large as they can get in kMaxManifest and kMaxProgram. Host
  // tests need more than an ESP32, whose pointers are shorter.
  static constexpr size_t kMemory = 5632;

  // Never runs anything.
  class NoHost : public bricode::Host {
    bool perform(const bricode::Action&) override { return false; }
  };

  // bricode::Host
  bool perform(const bricode::Action& action) override { return target_.perform(action); }
  void onRunState(const bricode::RunState& state) override {
    changed_ = true;
    if (wasRunning_ && !state.running()) target_.endActions();
    wasRunning_ = state.running();
  }

  void collectButtons(JsonVariantConst node);

  DeviceRegistry& registry_;
  Pairings& pairings_;
  Target& target_;
  uint32_t signature_ = 0;
  bool hasManifest_ = false;
  bool changed_ = false;
  bool wasRunning_ = false;
  char id_[ProgramId::kSize] = "";
  // Of the program that was started last: one bit per RemoteKey for each paired device. When a
  // device is added or removed, the program ends.
  uint8_t buttons_[DeviceConfig::kMaxDevices] = {};
  alignas(max_align_t) uint8_t memory_[kMemory] = {};
  alignas(max_align_t) uint8_t checkMemory_[kMemory] = {};
  NoHost noHost_;
  bricode::Engine engine_{*this, memory_, sizeof(memory_)};
  bricode::Engine checker_{noHost_, checkMemory_, sizeof(checkMemory_)};
  char manifest_[kMaxManifest] = "";
};

void writePath(JsonArray out, const bricode::StepPath& path);

}  // namespace lpu
