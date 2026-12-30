#include "lego/lego_devices.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace lpu {

namespace {

constexpr char kTag[] = "lego";

// Hubs that are not listed can be connected as well; what is plugged in is recognized.
FoundDevice::Kind kindOf(lwp3::HubKind kind) {
  if (kind == lwp3::HubKind::Handset) return FoundDevice::Kind::Remote;
  if (kind == lwp3::HubKind::TwoPortHub) return FoundDevice::Kind::Hub;
  return FoundDevice::Kind::Unknown;
}

// The ID of a hub or remote control is its Bluetooth address.
constexpr char kIdFormat[] = "lego-%02x%02x%02x%02x%02x%02x";

void formatId(const lwp3::BleAddress& address, char (&out)[Device::kIdSize]) {
  const uint8_t* a = address.bytes;
  snprintf(out, sizeof(out), kIdFormat, a[0], a[1], a[2], a[3], a[4], a[5]);
}

bool parseId(const char* id, lwp3::BleAddress& address) {
  unsigned bytes[6];
  if (sscanf(id, "lego-%2x%2x%2x%2x%2x%2x", &bytes[0], &bytes[1], &bytes[2], &bytes[3], &bytes[4],
             &bytes[5]) != 6) {
    return false;
  }
  for (int i = 0; i < 6; ++i) address.bytes[i] = static_cast<uint8_t>(bytes[i]);
  char same[Device::kIdSize];
  formatId(address, same);
  return strcmp(id, same) == 0;
}

}  // namespace

LegoDevices::LegoDevices(lwp3::Transport& transport, lwp3::HubManager::Clock clock)
    : hubs_(transport, clock) {}

bool LegoDevices::begin(DeviceRegistry& registry) {
  registry_ = &registry;
  hubs_.onDiscovered([this](const lwp3::Advertisement& found) { onDiscovered(found); });
  hubs_.onConnected([this](lwp3::Hub& hub) { onConnected(hub); });
  hubs_.onConnectFailed([this](lwp3::Hub& hub) { onConnectFailed(hub); });
  hubs_.onDisconnected([this](lwp3::Hub& hub) { onDisconnected(hub); });
  hubs_.onScanEnded([this] { onScanEnded(); });
  started_ = hubs_.begin();
  if (!started_) LOG_E(kTag, "Bluetooth did not start");
  return started_;
}

void LegoDevices::update(uint32_t nowMs) {
  nowMs_ = nowMs;
  if (!started_) return;
  hubs_.update();
  searchKnownHubs(nowMs);
}

// --- Search and connection --------------------------------------------------------------

bool LegoDevices::startScan() {
  if (!started_ || updateRunning_) return false;
  // Attempts to connect that are still running keep their place in the list.
  size_t kept = 0;
  for (size_t i = 0; i < foundCount_; ++i) {
    if (found_[i].device.state == FoundDevice::State::Connecting) found_[kept++] = found_[i];
  }
  foundCount_ = kept;
  knownScan_ = false;  // this scan finds the known hubs as well
  hubs_.startScan(kScanMs);
  LOG_I(kTag, "searching");
  return true;
}

void LegoDevices::onDiscovered(const lwp3::Advertisement& advertisement) {
  if (LegoHub* known = findIgnoringType(advertisement.address)) {
    known->setAddress(advertisement.address);
    if (!known->connected() && known->searchSelf && !known->attempt && !updateRunning_) {
      LOG_I(kTag, "\"%s\" is there again, connecting", known->name());
      known->attempt = hubs_.connect(advertisement);
    }
  }
  if (knownScan_) return;
  Found* entry = nullptr;
  for (size_t i = 0; i < foundCount_; ++i) {
    if (found_[i].advertisement.address == advertisement.address) entry = &found_[i];
  }
  if (!entry) {
    if (foundCount_ >= kMaxFound) return;
    entry = &found_[foundCount_++];
    *entry = Found();
    entry->device.kind = kindOf(advertisement.kind);
    snprintf(entry->device.name, sizeof(entry->device.name), "%s", advertisement.name);
    LOG_I(kTag, "found \"%s\", kind 0x%02X, %d dBm", advertisement.name,
          static_cast<unsigned>(advertisement.kind), advertisement.rssi);
  }
  entry->advertisement = advertisement;
  entry->device.rssi = advertisement.rssi;
  const auto* known = find(advertisement.address);
  if (known && (*known)->attempt) entry->device.state = FoundDevice::State::Connecting;
}

