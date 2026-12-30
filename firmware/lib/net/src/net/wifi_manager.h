// Decides when to join the known network and when to open an own access point.
//
//   - Known network: join it. If it cannot be reached in time, open the access point and
//     look for the network again from time to time (the device may ride on a train).
//   - No known network: access point.
//   - A new network is tried first and only stored if joining works; otherwise the
//     device goes back to the old one.
//
// Independent of the hardware, which is behind WifiDriver. App loop only.
#pragma once

#include <cstdint>

#include "core/network.h"
#include "net/settings.h"

namespace lpu {

// All calls return at once; progress is polled.
class WifiDriver {
 public:
  enum class Failure : uint8_t { None, WrongPassword, NotFound, Other };
  enum class Scan : uint8_t { Running, Done, Failed };

  virtual ~WifiDriver() = default;
  // Drops the current connection first. Retries on its own until disconnect().
  virtual void connect(const char* ssid, const char* password) = 0;
  virtual void disconnect() = 0;
  virtual bool connected() = 0;   // to the network of the last connect(), with an address
  virtual Failure failure() = 0;  // last reason since connect()
  virtual void startAccessPoint(const char* ssid, const char* password) = 0;
  virtual void stopAccessPoint() = 0;
  virtual int accessPointClients() = 0;
  virtual bool startScan() = 0;
  virtual Scan scanState(WifiNetworkList& results) = 0;  // fills `results` when Done
};

class WifiManager {
 public:
  static constexpr uint32_t kConnectTimeoutMs = 20000;
  static constexpr uint32_t kRetryIntervalMs = 60000;

  WifiManager(WifiDriver& driver, NetSettings& settings) : driver_(driver), settings_(settings) {}

  void begin(uint32_t nowMs);
  void update(uint32_t nowMs);

  void startScan();
  const WifiNetworkList& networks() const { return networks_; }
  bool scanning() const { return scanning_; }

  void join(const char* ssid, const char* password, uint32_t nowMs);
  // Call after changing the device name, which is also the name of the access point.
  void nameChanged();

  WifiMode mode() const { return mode_; }
  JoinResult joinResult() const { return joinResult_; }
  const char* ssid() const;  // network joined or being joined, "" if none

 private:
  enum class Attempt : uint8_t { None, Stored, New };

  void startAttempt(Attempt attempt, uint32_t nowMs);
  void attemptSucceeded();
  void attemptFailed(uint32_t nowMs);
  void openAccessPoint(uint32_t nowMs);

  WifiDriver& driver_;
  NetSettings& settings_;
  WifiMode mode_ = WifiMode::Off;
  Attempt attempt_ = Attempt::None;
  uint32_t attemptStartMs_ = 0;
  uint32_t nextRetryMs_ = 0;
  bool accessPoint_ = false;
  bool scanning_ = false;
  WifiNetworkList networks_;
  JoinResult joinResult_ = JoinResult::None;
  char newSsid_[kSsidSize] = "";
  char newPassword_[kWifiPasswordSize] = "";
};

}  // namespace lpu
