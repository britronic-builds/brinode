#include "lego/lego_hub.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace lpu {

namespace {

constexpr char kTag[] = "lego";
constexpr uint32_t kSettleMs = 3000;
constexpr uint8_t kCurrentMode = 0x00;  // "CUR L", mA, recorded in WP-02

const char* portTypeName(lwp3::IoType type) {
  if (lwp3::BasicMotor::supports(type)) return "motor";
  if (lwp3::Light::supports(type)) return "light";
  if (lwp3::ColorDistanceSensor::supports(type)) return "sensor";
  return "unknown";
}

// Both follow the numbering of the protocol, 3.32.21.; only "nothing" differs.
lwp3::Color toLego(Color color) {
  return color == Color::Off ? lwp3::Color::Black : static_cast<lwp3::Color>(color);
}
Color fromLego(lwp3::Color color) {
  return color <= lwp3::Color::White ? static_cast<Color>(color) : Color::Off;
}
static_assert(static_cast<int>(Color::Pink) == static_cast<int>(lwp3::Color::Pink) &&
                  static_cast<int>(Color::Green) == static_cast<int>(lwp3::Color::Green) &&
                  static_cast<int>(Color::White) == static_cast<int>(lwp3::Color::White),
              "colors are converted by their number");

int clamp(int value, int low, int high) { return value < low ? low : value > high ? high : value; }

}  // namespace

// --- LegoPort ---------------------------------------------------------------------------

LegoPort::LegoPort(LegoHub& hub, const char* id, uint8_t portId, lwp3::IoType type)
    : Device(id, portTypeName(type), portTypeName(type), &hub),
      hub_(hub),
      portId_(portId),
      type_(type) {
  // The sockets are printed "A", "B", ...; higher numbers are ports inside of a hub.
  if (portId < 4) {
    snprintf(label_, sizeof(label_), "%c", 'A' + portId);
  } else {
    snprintf(label_, sizeof(label_), "%u", static_cast<unsigned>(portId));
  }
  if (lwp3::BasicMotor::supports(type)) addCapability(motor_);
  if (lwp3::Light::supports(type)) addCapability(light_);
  if (lwp3::ColorDistanceSensor::supports(type)) {
    addCapability(color_);
    addCapability(distance_);
  }
}

bool LegoPort::isBuiltIn(lwp3::IoType type) {
  switch (type) {
    case lwp3::IoType::Button:
    case lwp3::IoType::Voltage:
    case lwp3::IoType::Current:
    case lwp3::IoType::PiezoTone:
    case lwp3::IoType::RgbLight:
    case lwp3::IoType::InternalTilt:
    case lwp3::IoType::RemoteButtons:
    case lwp3::IoType::RemoteRssi:
      return true;
    default:
      return false;
  }
}

bool LegoPort::connected() const { return hub_.connected() && port_ != nullptr; }

void LegoPort::attach(lwp3::Port& port) {
  port_ = &port;
  subscribeSensor();
}

void LegoPort::release() {
  port_ = nullptr;
  subscribed_ = true;
  motor_.release();
  light_.release();
  color_.value = Color::Off;
  distance_.value = -1;
}

void LegoPort::subscribeSensor() {
  auto* sensor = driver<lwp3::ColorDistanceSensor>();
  if (!sensor) return;
  const bool color = sensor->onColor([this](lwp3::ColorDistanceSensor&, lwp3::Color value) {
    color_.value = fromLego(value);
    hub_.notifyValue(*this, CapabilityType::ColorSensor, static_cast<int32_t>(color_.value));
  });
  const bool distance = sensor->onDistance([this](lwp3::ColorDistanceSensor&, int millimeters) {
    distance_.value = millimeters;
    hub_.notifyValue(*this, CapabilityType::DistanceSensor, millimeters);
  });
  subscribed_ = color && distance;
}

void LegoPort::update(uint32_t) {
  if (!port_) return;
  if (!subscribed_) subscribeSensor();
  motor_.update();
  light_.update();
}