void LegoDevices::setFoundState(const lwp3::BleAddress& address, FoundDevice::State state) {
  for (size_t i = 0; i < foundCount_; ++i) {
    if (found_[i].advertisement.address == address) found_[i].device.state = state;
  }
}

bool LegoDevices::connect(size_t index) {
  if (!started_ || updateRunning_ || index >= foundCount_) return false;
  Found& entry = found_[index];
  if (entry.device.state == FoundDevice::State::Connecting ||
      entry.device.state == FoundDevice::State::Connected) {
    return true;
  }
  // Every place is reserved for one hub, also while it is lost.
  size_t used = 0;
  for (const auto& device : devices_) used += device ? 1 : 0;
  for (size_t i = 0; i < foundCount_; ++i) {
    const bool connecting = found_[i].device.state == FoundDevice::State::Connecting;
    used += connecting && !find(found_[i].advertisement.address) ? 1 : 0;
  }
  auto* known = find(entry.advertisement.address);
  lwp3::Hub* attempt = nullptr;
  if (known || used < lwp3::HubManager::kMaxHubs) attempt = hubs_.connect(entry.advertisement);
  if (!attempt) {
    LOG_W(kTag, "no free connection for \"%s\"", entry.device.name);
    entry.device.state = FoundDevice::State::Failed;
    return false;
  }
  entry.device.state = FoundDevice::State::Connecting;
  if (known && !(*known)->connected()) (*known)->attempt = attempt;
  return true;
}

bool LegoDevices::remember(const char* id, FoundDevice::Kind kind, const char* name) {
  lwp3::BleAddress address;
  if (!started_ || !parseId(id, address) || findIgnoringType(address)) return false;
  auto* slot = freeSlot();
  if (!slot) return false;
  slot->emplace(*registry_, id, address, kind == FoundDevice::Kind::Remote);
  if (!(*slot)->remember(name)) {
    slot->reset();
    return false;
  }
  (*slot)->setMotorsAllowed(!updateRunning_);
  searchSoon();
  return true;
}

void LegoDevices::onConnected(lwp3::Hub& hub) {
  auto* slot = find(hub.address());
  if (!slot) {
    slot = freeSlot();
    if (!slot) return hub.disconnect();
    char id[Device::kIdSize];
    formatId(hub.address(), id);
    slot->emplace(*registry_, id, hub.address(), hub.kind() == lwp3::HubKind::Handset);
    (*slot)->setMotorsAllowed(!updateRunning_);
  }
  (*slot)->attempt = nullptr;
  if (!(*slot)->connect(hub)) {
    LOG_W(kTag, "no room for \"%s\"", hub.name());
    slot->reset();
    setFoundState(hub.address(), FoundDevice::State::Failed);
    return hub.disconnect();
  }
  setFoundState(hub.address(), FoundDevice::State::Connected);
}

void LegoDevices::onConnectFailed(lwp3::Hub& hub) {
  LOG_W(kTag, "connecting to \"%s\" failed", hub.name());
  setFoundState(hub.address(), FoundDevice::State::Failed);
  if (auto* slot = find(hub.address())) (*slot)->attempt = nullptr;
}

void LegoDevices::onDisconnected(lwp3::Hub& hub) {
  setFoundState(hub.address(), FoundDevice::State::Found);
  auto* slot = find(hub.address());
  if (!slot) return;
  LegoHub& device = **slot;
  device.lose();
  if (device.leaving) {
    device.leaveRegistry();
    slot->reset();
  } else {
    device.searchSelf = !hubs_.isReconnecting(hub.address());
    searchSoon();
  }
}

