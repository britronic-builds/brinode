// Network settings: device name, Wi-Fi access and the passwords of the device.
//
// The passwords are created on the device at first start and shown on its display; none
// is part of the firmware or the repository.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/network.h"
#include "storage/key_value_store.h"

namespace lpu {

// Lower case letters, digits and inner hyphens: valid as host name (RFC 1123).
bool isValidDeviceName(const char* name);

// Lower case, blanks and underscores to hyphens. Returns false if the result is invalid.
bool normalizeDeviceName(const char* input, char* out, size_t outSize);

// "brinode-xxxx" from the last two bytes of the MAC address.
void defaultDeviceName(const uint8_t mac[6], char* out, size_t outSize);

// Fills `out` with outSize - 1 characters that are easy to tell apart on the display.
using RandomSource = uint32_t (*)();
void randomPassword(char* out, size_t outSize, RandomSource random);

class NetSettings {
 public:
  explicit NetSettings(KeyValueStore& store) : store_(store) {}

  void load(const uint8_t mac[6]);
  // Creates missing passwords. Separate from load(): the random numbers of the ESP32 are
  // only good once Wi-Fi is running.
  void ensurePasswords(RandomSource random);

  // `name` must be normalized.
  bool setDeviceName(const char* name);
  void setWifi(const char* ssid, const char* password);

  const char* deviceName() const { return name_; }
  bool hasWifi() const { return ssid_[0] != '\0'; }
  const char* ssid() const { return ssid_; }
  const char* wifiPassword() const { return wifiPassword_; }
  const char* ownPassword() const { return ownPassword_; }
  const char* updatePassword() const { return updatePassword_; }

 private:
  static constexpr size_t kOwnPasswordLength = 10;
  static constexpr size_t kUpdatePasswordLength = 12;

  KeyValueStore& store_;
  char name_[kDeviceNameSize] = "";
  char ssid_[kSsidSize] = "";
  char wifiPassword_[kWifiPasswordSize] = "";
  char ownPassword_[kWifiPasswordSize] = "";
  char updatePassword_[kUpdatePasswordSize] = "";
};

}  // namespace lpu
