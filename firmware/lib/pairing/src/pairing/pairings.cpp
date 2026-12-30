#include "pairing/pairings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "devices/remote_key.h"

namespace lpu {

namespace {

constexpr char kTag[] = "pairing";
constexpr char kKey[] = "devices";

static_assert(kStoredIdSize == Device::kIdSize, "device IDs must fit");
static_assert(PairedDevice::kSides == RemoteAssignment::kSides, "both have sides A and B");

bool isRemote(const Device& device) { return strcmp(device.typeName(), kRemoteType) == 0; }
bool isHub(const Device& device) { return strcmp(device.typeName(), kHubType) == 0; }

// One color for each remote control, by the number of its role.
Color colorOf(const PairedDevice& remote) {
  static constexpr Color kColors[] = {Color::Blue, Color::Yellow, Color::Purple, Color::Orange};
  const int number = atoi(remote.role + strcspn(remote.role, "0123456789"));
  return kColors[number > 0 ? (number - 1) % 4 : 0];
}

}  // namespace

void Pairings::begin() {
  size_t damaged = 0;
  if (store_.getString(kKey, text_, sizeof(text_))) {
    if (!config_.parse(text_, damaged)) {
      LOG_W(kTag, "stored devices have an unknown format");
    } else if (damaged > 0) {
      LOG_W(kTag, "%u damaged entries left out", static_cast<unsigned>(damaged));
    }
  }
  LOG_I(kTag, "%u devices known", static_cast<unsigned>(config_.count()));
  registry_.addListener(*this);
  changed();
  unsaved_ = false;
}

void Pairings::searchKnown(DeviceDiscovery& discovery) {
  for (size_t i = 0; i < config_.count(); ++i) {
    const PairedDevice& device = config_.at(i);
    const auto kind =
        device.kind == DeviceKind::Remote ? FoundDevice::Kind::Remote : FoundDevice::Kind::Hub;
    if (!discovery.remember(device.id, kind, device.name)) {
      LOG_W(kTag, "%s cannot be searched", device.role);
    }
  }
}

void Pairings::update() {
  if (!unsaved_) return;
  unsaved_ = false;
  config_.format(text_, sizeof(text_));
  if (store_.putString(kKey, text_)) {
    LOG_I(kTag, "%u devices stored", static_cast<unsigned>(config_.count()));
  } else {
    LOG_E(kTag, "devices not stored");
  }
}

const char* Pairings::nameOf(const Device& device) const {
  const PairedDevice* paired = find(device);
  return paired && paired->name[0] ? paired->name : device.name();
}

size_t Pairings::connectedCount() const {
  size_t count = 0;
  for (size_t i = 0; i < config_.count(); ++i) {
    const Device* device = registry_.find(config_.at(i).id);
    count += device && device->connected() ? 1 : 0;
  }
  return count;
}

Locomotive Pairings::locomotiveOf(const char* device) const {
  for (size_t i = 0; i < config_.count(); ++i) {
    if (belongsTo(device, config_.at(i).id)) return config_.at(i).locomotive;
  }
  return Locomotive::Diesel;
}

void Pairings::fingerprint(char (&out)[kFingerprintSize]) {
  config_.format(text_, sizeof(text_));
  uint32_t hash = 2166136261u;  // FNV-1a
  for (const char* c = text_; *c; ++c) hash = (hash ^ static_cast<uint8_t>(*c)) * 16777619u;
  snprintf(out, sizeof(out), "%08x", static_cast<unsigned>(hash));
}

// --- What the devices report --------------------------------------------------------------

void Pairings::onDeviceEvent(const DeviceEvent& event) {
  if (event.type != DeviceEvent::Type::Connected && event.type != DeviceEvent::Type::Added) return;
  Device& device = *event.device;
  if (auto* motor = device.as<MotorCapability>())
    motor->setMaxSpeed(config_.motorLimit(device.id()));

  bool isNew = false;
  if (device.connected() && (isHub(device) || isRemote(device)) && !config_.find(device.id())) {
    const DeviceKind kind = isRemote(device) ? DeviceKind::Remote : DeviceKind::Hub;
    const PairedDevice* added = config_.add(device.id(), kind, device.name());
    isNew = added != nullptr;
    if (added) {
      LOG_I(kTag, "\"%s\" is now %s", added->name, added->role);
    } else {
      LOG_W(kTag, "no room to remember \"%s\"", device.name());
    }
  }
  if (chooseTargets() || isNew) changed();
}

bool Pairings::isTarget(const char* device) const {
  for (size_t i = 0; i < config_.count(); ++i) {
    for (const SideTarget& side : config_.at(i).sides) {
      if (side.mode == SideTarget::Mode::Device && strcmp(side.device, device) == 0) return true;
    }
  }
  return false;
}

// A new remote control works without any settings: side A gets the first motor that is free,
// side B the next motor or light. The choice is stored, so that it does not depend on the order
// in which the devices are switched on the next time.
bool Pairings::chooseTargets() {
  bool chosen = false;
  for (size_t i = 0; i < config_.count(); ++i) {
    PairedDevice& remote = config_.at(i);
    if (remote.kind != DeviceKind::Remote) continue;
    for (int side = 0; side < PairedDevice::kSides; ++side) {
      if (remote.sides[side].mode != SideTarget::Mode::Automatic) continue;
      for (size_t j = 0; const Device* device = registry_.at(j); ++j) {
        const bool fits =
            device->has(CapabilityType::Motor) || (side == 1 && device->has(CapabilityType::Light));
        if (!fits || !device->connected() || isTarget(device->id())) continue;
        const Device* hub = device->parent();
        if (hub && !config_.find(hub->id())) continue;  // just forgotten, about to leave
        remote.sides[side].mode = SideTarget::Mode::Device;
        snprintf(remote.sides[side].device, kStoredIdSize, "%s", device->id());
        LOG_I(kTag, "%s side %c operates %s", remote.role, 'A' + side, device->id());
        chosen = true;
        break;
      }
    }
  }
  return chosen;
}

// --- Settings ----------------------------------------------------------------------------

void Pairings::changed() {
  unsaved_ = true;
  RemoteAssignment assignments[RemoteBridge::kMaxRemotes];
  size_t count = 0;
  for (size_t i = 0; i < config_.count() && count < RemoteBridge::kMaxRemotes; ++i) {
    const PairedDevice& remote = config_.at(i);
    if (remote.kind != DeviceKind::Remote) continue;
    RemoteAssignment& assignment = assignments[count++];
    snprintf(assignment.remote, sizeof(assignment.remote), "%s", remote.id);
    for (int side = 0; side < PairedDevice::kSides; ++side) {
      if (remote.sides[side].mode != SideTarget::Mode::Device) continue;
      snprintf(assignment.targets[side], Device::kIdSize, "%s", remote.sides[side].device);
    }
    assignment.stepPercent = remote.stepPercent;
    assignment.greenStops = remote.greenStops;
    assignment.color = colorOf(remote);
  }
  bridge_.setAssignments(assignments, count);
}

bool Pairings::rename(const char* id, const char* name) {
  PairedDevice* device = config_.find(id);
  if (!device || name[strspn(name, " ")] == '\0') return false;
  copyDisplayName(device->name, name);
  changed();
  return true;
}

void Pairings::setSymbol(const char* id, DeviceSymbol symbol) {
  PairedDevice* device = config_.find(id);
  if (!device || device->symbol == symbol) return;
  device->symbol = symbol;
  changed();
}

void Pairings::setTarget(const char* remote, int side, const char* target) {
  PairedDevice* device = config_.find(remote);
  if (!device || side < 0 || side >= PairedDevice::kSides) return;
  SideTarget& chosen = device->sides[side];
  chosen = SideTarget();
  chosen.mode = target[0] ? SideTarget::Mode::Device : SideTarget::Mode::None;
  snprintf(chosen.device, sizeof(chosen.device), "%s", target);
  // From now on a person decides: what was taken off one side must not appear on the other.
  for (SideTarget& other : device->sides) {
    if (other.mode == SideTarget::Mode::Automatic) other.mode = SideTarget::Mode::None;
  }
  changed();
}

void Pairings::setStep(const char* remote, int percent) {
  PairedDevice* device = config_.find(remote);
  if (!device || percent < 1 || percent > 100) return;
  device->stepPercent = static_cast<uint8_t>(percent);
  changed();
}

void Pairings::setGreenStops(const char* remote, bool stops) {
  PairedDevice* device = config_.find(remote);
  if (!device) return;
  device->greenStops = stops;
  changed();
}

void Pairings::setSpeeds(const char* hub, const SpeedTable& speeds) {
  PairedDevice* device = config_.find(hub);
  if (!device || device->speeds == speeds) return;
  device->speeds = speeds;
  changed();
}

void Pairings::setLocomotive(const char* hub, Locomotive locomotive) {
  PairedDevice* device = config_.find(hub);
  if (!device || device->locomotive == locomotive) return;
  device->locomotive = locomotive;
  changed();
}

void Pairings::setMotorLimit(const char* motor, int percent) {
  if (!config_.setMotorLimit(motor, percent)) return;
  const Device* device = registry_.find(motor);
  if (auto* capability = device ? device->as<MotorCapability>() : nullptr) {
    capability->setMaxSpeed(percent);
  }
  changed();
}

void Pairings::forget(const char* id, DeviceDiscovery& discovery) {
  if (config_.remove(id)) changed();
  if (Device* device = registry_.find(id)) discovery.disconnect(*device);
}

}  // namespace lpu