void LegoPort::Motor::applySpeed(int speed) {
  if (speed == 0) return stop();
  if (!owner_.connected() || !owner_.hub_.motorsAllowed()) return;
  speed_ = static_cast<int8_t>(speed);
  stopUnsent_ = false;
  auto* motor = owner_.driver<lwp3::BasicMotor>();
  speedUnsent_ = motor && !motor->setPower(speed);
}

void LegoPort::Motor::stop() {
  // Repeated taps must not fill the queue of the hub.
  if (speed_ == 0 && (stopsPending_ > 0 || stopUnsent_)) return;
  speed_ = 0;
  speedUnsent_ = false;
  stopFailed_ = false;
  if (owner_.connected()) sendStop();
}

// Brakes: coasting to a halt would not be a stop at once. Asks for a confirmation, because a
// lost stop command is the one thing that must not go unnoticed.
void LegoPort::Motor::sendStop() {
  auto* motor = owner_.driver<lwp3::BasicMotor>();
  if (!motor) return;
  stopUnsent_ = !motor->brake([this](const lwp3::CommandResult& result) { onStopResult(result); });
  if (!stopUnsent_) ++stopsPending_;
}

void LegoPort::Motor::onStopResult(const lwp3::CommandResult& result) {
  if (stopsPending_ > 0) --stopsPending_;
  if (result.ok() || speed_ != 0 || result.status == lwp3::CommandStatus::Disconnected ||
      result.status == lwp3::CommandStatus::Detached) {
    return;
  }
  // Again until it is confirmed or the connection ends. Reported once per stop.
  if (!stopFailed_) {
    LOG_W(kTag, "%s: stop not confirmed (%s), repeating", owner_.id(),
          lwp3::commandStatusName(result.status));
  }
  stopFailed_ = true;
  stopUnsent_ = true;
}

void LegoPort::Motor::update() {
  if (stopUnsent_) {
    sendStop();
  } else if (speedUnsent_) {
    auto* motor = owner_.driver<lwp3::BasicMotor>();
    speedUnsent_ = motor && !motor->setPower(speed_);
  }
}

// The hub switches its outputs off when the connection is lost.
void LegoPort::Motor::release() {
  speed_ = 0;
  speedUnsent_ = stopUnsent_ = false;
  stopsPending_ = 0;
}

void LegoPort::Light::setBrightness(int percent) {
  if (!owner_.connected()) return;
  brightness_ = static_cast<uint8_t>(clamp(percent, 0, 100));
  unsent_ = true;
  update();
}

void LegoPort::Light::update() {
  if (!unsent_) return;
  auto* light = owner_.driver<lwp3::Light>();
  unsent_ = light && !light->setBrightness(brightness_);
}

void LegoPort::Light::release() {
  brightness_ = 0;
  unsent_ = false;
}

// --- LegoHub ----------------------------------------------------------------------------

LegoHub::LegoHub(DeviceRegistry& registry, const char* id, const lwp3::BleAddress& address,
                 bool isRemote)
    : Device(id, isRemote ? kRemoteType : kHubType, isRemote ? kRemoteType : "train"),
      registry_(registry),
      address_(address) {
  addCapability(rgb_);
  addCapability(battery_);
  addCapability(buttons_);
}

void LegoHub::notify(DeviceEvent::Type type, Device& device) {
  registry_.notify({type, &device, CapabilityType::Motor, 0});
}

void LegoHub::notifyValue(Device& device, CapabilityType capability, int32_t value) {
  registry_.notify({DeviceEvent::Type::ValueChanged, &device, capability, value});
}

void LegoHub::notifyKey(RemoteKey key, bool pressed) {
  registry_.notify({pressed ? DeviceEvent::Type::ButtonPressed : DeviceEvent::Type::ButtonReleased,
                    this, CapabilityType::Buttons, static_cast<int32_t>(key)});
}

bool LegoHub::remember(const char* name) {
  snprintf(name_, sizeof(name_), "%s", name);
  registered_ = registry_.add(*this);
  searchSelf = true;
  return registered_;
}

