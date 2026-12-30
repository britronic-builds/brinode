// Decides whether a freshly installed firmware is kept.
//
// The bootloader starts a new firmware on probation: unless it confirms itself, the next
// restart brings back the previous one. The firmware confirms itself once it runs and is
// reachable again, because otherwise no further update over the air would be possible.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/network.h"
#include "storage/key_value_store.h"

namespace lpu {

class UpdateGuard {
 public:
  static constexpr uint32_t kTimeoutMs = 120000;
  // Time the firmware has to run in the network before it is trusted.
  static constexpr uint32_t kSettleMs = 10000;

  enum class Action : uint8_t { None, Confirm, Rollback };
  enum class Outcome : uint8_t { None, OnProbation, Confirmed, RolledBack };

  explicit UpdateGuard(KeyValueStore& store) : store_(store) {}

  // Before the restart into the new firmware: remembers its partition and whether it was
  // sent over the own access point. Then that is enough to confirm it; otherwise the
  // known network must be reached.
  void expect(const char* partition, bool viaAccessPoint);

  // At start. `onProbation`: the bootloader waits for a confirmation.
  void begin(const char* runningPartition, bool onProbation, uint32_t nowMs);

  // Once per tick. Returns Confirm or Rollback at most once.
  Action update(uint32_t nowMs, WifiMode mode);

  Outcome outcome() const { return outcome_; }  // of the last update

 private:
  KeyValueStore& store_;
  Outcome outcome_ = Outcome::None;
  bool viaAccessPoint_ = false;
  bool reachable_ = false;
  uint32_t startMs_ = 0;
  uint32_t reachableSinceMs_ = 0;
};

const char* outcomeName(UpdateGuard::Outcome outcome);  // as in GET /api/info

}  // namespace lpu
