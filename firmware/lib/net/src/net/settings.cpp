#include "net/settings.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace lpu {

namespace {

constexpr char kTag[] = "net";

// NVS keys, at most 15 characters.
constexpr char kKeyName[] = "name";
constexpr char kKeySsid[] = "wifi_ssid";
constexpr char kKeyWifiPassword[] = "wifi_pass";
constexpr char kKeyOwnPassword[] = "ap_pass";
constexpr char kKeyUpdatePassword[] = "ota_pass";

bool isLetterOrDigit(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

}  // namespace

bool isValidDeviceName(const char* name) {
  const size_t length = strlen(name);
  if (length == 0 || length >= kDeviceNameSize) return false;
  for (size_t i = 0; i < length; ++i) {
    const bool inner = i > 0 && i < length - 1;
    if (!isLetterOrDigit(name[i]) && !(inner && name[i] == '-')) return false;
  }
  return true;
}

bool normalizeDeviceName(const char* input, char* out, size_t outSize) {
  if (strlen(input) >= outSize) return false;
  size_t length = 0;
  for (const char* c = input; *c; ++c) {
    char mapped = *c;
    if (mapped >= 'A' && mapped <= 'Z') mapped = static_cast<char>(mapped - 'A' + 'a');
    if (mapped == ' ' || mapped == '_') mapped = '-';
    out[length++] = mapped;
  }
  out[length] = '\0';
  return isValidDeviceName(out);
}

void defaultDeviceName(const uint8_t mac[6], char* out, size_t outSize) {
  snprintf(out, outSize, "brinode-%02x%02x", mac[4], mac[5]);
}

void randomPassword(char* out, size_t outSize, RandomSource random) {
  // 32 characters (x twice), so five random bits select one. Without i, l, o, 0 and 1.
  static constexpr char kCharacters[] = "abcdefghjkmnpqrstuvwxyz23456789x";
  static_assert(sizeof(kCharacters) == 33, "must have 32 characters");
  if (outSize == 0) return;
  for (size_t i = 0; i + 1 < outSize; ++i) out[i] = kCharacters[random() >> 27];
  out[outSize - 1] = '\0';
}

void NetSettings::load(const uint8_t mac[6]) {
  if (!store_.getString(kKeyName, name_, sizeof(name_)) || !isValidDeviceName(name_)) {
    defaultDeviceName(mac, name_, sizeof(name_));
  }
  store_.getString(kKeySsid, ssid_, sizeof(ssid_));
  store_.getString(kKeyWifiPassword, wifiPassword_, sizeof(wifiPassword_));
  store_.getString(kKeyOwnPassword, ownPassword_, sizeof(ownPassword_));
  store_.getString(kKeyUpdatePassword, updatePassword_, sizeof(updatePassword_));
}

void NetSettings::ensurePasswords(RandomSource random) {
  if (strlen(ownPassword_) < 8) {  // minimum of WPA2
    randomPassword(ownPassword_, kOwnPasswordLength + 1, random);
    if (!store_.putString(kKeyOwnPassword, ownPassword_)) LOG_E(kTag, "settings not stored");
  }
  if (updatePassword_[0] == '\0') {
    randomPassword(updatePassword_, kUpdatePasswordLength + 1, random);
    if (!store_.putString(kKeyUpdatePassword, updatePassword_)) LOG_E(kTag, "settings not stored");
  }
}

bool NetSettings::setDeviceName(const char* name) {
  if (!isValidDeviceName(name)) return false;
  snprintf(name_, sizeof(name_), "%s", name);
  if (!store_.putString(kKeyName, name_)) LOG_E(kTag, "settings not stored");
  return true;
}

void NetSettings::setWifi(const char* ssid, const char* password) {
  snprintf(ssid_, sizeof(ssid_), "%s", ssid);
  snprintf(wifiPassword_, sizeof(wifiPassword_), "%s", password);
  const bool stored =
      store_.putString(kKeySsid, ssid_) && store_.putString(kKeyWifiPassword, wifiPassword_);
  if (!stored) LOG_E(kTag, "settings not stored");
}

}  // namespace lpu
