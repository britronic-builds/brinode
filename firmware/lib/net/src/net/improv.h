// Choosing the Wi-Fi over USB: the device side of "Improv Wi-Fi Serial", which the web installer
// (ESP Web Tools) speaks. Protocol: https://www.improv-wifi.com/serial/
//
// Its packets share the serial port with the log and the text commands:
//   "IMPROV" version type length data[length] checksum
//
// Independent of the hardware. App loop only.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/network.h"

namespace lpu {

class ImprovSerial {
 public:
  using Write = void (*)(const uint8_t* data, size_t size);

  // `version` and `chip` must stay valid.
  ImprovSerial(NetworkControl& network, const char* version, const char* chip, Write write)
      : network_(network), version_(version), chip_(chip), write_(write) {}

  // Takes one received byte. Returns false if it does not belong to a packet.
  bool receive(uint8_t byte);
  // Answers what takes time: the scan and joining a network.
  void update();

 private:
  enum class Command : uint8_t { None = 0, SetWifi = 1, State = 2, Info = 3, Scan = 4 };
  enum class State : uint8_t { Ready = 2, Provisioning = 3, Provisioned = 4 };
  enum class Error : uint8_t { None = 0, InvalidPacket = 1, UnknownCommand = 2, CannotConnect = 3 };

  static constexpr size_t kHeaderSize = 9;
  // The longest command sets the Wi-Fi: command, length, then two texts with their lengths.
  static constexpr size_t kMaxDataSize = 2 + kSsidSize + kWifiPasswordSize;

  void handlePacket();
  void handleCommand(const uint8_t* data, size_t size);
  void setWifi(const uint8_t* data, size_t size);
  void sendState();
  void sendError(Error error);
  void sendAddress(Command command);
  void sendResult(Command command, const char* const* texts, size_t count);
  void send(uint8_t type, const uint8_t* data, size_t size);

  NetworkControl& network_;
  const char* version_;
  const char* chip_;
  Write write_;
  uint8_t packet_[kHeaderSize + kMaxDataSize + 1];
  size_t received_ = 0;
  Command pending_ = Command::None;  // SetWifi or Scan
  size_t nextNetwork_ = 0;           // of the scan result
};

}  // namespace lpu