bool LegoDevices::disconnect(Device& device) {
  auto* slot = find(device);
  if (!slot) return false;
  LegoHub& target = **slot;
  if (target.hub()) {
    target.leaving = true;
    target.hub()->disconnect();  // onDisconnected() follows
    return true;
  }
  const lwp3::BleAddress address = target.address();
  hubs_.forget(address);
  if (target.attempt) target.attempt->disconnect();
  target.leaveRegistry();
  slot->reset();
  return true;
}

// The library only searches for hubs that it has lost itself. Those from before a restart are
// searched here, and those it forgot because its search was switched off for an update.
void LegoDevices::searchKnownHubs(uint32_t nowMs) {
  if (updateRunning_) return;
  bool missing = false;
  for (const auto& device : devices_) {
    missing = missing || (device && !device->connected() && device->searchSelf);
  }
  if (!missing) {
    if (knownScan_) hubs_.stopScan();
    return;
  }
  if (hubs_.isScanning() || nowMs - pauseStartMs_ < pauseMs_) return;
  knownScan_ = true;
  hubs_.startScan(kKnownScanMs);
}

void LegoDevices::onScanEnded() {
  if (!knownScan_) return;
  knownScan_ = false;
  constexpr size_t kSteps = sizeof(lwp3::HubManager::kReconnectPausesMs) / sizeof(uint32_t);
  const size_t step = knownScans_ < kSteps ? knownScans_++ : kSteps - 1;
  pauseStartMs_ = nowMs_;
  pauseMs_ = lwp3::HubManager::kReconnectPausesMs[step];
}

void LegoDevices::searchSoon() {
  knownScans_ = 0;
  pauseMs_ = 0;
}

// --- Update and self-test ---------------------------------------------------------------

void LegoDevices::setUpdateRunning(bool running) {
  if (running == updateRunning_) return;
  updateRunning_ = running;
  for (auto& device : devices_) {
    if (!device) continue;
    device->setMotorsAllowed(!running);
    if (running && !device->connected()) device->searchSelf = true;
  }
  if (!started_) return;
  if (running) hubs_.stopScan();
  hubs_.setAutoReconnect(!running);
  if (!running) searchSoon();
}

bool LegoDevices::motorsStopped() const {
  for (const auto& device : devices_) {
    if (device && !device->motorsStopped()) return false;
  }
  return true;
}

void LegoDevices::switchOffAll() {
  for (auto& device : devices_) {
    if (device && device->hub()) device->hub()->switchOff();
  }
}

bool LegoDevices::allSwitchedOff() const {
  for (const auto& device : devices_) {
    if (device && device->connected()) return false;
  }
  return true;
}

bool LegoDevices::monitorCurrent(Device& hub, bool on) {
  auto* slot = find(hub);
  return slot && (*slot)->monitorCurrent(on);
}

int LegoDevices::current(const Device& hub) const {
  const LegoHub* device = find(hub);
  return device ? device->current() : -1;
}

bool LegoDevices::switchOff(Device& hub) {
  auto* slot = find(hub);
  return slot && (*slot)->hub() && (*slot)->hub()->switchOff();
}

std::optional<LegoHub>* LegoDevices::freeSlot() {
  for (auto& device : devices_) {
    if (!device) return &device;
  }
  return nullptr;
}

LegoHub* LegoDevices::findIgnoringType(const lwp3::BleAddress& address) {
  for (auto& device : devices_) {
    if (device && memcmp(device->address().bytes, address.bytes, sizeof(address.bytes)) == 0) {
      return &*device;
    }
  }
  return nullptr;
}

std::optional<LegoHub>* LegoDevices::find(const lwp3::BleAddress& address) {
  for (auto& device : devices_) {
    if (device && device->address() == address) return &device;
  }
  return nullptr;
}

std::optional<LegoHub>* LegoDevices::find(const Device& target) {
  for (auto& device : devices_) {
    if (device && &*device == &target) return &device;
  }
  return nullptr;
}

const LegoHub* LegoDevices::find(const Device& target) const {
  for (const auto& device : devices_) {
    if (device && &*device == &target) return &*device;
  }
  return nullptr;
}

}  // namespace lpu
