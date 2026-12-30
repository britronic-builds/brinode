// Train hub and remote control behind the FakeTransport of the library. The messages have
// the format recorded from the real devices in WP-02 (BriSignal, test/fixtures).
#pragma once

#include <BriSignal.h>
#include <transport/FakeTransport.h>

#include <initializer_list>
#include <vector>

class SimulatedLego : public lwp3::FakeTransport {
 public:
  enum : size_t { kTrain, kRemote };
  static constexpr uint8_t kMotorPort = 1;
  static constexpr uint8_t kLedPort = 50;

  SimulatedLego() {
    addDevice(address(kTrain), "zug", advertisement(0x41));
    addDevice(address(kRemote), "Handset", advertisement(0x42), -60);
  }

  static lwp3::BleAddress address(size_t device) {
    lwp3::BleAddress result;
    const uint8_t bytes[] = {0x00, 0x11, 0x22, 0x33, 0x44, static_cast<uint8_t>(device)};
    memcpy(result.bytes, bytes, sizeof(bytes));
    return result;
  }

  lwp3::ConnectionId connect(const lwp3::BleAddress& target) override {
    const lwp3::ConnectionId id = FakeTransport::connect(target);
    if (id != lwp3::kInvalidConnection) links_.push_back(target.bytes[5]);
    return id;
  }

  // Connection used last by this device.
  lwp3::ConnectionId link(size_t device) const {
    for (size_t i = links_.size(); i-- > 0;) {
      if (links_[i] == device) return static_cast<lwp3::ConnectionId>(i);
    }
    return lwp3::kInvalidConnection;
  }

  // Answers everything that was written since the last call.
  void answer() {
    for (; handled_ < writes().size(); ++handled_) {
      const Write write = writes()[handled_];
      reply(write.connection, write.data);
    }
  }

  void send(size_t device, std::initializer_list<int> typeAndPayload) {
    notify(link(device), message(typeAndPayload));
  }

  void plug(int port, int type) {
    send(kTrain, {0x04, port, 0x01, type, 0x00, 0, 0, 0, 0x10, 0, 0, 0, 0x10});
  }
  void unplug(int port) { send(kTrain, {0x04, port, 0x00}); }

  // side: 0 = left, 1 = right
  void press(int side, int value) { send(kRemote, {0x45, side, value}); }
  void pressGreen(bool pressed) { send(kRemote, {0x01, 0x02, 0x06, pressed ? 1 : 0}); }

  void switchOff(size_t device) {
    dropConnection(link(device));
    setSwitchedOn(device, false);
    if (device == kTrain) currentSubscribed_ = false;
  }

  // Raw 58 is 35 mA with the motor off, 168 is 100 mA at 50 %, as measured.
  void sendCurrent() {
    const int percent = power > 127 ? 256 - power : power == 127 ? 0 : power;
    const int raw = motorBlocked ? 58 : 58 + percent * 22 / 10;
    if (reportsCurrent) send(kTrain, {0x45, 59, raw & 0xFF, raw >> 8});
  }

  bool hasMotor = true;
  bool motorBlocked = false;
  bool reportsCurrent = true;
  bool answersStop = true;
  bool answersCommands = true;
  int power = 0;  // of the motor, 127 = brake
  bool everRan = false;
  int stops = 0;
  int led = -1;
  int light = -1;

 private:
  static Bytes advertisement(int kind) {
    return bytes({0x97, 0x03, 0x00, kind, 0x06, 0x00, 0x41, 0x00});
  }
  static Bytes bytes(std::initializer_list<int> values) {
    Bytes result;
    for (int value : values) result.push_back(static_cast<uint8_t>(value));
    return result;
  }
  static Bytes message(std::initializer_list<int> typeAndPayload) {
    Bytes result = bytes({static_cast<int>(typeAndPayload.size()) + 2, 0x00});
    for (int value : typeAndPayload) result.push_back(static_cast<uint8_t>(value));
    return result;
  }

  void reply(lwp3::ConnectionId id, const Bytes& data) {
    const size_t device = links_[id];
    const auto send = [&](std::initializer_list<int> values) { notify(id, message(values)); };
    const int port = data[3];
    switch (static_cast<lwp3::MessageType>(data[2])) {
      case lwp3::MessageType::HubProperties:
        if (data[4] != 0x05) break;  // enable updates: no answer
        if (port == 0x01) {
          if (device == kTrain) {
            send({0x01, 0x01, 0x06, 'z', 'u', 'g'});
            if (hasMotor) plug(kMotorPort, 0x02);
            plug(kLedPort, 0x17);
            plug(59, 0x15);
            plug(60, 0x14);
          } else {
            send({0x01, 0x01, 0x06, 'H', 'a', 'n', 'd', 's', 'e', 't'});
            for (int side : {0, 1}) {
              send({0x04, side, 0x01, 0x37, 0x00, 0, 0, 0, 0x10, 0, 0, 0, 0x10});
            }
            send({0x04, 52, 0x01, 0x17, 0x00, 0, 0, 0, 0x10, 0, 0, 0, 0x10});
            send({0x04, 60, 0x01, 0x38, 0x00, 0, 0, 0, 0x10, 0, 0, 0, 0x10});
          }
        }
        if (port == 0x0B) send({0x01, 0x0B, 0x06, device == kTrain ? 0x41 : 0x42});
        if (port == 0x03) send({0x01, 0x03, 0x06, 0x00, 0x00, 0x02, 0x11});
        if (port == 0x06) send({0x01, 0x06, 0x06, 80});
        break;
      case lwp3::MessageType::PortModeInformationRequest:
        // Raw 0..4095 is 0..2444 mA.
        if (data[5] == 0x01) send({0x44, port, 0, 1, 0, 0, 0, 0, 0x00, 0xF0, 0x7F, 0x45});
        if (data[5] == 0x03) send({0x44, port, 0, 3, 0, 0, 0, 0, 0x00, 0xC0, 0x18, 0x45});
        break;
      case lwp3::MessageType::PortInputFormatSetupSingle: {
        Bytes format = data;
        format[2] = 0x47;
        notify(id, format);
        if (port == 59) currentSubscribed_ = data[9] != 0;
        break;
      }
      case lwp3::MessageType::HubActions:
        if (data[3] != 0x01) break;  // switch off
        send({0x02, 0x30});
        switchOff(device);
        break;
      case lwp3::MessageType::PortInformationRequest:
        if (port == 59) sendCurrent();
        break;
      case lwp3::MessageType::PortOutputCommand:
        if (port == kMotorPort) {
          power = data[7];
          everRan = everRan || (power != 0 && power != 127);
          if (power == 127) {
            ++stops;
            if (!answersStop) return;
          }
        }
        if (port == kMotorPort && currentSubscribed_) sendCurrent();
        if (port == 0) light = data[7];
        if (port == kLedPort) led = data[7];
        if (answersCommands) send({0x82, port, 0x0A});
        break;
      default:
        break;
    }
  }

  std::vector<size_t> links_;
  size_t handled_ = 0;
  bool currentSubscribed_ = false;
};
