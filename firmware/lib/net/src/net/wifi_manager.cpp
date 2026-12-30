#include "net/wifi_manager.h"

#include <cstdio>

#include "core/log.h"

namespace lpu {

namespace {
constexpr char kTag[] = "wifi";

bool reached(uint32_t nowMs, uint32_t targetMs) {
  return static_cast<int32_t>(nowMs - targetMs) >= 0;
}
}  // namespace

void WifiManager::begin(uint32_t nowMs) {
  if (settings_.hasWifi()) {
    mode_ = WifiMode::Connecting;
    startAttempt(Attempt::Stored, nowMs);
  } else {
    openAccessPoint(nowMs);
  }
}

const char* WifiManager::ssid() const {
  if (attempt_ == Attempt::New) return newSsid_;
  return mode_ == WifiMode::AccessPoint ? "" : settings_.ssid();
}

void WifiManager::startAttempt(Attempt attempt, uint32_t nowMs) {
  attempt_ = attempt;
  attemptStartMs_ = nowMs;
  const bool isNew = attempt == Attempt::New;
  driver_.connect(isNew ? newSsid_ : settings_.ssid(),
                  isNew ? newPassword_ : settings_.wifiPassword());
}

void WifiManager::openAccessPoint(uint32_t nowMs) {
  mode_ = WifiMode::AccessPoint;
  nextRetryMs_ = nowMs + kRetryIntervalMs;
  if (accessPoint_) return;
  accessPoint_ = true;
  driver_.startAccessPoint(settings_.deviceName(), settings_.ownPassword());
  LOG_I(kTag, "own network \"%s\" open", settings_.deviceName());
}

void WifiManager::attemptSucceeded() {
  if (attempt_ == Attempt::New) {
    settings_.setWifi(newSsid_, newPassword_);
    newPassword_[0] = '\0';
    joinResult_ = JoinResult::Joined;
  }
  attempt_ = Attempt::None;
  mode_ = WifiMode::Online;
  LOG_I(kTag, "joined \"%s\"", settings_.ssid());
  if (accessPoint_) {
    accessPoint_ = false;
    driver_.stopAccessPoint();
  }
}

void WifiManager::attemptFailed(uint32_t nowMs) {
  const bool wasNew = attempt_ == Attempt::New;
  const WifiDriver::Failure failure = driver_.failure();
  LOG_W(kTag, "cannot join \"%s\" (reason %u)", ssid(), static_cast<unsigned>(failure));
  driver_.disconnect();
  attempt_ = Attempt::None;
  if (wasNew) {
    newPassword_[0] = '\0';
    joinResult_ = failure == WifiDriver::Failure::WrongPassword ? JoinResult::WrongPassword
                  : failure == WifiDriver::Failure::NotFound    ? JoinResult::NotFound
                                                                : JoinResult::Failed;
    if (settings_.hasWifi() && !accessPoint_) {
      startAttempt(Attempt::Stored, nowMs);
      return;
    }
  }
  openAccessPoint(nowMs);
}

void WifiManager::update(uint32_t nowMs) {
  if (scanning_) {
    const WifiDriver::Scan state = driver_.scanState(networks_);
    if (state == WifiDriver::Scan::Running) return;
    scanning_ = false;
    LOG_I(kTag, "scan %s, %u networks", state == WifiDriver::Scan::Done ? "done" : "failed",
          static_cast<unsigned>(networks_.count()));
    if (attempt_ != Attempt::None) startAttempt(attempt_, nowMs);  // interrupted by the scan
    return;
  }

  const bool connected = driver_.connected();
  if (attempt_ != Attempt::None) {
    if (connected) {
      attemptSucceeded();
    } else if (nowMs - attemptStartMs_ >= kConnectTimeoutMs) {
      attemptFailed(nowMs);
    }
  } else if (mode_ == WifiMode::Online && !connected) {
    LOG_W(kTag, "connection lost");
    mode_ = WifiMode::Connecting;
    startAttempt(Attempt::Stored, nowMs);
  } else if (mode_ == WifiMode::AccessPoint && settings_.hasWifi() &&
             reached(nowMs, nextRetryMs_)) {
    // Searching changes the radio channel and would throw out whoever is connected.
    if (driver_.accessPointClients() > 0) {
      nextRetryMs_ = nowMs + kRetryIntervalMs;
    } else {
      startAttempt(Attempt::Stored, nowMs);
    }
  }
}

void WifiManager::startScan() {
  if (scanning_) return;
  // The radio cannot scan while it is joining; update() resumes the attempt.
  if (attempt_ != Attempt::None) driver_.disconnect();
  networks_.clear();
  scanning_ = driver_.startScan();
  if (scanning_) return;
  LOG_W(kTag, "scan not possible");
  if (attempt_ != Attempt::None) startAttempt(attempt_, attemptStartMs_);
}

void WifiManager::join(const char* ssid, const char* password, uint32_t nowMs) {
  snprintf(newSsid_, sizeof(newSsid_), "%s", ssid);
  snprintf(newPassword_, sizeof(newPassword_), "%s", password);
  joinResult_ = JoinResult::Pending;
  if (!accessPoint_) mode_ = WifiMode::Connecting;
  if (scanning_) {
    attempt_ = Attempt::New;  // update() starts it after the scan
  } else {
    startAttempt(Attempt::New, nowMs);
  }
}

void WifiManager::nameChanged() {
  if (!accessPoint_) return;
  driver_.stopAccessPoint();
  driver_.startAccessPoint(settings_.deviceName(), settings_.ownPassword());
}

}  // namespace lpu