bool LegoHub::connect(lwp3::Hub& hub) {
  if (!registered_) {
    if (!registry_.add(*this)) return false;
    registered_ = true;
  }
  hub_ = &hub;
  searchSelf = false;
  snprintf(name_, sizeof(name_), "%s", hub.name());
  battery_.value = hub.batteryLevel();
  lwp3::Version version;
  const bool known = hub.firmwareVersion(version);
  LOG_I(kTag, "%s \"%s\" connected, firmware %u.%u.%02u.%04u%s, battery %d %%", typeName(), name_,
        version.majorVersion, version.minorVersion, version.bugfix, version.build,
        known ? "" : " (unknown)", battery_.value);
  notify(DeviceEvent::Type::Connected, *this);

  // The ports follow right after this through onDeviceAttached.
  hub.onDeviceAttached([this](lwp3::Port& port) { attach(port); });
  hub.onDeviceDetached([this](lwp3::Port& port) { detach(port); });
  subscribed_ = false;  // see update()
  settling_ = true;
  settleMs_ = nowMs_ + kSettleMs;
  return true;
}

void LegoHub::subscribe() {
  const bool green = hub_->onButton([this](lwp3::Hub&, bool pressed) { onGreenButton(pressed); });
  const bool battery = hub_->onBatteryLevel([this](lwp3::Hub&, int percent) {
    battery_.value = percent;
    notifyValue(*this, CapabilityType::Battery, percent);
  });
  bool keys = true;
  for (size_t i = 0; lwp3::Port* port = hub_->portAt(i); ++i) {
    auto* buttons = port->as<lwp3::RemoteButtons>();
    if (!buttons) continue;
    keys = buttons->onButton([this](lwp3::RemoteButtons& source, lwp3::RemoteButton button) {
      onRemoteButton(source.side(), button);
    }) && keys;
  }
  subscribed_ = green && battery && keys;
}

void LegoHub::lose() {
  hub_ = nullptr;
  current_ = -1;
  currentRawMax_ = currentSiMax_ = 0;
  subscribed_ = true;
  settling_ = false;
  rgb_.release();
  releaseKeys();
  for (auto& port : ports_) {
    if (!port) continue;
    port->release();
    notify(DeviceEvent::Type::Disconnected, *port);
  }
  notify(DeviceEvent::Type::Disconnected, *this);
  LOG_W(kTag, "%s \"%s\" disconnected", typeName(), name_);
}

void LegoHub::leaveRegistry() {
  for (auto& port : ports_) {
    if (port) removePort(port);
  }
  if (registered_) registry_.remove(*this);
  registered_ = false;
}

void LegoHub::attach(lwp3::Port& port) {
  LOG_I(kTag, "%s port %u: type 0x%04X", name_, static_cast<unsigned>(port.id()),
        static_cast<unsigned>(port.ioType()));
  if (port.ioType() == lwp3::IoType::RemoteButtons) subscribed_ = false;
  if (LegoPort::isBuiltIn(port.ioType())) return;

  std::optional<LegoPort>* slot = nullptr;
  for (auto& candidate : ports_) {
    if (candidate && candidate->portId() == port.id()) {
      if (candidate->ioType() == port.ioType()) {
        candidate->attach(port);  // reconnected
        notify(DeviceEvent::Type::Connected, *candidate);
        return;
      }
      removePort(candidate);
      slot = &candidate;
      break;
    }
    if (!candidate && !slot) slot = &candidate;
  }
  if (!slot) {
    LOG_W(kTag, "%s: too many devices", name_);
    return;
  }
  char childId[kIdSize];
  snprintf(childId, sizeof(childId), "%.17s-p%u", id(), static_cast<unsigned>(port.id()));
  slot->emplace(*this, childId, port.id(), port.ioType());
  (*slot)->attach(port);
  if (!registry_.add(**slot)) {
    LOG_W(kTag, "no room for %s", childId);
    slot->reset();
  }
}

void LegoHub::detach(lwp3::Port& port) {
  for (auto& candidate : ports_) {
    if (candidate && candidate->portId() == port.id()) removePort(candidate);
  }
}

void LegoHub::removePort(std::optional<LegoPort>& slot) {
  slot->release();
  registry_.remove(*slot);
  slot.reset();
}

void LegoHub::update(uint32_t nowMs) {
  nowMs_ = nowMs;
  if (!hub_) return;
  if (!subscribed_) subscribe();
  rgb_.update();
  if (settling_ && static_cast<int32_t>(nowMs - settleMs_) >= 0) {
    settling_ = false;
    for (auto& port : ports_) {
      if (port && !port->connected()) removePort(port);  // unplugged while switched off
    }
  }
}

