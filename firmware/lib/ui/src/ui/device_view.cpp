#include "ui/device_view.h"

#include <cstdio>
#include <cstring>

namespace lpu {
namespace ui {

const Color kLedColors[kLedColorCount] = {Color::Red,  Color::Yellow, Color::Green,
                                          Color::Blue, Color::Purple, Color::White};

uint32_t displayColor(Color color) {
  switch (color) {
    case Color::Black:
      return 0x000000;
    case Color::Pink:
      return 0xF06292;
    case Color::Purple:
      return 0x8E24AA;
    case Color::Blue:
      return 0x1E54D0;
    case Color::LightBlue:
      return 0x64B5F6;
    case Color::Cyan:
      return 0x26C6DA;
    case Color::Green:
      return 0x2EA836;
    case Color::Yellow:
      return 0xFFD600;
    case Color::Orange:
      return 0xFB8C00;
    case Color::Red:
      return 0xE02020;
    case Color::White:
      return 0xFFFFFF;
    case Color::Off:
      break;
  }
  return 0xCBD2D9;
}

DeviceRow deviceRow(Device& device) {
  DeviceRow row;
  row.device = &device;
  row.isRemote = strcmp(device.typeName(), kRemoteType) == 0;
  row.connected = device.connected();
  if (const auto* battery = device.as<BatteryCapability>()) row.battery = battery->level();
  return row;
}

bool DeviceRows::update(const DeviceRegistry& registry) {
  size_t count = 0;
  bool changed = false;
  for (size_t i = 0; i < registry.count() && count < kCapacity; ++i) {
    Device& device = *registry.at(i);
    // The built-in speaker and lamps cannot be tested or edited here.
    if (device.parent() || device.has(CapabilityType::Sound) ||
        device.has(CapabilityType::LightShow)) {
      continue;
    }
    const DeviceRow row = deviceRow(device);
    changed = changed || count >= count_ || !(rows_[count] == row);
    rows_[count++] = row;
  }
  changed = changed || count != count_;
  count_ = count;
  return changed;
}

bool DeviceRows::pairMissing() const {
  bool hub = false;
  bool remote = false;
  for (size_t i = 0; i < count_; ++i) {
    if (rows_[i].connected) return false;
    (rows_[i].isRemote ? remote : hub) = true;
  }
  return hub && remote;
}

void formatDeviceState(const DeviceRow& row, char* out, size_t outSize) {
  if (!row.connected) {
    snprintf(out, outSize, "%s", text(Text::Lost));
  } else if (row.battery >= 0) {
    snprintf(out, outSize, "%d %%", row.battery);
  } else {
    snprintf(out, outSize, "%s", text(Text::Connected));
  }
}

const char* foundName(const FoundDevice& found) {
  if (found.name[0]) return found.name;
  switch (found.kind) {
    case FoundDevice::Kind::Hub:
      return text(Text::Train);
    case FoundDevice::Kind::Remote:
      return text(Text::Remote);
    case FoundDevice::Kind::Unknown:
      break;
  }
  return text(Text::UnknownDevice);
}

void formatFoundState(const FoundDevice& found, char* out, size_t outSize) {
  switch (found.state) {
    case FoundDevice::State::Found:
      snprintf(out, outSize, "%d dBm", found.rssi);
      break;
    case FoundDevice::State::Connecting:
      snprintf(out, outSize, "%s", text(Text::ConnectingDevice));
      break;
    case FoundDevice::State::Connected:
      snprintf(out, outSize, "%s", text(Text::Connected));
      break;
    case FoundDevice::State::Failed:
      snprintf(out, outSize, "%s", text(Text::ConnectFailed));
      break;
  }
}

uint32_t foundFingerprint(const DeviceDiscovery& discovery) {
  // FNV-1a over everything that is drawn. The order never changes during a scan.
  uint32_t hash = 2166136261u;
  const auto add = [&hash](uint32_t value) { hash = (hash ^ value) * 16777619u; };
  add(discovery.scanning());
  add(static_cast<uint32_t>(discovery.foundCount()));
  for (size_t i = 0; i < discovery.foundCount(); ++i) {
    const FoundDevice& found = discovery.found(i);
    add(static_cast<uint32_t>(found.state));
    add(static_cast<uint8_t>(found.rssi));
    for (const char* c = found.name; *c; ++c) add(static_cast<uint8_t>(*c));
  }
  return hash;
}

void MotorPanel::press(Button button, MotorCapability& motor) {
  switch (button) {
    case Button::Backward:
      motor.setSpeed(-tempo_);
      break;
    case Button::Stop:
      motor.stop();
      break;
    case Button::Forward:
      motor.setSpeed(tempo_);
      break;
  }
}

void MotorPanel::setTempo(int percent, MotorCapability& motor) {
  tempo_ = percent < kMinTempo ? kMinTempo : percent > kMaxTempo ? kMaxTempo : percent;
  if (motor.speed() != 0) motor.setSpeed(motor.speed() < 0 ? -tempo_ : tempo_);
}

MotorPanel::Button MotorPanel::active(const MotorCapability& motor) {
  return motor.speed() < 0 ? Button::Backward : motor.speed() > 0 ? Button::Forward : Button::Stop;
}

int distanceBar(int millimeters) {
  constexpr int kFarMm = 250;  // more than the sensor can see
  if (millimeters < 0 || millimeters >= kFarMm) return 0;
  return 100 - millimeters * 100 / kFarMm;
}

bool PressedKeys::onEvent(const DeviceEvent& event, const char* deviceId) {
  const bool pressed = event.type == DeviceEvent::Type::ButtonPressed;
  if (!pressed && event.type != DeviceEvent::Type::ButtonReleased) return false;
  if (event.value < 0 || event.value >= kRemoteKeyCount) return false;
  if (strcmp(event.device->id(), deviceId) != 0) return false;
  const uint32_t before = mask_;
  const uint32_t bit = 1u << event.value;
  mask_ = pressed ? mask_ | bit : mask_ & ~bit;
  return mask_ != before;
}

}  // namespace ui
}  // namespace lpu
