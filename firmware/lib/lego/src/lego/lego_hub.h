// A hub or remote control with everything plugged into it, seen as devices.
#pragma once

#include <BriSignal.h>

#include <optional>

#include "devices/device_registry.h"
#include "devices/remote_key.h"

namespace lpu {

class LegoHub;

// A device plugged into a port of a hub.
class LegoPort final : public Device {
 public:
  LegoPort(LegoHub& hub, const char* id, uint8_t portId, lwp3::IoType type);

  bool connected() const override;
  const char* name() const override { return label_; }
  void update(uint32_t nowMs) override;

  uint8_t portId() const { return portId_; }
  lwp3::IoType ioType() const { return type_; }
  bool motorStopped() const { return motor_.stopped(); }

  // The port object of the library is only valid while the hub is connected.
  void attach(lwp3::Port& port);
  void release();

  // Whether the device belongs to the hub itself and gets no LegoPort.
  static bool isBuiltIn(lwp3::IoType type);

 private:
  // Commands that did not fit into the queue of the hub are repeated in update().
  class Motor final : public MotorCapability {
   public:
    explicit Motor(LegoPort& owner) : owner_(owner) {}
    void applySpeed(int percent) override;
    void stop() override;
    int speed() const override { return speed_; }
    void update();
    void release();
    bool stopped() const { return speed_ == 0 && !stopUnsent_ && stopsPending_ == 0; }

   private:
    void sendStop();
    void onStopResult(const lwp3::CommandResult& result);

    LegoPort& owner_;
    int8_t speed_ = 0;
    bool speedUnsent_ = false;
    bool stopUnsent_ = false;
    uint8_t stopsPending_ = 0;
    bool stopFailed_ = false;
  };

  class Light final : public LightCapability {
   public:
    explicit Light(LegoPort& owner) : owner_(owner) {}
    void setBrightness(int percent) override;
    int brightness() const override { return brightness_; }
    void update();
    void release();

   private:
    LegoPort& owner_;
    uint8_t brightness_ = 0;
    bool unsent_ = false;
  };

  class ColorSensor final : public ColorSensorCapability {
   public:
    Color color() const override { return value; }
    Color value = Color::Off;
  };

  class DistanceSensor final : public DistanceSensorCapability {
   public:
    int distance() const override { return value; }
    int value = -1;
  };

  template <typename T>
  T* driver() const {
    return port_ ? port_->as<T>() : nullptr;
  }
  void subscribeSensor();

  LegoHub& hub_;
  uint8_t portId_;
  lwp3::IoType type_;
  char label_[4];
  lwp3::Port* port_ = nullptr;
  bool subscribed_ = true;
  Motor motor_{*this};
  Light light_{*this};
  ColorSensor color_;
  DistanceSensor distance_;
};

class LegoHub final : public Device {
 public:
  static constexpr size_t kMaxPorts = 6;

  LegoHub(DeviceRegistry& registry, const char* id, const lwp3::BleAddress& address, bool isRemote);

  bool connected() const override { return hub_ != nullptr; }
  const char* name() const override { return name_; }
  void update(uint32_t nowMs) override;

  const lwp3::BleAddress& address() const { return address_; }
  // The kind of the address is only known once a remembered hub is seen.
  void setAddress(const lwp3::BleAddress& address) { address_ = address; }
  bool motorsStopped() const;

  // Called from HubManager::onConnected and onDisconnected. The first connect() also puts
  // the hub into the registry; false if that is full.
  bool connect(lwp3::Hub& hub);
  // Puts a hub into the registry as lost that was connected before the last restart. It has no
  // children until it is connected.
  bool remember(const char* name);
  void lose();
  // Together with the children. The object can be destroyed afterwards.
  void leaveRegistry();
  lwp3::Hub* hub() const { return hub_; }

  void setMotorsAllowed(bool allowed) { motorsAllowed_ = allowed; }
  bool motorsAllowed() const { return motorsAllowed_; }

  bool monitorCurrent(bool on);
  int current() const { return current_; }

  // For LegoPort.
  void notifyValue(Device& device, CapabilityType capability, int32_t value);

  bool leaving = false;     // disconnected on request
  bool searchSelf = false;  // the library does not search for it
  // Attempt to connect that LegoDevices has started, until its result is known.
  lwp3::Hub* attempt = nullptr;

 private:
  class Rgb final : public RgbCapability {
   public:
    explicit Rgb(LegoHub& owner) : owner_(owner) {}
    void setColor(Color color) override;
    void update();
    void release() { unsent_ = false; }

   private:
    LegoHub& owner_;
    Color color_ = Color::Off;
    bool unsent_ = false;
  };

  class Battery final : public BatteryCapability {
   public:
    int level() const override { return value; }
    int value = -1;
  };

  class Buttons final : public ButtonsCapability {};

  void notify(DeviceEvent::Type type, Device& device);
  void notifyKey(RemoteKey key, bool pressed);
  void attach(lwp3::Port& port);
  void detach(lwp3::Port& port);
  void removePort(std::optional<LegoPort>& slot);
  void onRemoteButton(lwp3::RemoteSide side, lwp3::RemoteButton button);
  void onGreenButton(bool pressed);
  void releaseKeys();
  void subscribe();
  void onCurrentRange(const lwp3::CommandResult& result);

  DeviceRegistry& registry_;
  lwp3::BleAddress address_;
  lwp3::Hub* hub_ = nullptr;
  bool registered_ = false;
  bool motorsAllowed_ = true;
  char name_[lwp3::kMaxHubNameLength + 1] = "";

  Rgb rgb_{*this};
  Battery battery_;
  Buttons buttons_;
  bool subscribed_ = true;
  lwp3::RemoteButton held_[2] = {lwp3::RemoteButton::Released, lwp3::RemoteButton::Released};
  bool greenHeld_ = false;

  std::optional<LegoPort> ports_[kMaxPorts];
  uint32_t settleMs_ = 0;  // when ports that are still empty after connecting are removed
  bool settling_ = false;
  uint32_t nowMs_ = 0;

  float currentRawMax_ = 0;
  float currentSiMax_ = 0;
  int current_ = -1;
};

}  // namespace lpu