bool LegoHub::motorsStopped() const {
  for (const auto& port : ports_) {
    if (port && !port->motorStopped()) return false;
  }
  return true;
}

void LegoHub::onGreenButton(bool pressed) {
  if (pressed == greenHeld_) return;
  greenHeld_ = pressed;
  notifyKey(RemoteKey::Green, pressed);
}

// The remote control reports one button at a time for each side.
void LegoHub::onRemoteButton(lwp3::RemoteSide side, lwp3::RemoteButton button) {
  const bool left = side == lwp3::RemoteSide::Left;
  const auto toKey = [left](lwp3::RemoteButton value) {
    switch (value) {
      case lwp3::RemoteButton::Plus:
        return left ? RemoteKey::APlus : RemoteKey::BPlus;
      case lwp3::RemoteButton::Minus:
        return left ? RemoteKey::AMinus : RemoteKey::BMinus;
      default:
        return left ? RemoteKey::AStop : RemoteKey::BStop;
    }
  };
  lwp3::RemoteButton& held = held_[left ? 0 : 1];
  const lwp3::RemoteButton before = held;
  if (before == button) return;
  held = button;
  if (before != lwp3::RemoteButton::Released) notifyKey(toKey(before), false);
  if (button != lwp3::RemoteButton::Released) notifyKey(toKey(button), true);
}

void LegoHub::releaseKeys() {
  onRemoteButton(lwp3::RemoteSide::Left, lwp3::RemoteButton::Released);
  onRemoteButton(lwp3::RemoteSide::Right, lwp3::RemoteButton::Released);
  onGreenButton(false);
}

// Sent by the next update(), behind the motor commands given until then. The library waits for the
// answer to each command, about 100 ms: a color in front of "drive" would let the train start late,
// and as it stops on time, it would drive for a shorter time than the program says.
void LegoHub::Rgb::setColor(Color color) {
  if (!owner_.connected()) return;
  color_ = color;
  unsent_ = true;
}

void LegoHub::Rgb::update() {
  if (!unsent_) return;
  lwp3::Port* port = owner_.hub_->findPort(lwp3::IoType::RgbLight);
  auto* light = port ? port->as<lwp3::RgbLight>() : nullptr;
  // Without the port it is too early: the hub announces its ports after the connection.
  if (light) unsent_ = !light->setColor(toLego(color_));
}

// --- Motor current ----------------------------------------------------------------------

bool LegoHub::monitorCurrent(bool on) {
  lwp3::Port* port = hub_ ? hub_->findPort(lwp3::IoType::Current) : nullptr;
  if (!port) return false;
  if (!on) {
    current_ = -1;
    port->onValue(nullptr);
    return port->setInputFormat(kCurrentMode, 1, false);
  }
  port->onValue([this](lwp3::Port&, const lwp3::ByteView& value) {
    uint16_t raw = 0;
    if (currentRawMax_ <= 0 || currentSiMax_ <= 0 || !value.getUInt16(0, raw)) return;
    current_ = static_cast<int>(static_cast<float>(raw) * currentSiMax_ / currentRawMax_ + 0.5f);
  });
  // 3.21.: the hub tells the scale of its values itself.
  const auto range = [this](const lwp3::CommandResult& result) { onCurrentRange(result); };
  return port->requestModeInformation(kCurrentMode, lwp3::ModeInformationType::Raw, range) &&
         port->requestModeInformation(kCurrentMode, lwp3::ModeInformationType::Si, range) &&
         port->setInputFormat(kCurrentMode, 2, true) &&
         // 3.22.: the subscription only reports changes.
         port->requestValue();
}

void LegoHub::onCurrentRange(const lwp3::CommandResult& result) {
  lwp3::PortModeInformationMessage info;
  if (!result.ok() ||
      lwp3::decodePortModeInformation(*result.reply, info) != lwp3::DecodeStatus::Ok)
    return;
  (info.type == lwp3::ModeInformationType::Raw ? currentRawMax_ : currentSiMax_) = info.range.max;
}

}  // namespace lpu
