// How long the device ran on its battery the last time, and why that ended. Survives the
// switching off, so nobody has to watch a clock.
#pragma once

#include <cstddef>
#include <cstdint>

#include "power/power_manager.h"
#include "storage/key_value_store.h"

namespace lpu {

struct BatteryRunRecord {
  enum class End : uint8_t {
    Open,    // still running, or switched off by hand
    Cable,   // plugged in
    Empty,   // the device has switched itself off
    Unused,  // the same because nobody used it; goes on when it is switched on again
  };
  unsigned minutes = 0;
  int startMv = 0;
  int startLevel = 0;
  int endMv = 0;
  int endLevel = 0;
  End end = End::Open;
};
const char* endName(BatteryRunRecord::End end);  // "open", "cable", "empty", "unused"

class BatteryRun {
 public:
  // Rarely, because flash memory wears out. Shorter runs are not recorded and leave the record
  // of the one before in place.
  static constexpr uint32_t kStoreIntervalMs = 5 * 60 * 1000;

  explicit BatteryRun(KeyValueStore& store) : store_(store) {}

  void onReading(const PowerReading& reading, uint32_t nowMs);
  // Just before the device switches itself off.
  void finishEmpty(uint32_t nowMs);
  void finishUnused(uint32_t nowMs);

  // False if none was recorded yet.
  bool load(BatteryRunRecord& record) const;
  // Of the present run, with its parts before the device was unused; 0 while there is none.
  unsigned minutes(uint32_t nowMs) const;

 private:
  void begin(const PowerReading& reading, uint32_t nowMs);
  bool resume(const PowerReading& reading);
  void store(BatteryRunRecord::End end, uint32_t nowMs);
  void write(BatteryRunRecord::End end);

  KeyValueStore& store_;
  BatteryRunRecord record_;
  bool active_ = false;
  bool stored_ = false;   // this run is in the store
  bool checked_ = false;  // whether a run from before the start goes on
  unsigned minutesBefore_ = 0;
  uint32_t startMs_ = 0;
  uint32_t storedMs_ = 0;
};

}  // namespace lpu
