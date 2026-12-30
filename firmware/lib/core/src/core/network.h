// Network state as the user interface sees it, and what it can ask for. Implemented by
// lib/net; here so that the screens do not depend on Wi-Fi code. App loop only.
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {

constexpr size_t kDeviceNameSize = 25;    // including the terminator, as all sizes here
constexpr size_t kSsidSize = 33;          // IEEE 802.11: 32 bytes
constexpr size_t kWifiPasswordSize = 64;  // WPA2: 8 to 63 characters
constexpr size_t kUpdatePasswordSize = 33;

// User name that goes with the update password in the browser.
constexpr char kUpdateUser[] = "admin";

enum class WifiMode : uint8_t {
  Off,
  Connecting,   // to the stored or a new network
  Online,       // member of a network
  AccessPoint,  // own network, because none is known or in reach
};

// Outcome of the last NetworkControl::join().
enum class JoinResult : uint8_t { None, Pending, Joined, WrongPassword, NotFound, Failed };

struct NetworkStatus {
  WifiMode mode = WifiMode::Off;
  JoinResult join = JoinResult::None;
  bool scanning = false;
  int8_t rssi = 0;                                // dBm, only while online
  char name[kDeviceNameSize] = "";                // device name, also name of the own network
  char ssid[kSsidSize] = "";                      // network joined or being joined
  char accessPoint[18] = "";                      // its MAC address (BSSID), only while online
  uint8_t channel = 0;                            // only while online
  char ip[16] = "";                               // empty without a connection
  char ownPassword[kWifiPasswordSize] = "";       // of the own network
  char updatePassword[kUpdatePasswordSize] = "";  // for /update and ArduinoOTA
};

struct WifiNetwork {
  char ssid[kSsidSize];
  int8_t rssi;
  bool secured;
};

// Scan result: strongest first, each name once, hidden networks left out.
class WifiNetworkList {
 public:
  static constexpr size_t kCapacity = 12;

  void clear() { count_ = 0; }
  void add(const char* ssid, int8_t rssi, bool secured);
  size_t count() const { return count_; }
  const WifiNetwork& at(size_t index) const { return networks_[index]; }

 private:
  WifiNetwork networks_[kCapacity] = {};
  size_t count_ = 0;
};

class NetworkControl {
 public:
  virtual ~NetworkControl() = default;
  virtual NetworkStatus status() const = 0;
  virtual void startScan() = 0;
  virtual const WifiNetworkList& networks() const = 0;  // of the last finished scan
  // Tries the network and stores it only if that works; see NetworkStatus::join.
  virtual void join(const char* ssid, const char* password) = 0;
  // Letters, digits and hyphens. Returns false and changes nothing if invalid.
  virtual bool setDeviceName(const char* name) = 0;
};

}  // namespace lpu
