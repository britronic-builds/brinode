// What a program or an editor sees of the devices: roles with capabilities. The role of a hub
// stands for the hub and everything plugged into it (docs/decisions.md E28).
#pragma once

#include <cstddef>
#include <cstdint>

#include "devices/device_registry.h"
#include "devices/remote_key.h"
#include "engine/scene.h"
#include "pairing/pairings.h"

namespace lpu {

struct RoleDevices {
  Device* hub = nullptr;
  // nullptr if there is none, or not known because the hub is not connected.
  MotorCapability* motor = nullptr;
  const Device* motorDevice = nullptr;
  LightCapability* light = nullptr;
  RgbCapability* rgb = nullptr;
  LightShowCapability* show = nullptr;  // only the lamps of this device

  bool online() const { return hub && hub->connected(); }
  bool usable() const { return motor || light || rgb; }
};

// The first motor and light of the hub count. Empty for a remote control: it has nothing to be
// switched.
RoleDevices devicesOf(const PairedDevice& paired, const DeviceRegistry& registry);

// Colors that the editor offers, a subset of what the hubs can show.
constexpr Color kPlayColors[] = {Color::Red,  Color::Yellow, Color::Green,
                                 Color::Blue, Color::White,  Color::Off};

// The custom action of a train with an RGB light: blinks in one color until something else is set.
constexpr char kBlink[] = "blink";

// Sounds that the editor offers if there is a speaker; it is in the train (docs/decisions.md E46).
constexpr const char* kPlaySounds[] = {"horn", "bell"};

// The display of this device is one more device of the manifest, as soon as there is a train: its
// custom actions show a scene and last until the child has tapped it.
constexpr char kDisplayRole[] = "display1";
constexpr char kTappedEvent[] = "tapped";
struct SceneAction {
  Scene scene;
  const char* name;
  const char* icon;
};
constexpr SceneAction kSceneActions[] = {
    {Scene::Board, "board", "scene-board"},
    {Scene::Alight, "alight", "scene-alight"},
    {Scene::Load, "load", "scene-load"},
    {Scene::Unload, "unload", "scene-unload"},
};
Scene sceneOf(const char* action);  // None if there is no such action

// The lamps of this device are one more device as well: colors, and effects as custom actions.
constexpr char kLedsRole[] = "leds1";
struct EffectAction {
  LightEffect effect;
  const char* name;
  const char* icon;
  float holdS;  // how long it stays at least before the next color, to be recognized
};
constexpr EffectAction kEffectActions[] = {
    {LightEffect::Blink, kBlink, "light-blink", 1},
    {LightEffect::Pulse, "pulse", "leds-pulse", 2},
    {LightEffect::Chase, "chase", "leds-chase", 1},
    {LightEffect::Rainbow, "rainbow", "leds-rainbow", 2},
};
// nullptr if there is no such action.
const EffectAction* effectOf(const char* action);
// Empty without lamps, and as long as there is no train: then the manifest does not list them.
RoleDevices ledsOf(const Pairings& pairings, const DeviceRegistry& registry);

// The buttons of a remote control that a program can wait for, with their names in the manifest and
// in programs. Not the green one: it is the emergency stop, which ends the program.
struct RemoteButton {
  RemoteKey key;
  const char* name;
};
constexpr RemoteButton kRemoteButtons[] = {
    {RemoteKey::APlus, "a-plus"}, {RemoteKey::AStop, "a-stop"}, {RemoteKey::AMinus, "a-minus"},
    {RemoteKey::BPlus, "b-plus"}, {RemoteKey::BStop, "b-stop"}, {RemoteKey::BMinus, "b-minus"},
};
// nullptr if there is no such button.
const RemoteButton* remoteButtonOf(const char* name);
const RemoteButton* remoteButtonOf(RemoteKey key);

// Highest level that this firmware offers (docs/concept.md in BriCode): rows with a trigger.
constexpr int kMaxPlayLevel = 2;
// Highest level of the programs it runs.
constexpr int kMaxProgramLevel = 2;

// Names of the entries of SpeedTable in the manifest, in programs and in the settings.
constexpr const char* kSpeedNames[SpeedTable::kCount] = {"slow", "medium", "fast"};

// Changes when writeManifest() would write something else.
uint32_t manifestSignature(const Pairings& pairings, const DeviceRegistry& registry);

// Changes when programs may have to be checked again: not if a train is only out of reach, or has
// another name.
uint32_t abilitySignature(const Pairings& pairings, const DeviceRegistry& registry);

// The device manifest of BriCode (docs/device-manifest.md there), either alone or as message of
// the runtime API. Returns the length, 0 if it does not fit.
enum class ManifestForm : uint8_t { Alone, Message };
size_t writeManifest(const Pairings& pairings, const DeviceRegistry& registry, ManifestForm form,
                     char* out, size_t outSize);

}  // namespace lpu
