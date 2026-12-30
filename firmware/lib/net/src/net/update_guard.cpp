#include "net/update_guard.h"

#include <cstdio>
#include <cstring>

namespace lpu {

namespace {
constexpr char kKey[] = "update";  // "<partition>/sta" or "<partition>/ap"
}

void UpdateGuard::expect(const char* partition, bool viaAccessPoint) {
  char value[24];
  snprintf(value, sizeof(value), "%s/%s", partition, viaAccessPoint ? "ap" : "sta");
  store_.putString(kKey, value);
}

void UpdateGuard::begin(const char* runningPartition, bool onProbation, uint32_t nowMs) {
  startMs_ = nowMs;
  char value[24] = "";
  const bool expected = store_.getString(kKey, value, sizeof(value));
  char* separator = strchr(value, '/');
  if (separator) {
    *separator = '\0';
    viaAccessPoint_ = strcmp(separator + 1, "ap") == 0;
  }
  if (onProbation) {
    // The entry stays until the confirmation: if this firmware fails, the previous one
    // finds it and knows that it was brought back.
    outcome_ = Outcome::OnProbation;
  } else if (expected) {
    store_.remove(kKey);
    outcome_ = strcmp(value, runningPartition) == 0 ? Outcome::Confirmed : Outcome::RolledBack;
  }
}

UpdateGuard::Action UpdateGuard::update(uint32_t nowMs, WifiMode mode) {
  if (outcome_ != Outcome::OnProbation) return Action::None;
  const bool reachable =
      mode == WifiMode::Online || (viaAccessPoint_ && mode == WifiMode::AccessPoint);
  if (reachable && !reachable_) reachableSinceMs_ = nowMs;
  reachable_ = reachable;
  if (reachable && nowMs - reachableSinceMs_ >= kSettleMs) {
    outcome_ = Outcome::Confirmed;
    store_.remove(kKey);
    return Action::Confirm;
  }
  if (nowMs - startMs_ >= kTimeoutMs) {
    outcome_ = Outcome::RolledBack;
    return Action::Rollback;
  }
  return Action::None;
}

const char* outcomeName(UpdateGuard::Outcome outcome) {
  switch (outcome) {
    case UpdateGuard::Outcome::None:
      return "none";
    case UpdateGuard::Outcome::OnProbation:
      return "onProbation";
    case UpdateGuard::Outcome::Confirmed:
      return "confirmed";
    case UpdateGuard::Outcome::RolledBack:
      return "rolledBack";
  }
  return "?";
}

}  // namespace lpu
