// Runtime API of BriCode (docs/runtime-api.md there): an editor sees the devices, switches them
// at once, and stores and runs programs.
//
// Stands in for the ApiSession of BriCode until there is one (KB-03, WP-22). Knows nothing about
// LEGO or the network. App loop only.
#pragma once

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "core/message_channel.h"
#include "devices/device_registry.h"
#include "engine/engine.h"
#include "engine/program_shelf.h"
#include "engine/scene.h"
#include "pairing/pairings.h"
#include "play/program_library.h"
#include "play/program_runner.h"
#include "play/trains.h"
#include "storage/key_value_store.h"

namespace lpu {

class PlayApi : public MessageListener,
                public ProgramShelf,
                public KeyClaims,
                private DeviceListener,
                private ProgramRunner::Target {
 public:
  // To the editor. The manifest is the longest message, longer than a program.
  static constexpr size_t kMaxMessage = ProgramRunner::kMaxManifest + 128;
  static constexpr uint32_t kReportMs = 100;    // at most ten values per second and device
  static constexpr uint32_t kRunReportMs = 50;  // at most twenty changes of the program
  // A scene that an editor only tries out disappears by itself.
  static constexpr uint32_t kTryoutMs = 8000;

  PlayApi(Engine& engine, DeviceRegistry& registry, Pairings& pairings, KeyValueStore& store,
          ProgramStore& programs, MessageChannel& channel)
      : engine_(engine),
        registry_(registry),
        pairings_(pairings),
        store_(store),
        channel_(channel),
        library_(programs),
        runner_(registry, pairings, *this) {
    engine.setProgram(runner_);
    snprintf(leds_.name, sizeof(leds_.name), "%s", kLedsRole);
    leds_.color = colorName(Color::Off);  // nobody else switches them
  }
  PlayApi(const PlayApi&) = delete;  // the engine knows this one
  PlayApi& operator=(const PlayApi&) = delete;

  // Once the store works.
  void begin();

  // Once per tick.
  void update(uint32_t nowMs);

  // While something else needs the motors to itself (update, self-test), actions are answered
  // with "busy" and a running program ends. Stop always works.
  void setEnabled(bool enabled);
  // For a self-test: only this motor may run. setEnabled() ends it.
  void enableOnly(const char* motorId);
  bool enabled() const { return enabled_; }
  bool hasClients() const;

  // What the display shows for a program, or for an editor that tries an action.
  SceneStage& scenes() { return scenes_; }

  // MessageListener
  void onClientJoined(uint32_t client) override;
  void onClientMessage(uint32_t client, const char* text, size_t length) override;
  // Motors that this client has started stop: nobody there could do it any more (E35).
  void onClientLeft(uint32_t client) override;
  // Stops everything, also a program, which would go on without its client.
  void onMessageLost() override;

  // ProgramShelf
  size_t programSlots() const override { return ProgramLibrary::kMaxPrograms; }
  const char* programId(size_t slot) const override { return library_.idAt(slot); }
  const ProgramPreview& programPreview(size_t slot) const override {
    return library_.previewAt(slot);
  }
  uint32_t programsRevision() const override { return library_.revision(); }
  StartResult startProgram(const char* id) override;
  const char* runningProgram() const override { return runner_.running() ? runner_.id() : nullptr; }
  bool programFailed() const override { return runner_.failed(); }

  // KeyClaims: a button that the running program waits for.
  bool claims(const char* remote, RemoteKey key) const override;

 private:
  static constexpr int kUnknown = -1000;

  // What has been said about a role, and who drives its motor.
  struct Role {
    char name[kRoleSize] = "";
    int motor = kUnknown;
    int light = kUnknown;
    const char* color = nullptr;     // set by an editor, nullptr if unknown
    const char* reported = nullptr;  // color that the editors know
    bool blinks = false;             // in `color`
    bool lit = false;
    uint32_t nextBlinkMs = 0;
    uint32_t driver = 0;                // client that started the motor last, 0 = nobody
    uint32_t command = 0;               // MotorCapability::commandCount() after that
    char driven[Device::kIdSize] = "";  // that motor; another one may be plugged in by now
    int heldSpeed = 0;                  // before a scene stopped the train, 0 = not held
    uint32_t heldCommand = 0;           // MotorCapability::commandCount() after that
    char held[Device::kIdSize] = "";
  };

  // Error code of the runtime API, nullptr if it worked.
  struct Result {
    const char* code = nullptr;
    const char* text = "";
    const char* field = nullptr;
    int rule = -1;                // place in a program, -1 = none
    bricode::StepPath path = {};  // empty = the rule itself
  };

  Result act(uint32_t client, JsonObjectConst message);
  Result runMotor(uint32_t client, JsonObjectConst message, const RoleDevices& devices, Role& role);
  Result setLight(JsonObjectConst message, LightCapability& light);
  SoundCapability* speaker() const;
  Result playSound(JsonObjectConst message, SoundCapability& sound, const Device* train);
  Result setColor(JsonObjectConst message, RgbCapability& rgb, Role& role);
  bool setColor(const char* name, RgbCapability& rgb, Role& role);
  Result startBlinking(JsonObjectConst message, RgbCapability& rgb, Role& role);
  bool startBlinking(const char* color, RgbCapability& rgb, Role& role);
  Result startEffect(JsonObjectConst message, LightShowCapability& show, Role& role);
  bool startEffect(const char* name, const char* color, LightShowCapability& show, Role& role);
  void blink(uint32_t nowMs);
  Result tryScene(const char* name);
  // The trains stand while people get on, and go on afterwards.
  void showScene(Scene scene);
  void updateScene(uint32_t nowMs);
  void releaseTrains();
  // Buttons of remote controls, for the program and for the editors, which show what was pressed.
  void onDeviceEvent(const DeviceEvent& event) override;
  // nullptr if it is no paired remote control.
  const PairedDevice* remoteOf(const char* id) const;
  // ProgramRunner::Target
  bool perform(const bricode::Action& action) override;
  // The lights stay on in the color in which they were blinking, and nothing moves any more. A
  // scene disappears, and the trains it has stopped stay where they are.
  void endActions() override;

  void onProgramMessage(uint32_t client, const char* type, JsonObjectConst message);
  Result putProgram(JsonObjectConst message, ProgramId& id);
  Result runProgram(JsonObjectConst message);
  // Puts the program into text_.
  Result takeText(JsonVariantConst program, size_t& length);
  Result changeSettings(JsonObjectConst settings);
  Result readDevices(JsonVariantConst devices, Pairings* target);
  Role* roleOf(const char* name);
  RoleDevices devicesOf(const char* role) const;
  void syncRoles();

  // `program` is only named if it worked.
  void answer(uint32_t client, JsonVariantConst id, const Result& result,
              const char* program = nullptr);
  void sendSettings(uint32_t client, JsonVariantConst id);
  void sendManifest(uint32_t client);
  void sendPrograms(uint32_t client, JsonVariantConst id);
  void sendRun(uint32_t client);
  void sendState(uint32_t client, const char* role, const char* key, JsonVariantConst value);
  void sendStates(uint32_t client, Role& role, bool all);
  // To everybody if `client` is 0.
  void send(uint32_t client, const JsonDocument& message);
  void sendText(uint32_t client, size_t length);
  const char* language();
  int level();

  Engine& engine_;
  DeviceRegistry& registry_;
  Pairings& pairings_;
  KeyValueStore& store_;
  MessageChannel& channel_;
  bool enabled_ = true;
  char onlyMotor_[Device::kIdSize] = "";                // empty = all
  uint32_t clients_[MessageChannel::kMaxClients] = {};  // 0 = free
  Role roles_[DeviceConfig::kMaxDevices];
  Role leds_;  // the lamps of this device
  uint32_t signature_ = 0;
  uint32_t nowMs_ = 0;  // of the last update()
  uint32_t nextReportMs_ = 0;
  uint32_t nextRunMs_ = 0;
  char language_[3] = "";
  int level_ = -1;  // chosen by the parents, -1 = not read yet
  SceneStage scenes_;
  bool programWaits_ = false;  // for the scene on the display
  bool release_ = false;       // the held trains, after the next tick of the program
  ProgramLibrary library_;
  ProgramRunner runner_;
  char text_[ProgramRunner::kMaxProgram + 1] = "";
  char out_[kMaxMessage] = "";
};

}  // namespace lpu
