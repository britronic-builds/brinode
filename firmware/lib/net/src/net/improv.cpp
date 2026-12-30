#include "net/improv.h"

#include <cstdio>
#include <cstring>

namespace lpu {

namespace {

// Name in the manifest of the web installer, which recognizes an update by it.
constexpr char kFirmwareName[] = "BriNode";

constexpr uint8_t kStart[] = {'I', 'M', 'P', 'R', 'O', 'V', 1};  // with the protocol version
constexpr size_t kTypeAt = 7;
constexpr size_t kLengthAt = 8;

constexpr uint8_t kTypeState = 1;
constexpr uint8_t kTypeError = 2;
constexpr uint8_t kTypeCommand = 3;
constexpr uint8_t kTypeResult = 4;

uint8_t checksum(const uint8_t* data, size_t size) {
  uint8_t sum = 0;
  for (size_t i = 0; i < size; ++i) sum = static_cast<uint8_t>(sum + data[i]);
  return sum;
}

}  // namespace

bool ImprovSerial::receive(uint8_t byte) {
  if (received_ < sizeof(kStart) && byte != kStart[received_]) {
    // What was taken so far is lost. No text command contains a capital I.
    received_ = 0;
    if (byte != kStart[0]) return false;
  }
  packet_[received_++] = byte;
  if (received_ == kHeaderSize && packet_[kLengthAt] > kMaxDataSize) {
    received_ = 0;
    sendError(Error::InvalidPacket);
  } else if (received_ > kLengthAt && received_ == kHeaderSize + packet_[kLengthAt] + 1u) {
    handlePacket();
    memset(packet_, 0, sizeof(packet_));  // may hold the Wi-Fi password
    received_ = 0;
  }
  return true;
}

void ImprovSerial::handlePacket() {
  const size_t size = packet_[kLengthAt];
  const uint8_t* data = packet_ + kHeaderSize;
  if (checksum(packet_, kHeaderSize + size) != data[size]) return sendError(Error::InvalidPacket);
  if (packet_[kTypeAt] == kTypeCommand) handleCommand(data, size);
}

// data: command, length of the rest, rest
void ImprovSerial::handleCommand(const uint8_t* data, size_t size) {
  if (size < 2 || data[1] != size - 2) return sendError(Error::InvalidPacket);
  switch (static_cast<Command>(data[0])) {
    case Command::SetWifi:
      return setWifi(data + 2, size - 2);
    case Command::State:
      sendState();
      if (network_.status().mode == WifiMode::Online) sendAddress(Command::State);
      return;
    case Command::Info: {
      const NetworkStatus status = network_.status();
      const char* const texts[] = {kFirmwareName, version_, chip_, status.name};
      return sendResult(Command::Info, texts, 4);
    }
    case Command::Scan:
      network_.startScan();
      pending_ = Command::Scan;
      nextNetwork_ = 0;
      return;
    default:
      return sendError(Error::UnknownCommand);
  }
}

// data: length of the name, name, length of the password, password
void ImprovSerial::setWifi(const uint8_t* data, size_t size) {
  char ssid[kSsidSize] = "";
  char password[kWifiPasswordSize] = "";
  const size_t ssidLength = size > 0 ? data[0] : 0;
  if (ssidLength == 0 || ssidLength >= sizeof(ssid) || size < ssidLength + 2) {
    return sendError(Error::InvalidPacket);
  }
  const size_t passwordLength = data[1 + ssidLength];
  if (passwordLength >= sizeof(password) || size != ssidLength + passwordLength + 2) {
    return sendError(Error::InvalidPacket);
  }
  memcpy(ssid, data + 1, ssidLength);
  memcpy(password, data + 2 + ssidLength, passwordLength);
  network_.join(ssid, password);
  pending_ = Command::SetWifi;
  sendState();
}

void ImprovSerial::update() {
  if (pending_ == Command::None) return;
  const NetworkStatus status = network_.status();
  if (pending_ == Command::SetWifi) {
    if (status.join == JoinResult::Pending) return;
    pending_ = Command::None;
    if (status.join != JoinResult::Joined) sendError(Error::CannotConnect);
    sendState();
    if (status.join == JoinResult::Joined) sendAddress(Command::SetWifi);
    return;
  }

  if (status.scanning) return;
  // One network per call: the USB port of the CoreS3 drops what does not fit into its buffer.
  const WifiNetworkList& networks = network_.networks();
  if (nextNetwork_ < networks.count()) {
    const WifiNetwork& network = networks.at(nextNetwork_++);
    char rssi[8];
    snprintf(rssi, sizeof(rssi), "%d", network.rssi);
    const char* const texts[] = {network.ssid, rssi, network.secured ? "YES" : "NO"};
    sendResult(Command::Scan, texts, 3);
  } else {
    pending_ = Command::None;
    sendResult(Command::Scan, nullptr, 0);  // end of the list
  }
}

void ImprovSerial::sendState() {
  const State state = pending_ == Command::SetWifi                 ? State::Provisioning
                      : network_.status().mode == WifiMode::Online ? State::Provisioned
                                                                   : State::Ready;
  const uint8_t data = static_cast<uint8_t>(state);
  send(kTypeState, &data, 1);
}

void ImprovSerial::sendError(Error error) {
  const uint8_t data = static_cast<uint8_t>(error);
  send(kTypeError, &data, 1);
}

// Of the page for the tablet. The number instead of the name: not every PC resolves ".local".
void ImprovSerial::sendAddress(Command command) {
  char address[32];
  snprintf(address, sizeof(address), "http://%s/", network_.status().ip);
  const char* const texts[] = {address};
  sendResult(command, texts, 1);
}

// data: command, length of the rest, then every text with its length in front
void ImprovSerial::sendResult(Command command, const char* const* texts, size_t count) {
  uint8_t data[128];  // the longest: a network with 32 characters, or the info
  size_t size = 2;
  for (size_t i = 0; i < count; ++i) {
    const size_t length = strlen(texts[i]);
    if (size + 1 + length > sizeof(data)) break;
    data[size++] = static_cast<uint8_t>(length);
    memcpy(data + size, texts[i], length);
    size += length;
  }
  data[0] = static_cast<uint8_t>(command);
  data[1] = static_cast<uint8_t>(size - 2);
  send(kTypeResult, data, size);
}

// In one piece, so that no log line of another task gets in between. A packet has to start on a
// new line, or the receiver takes it for a part of the log.
void ImprovSerial::send(uint8_t type, const uint8_t* data, size_t size) {
  uint8_t out[1 + kHeaderSize + 128 + 2];
  out[0] = '\n';
  uint8_t* packet = out + 1;
  memcpy(packet, kStart, sizeof(kStart));
  packet[kTypeAt] = type;
  packet[kLengthAt] = static_cast<uint8_t>(size);
  memcpy(packet + kHeaderSize, data, size);
  packet[kHeaderSize + size] = checksum(packet, kHeaderSize + size);
  packet[kHeaderSize + size + 1] = '\n';
  write_(out, 1 + kHeaderSize + size + 2);
}

}  // namespace lpu
