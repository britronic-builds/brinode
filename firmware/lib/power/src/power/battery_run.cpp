#include "power/battery_run.h"

#include <cstdio>
#include <cstring>

namespace lpu {

namespace {
constexpr char kKey[] = "battery_run";
// Without load the voltage of a battery recovers a little. If it is higher than that, somebody
// has charged it in the meantime.
constexpr int kRecoveryMv = 100;
constexpr BatteryRunRecord::End kEnds[] = {
    BatteryRunRecord::End::Open, BatteryRunRecord::End::Cable, BatteryRunRecord::End::Empty,
    BatteryRunRecord::End::Unused};
}  // namespace

const char* endName(BatteryRunRecord::End end) {
  switch (end) {
    case BatteryRunRecord::End::Open:
      return "open";
    case BatteryRunRecord::End::Cable:
      return "cable";
    case BatteryRunRecord::End::Empty:
      return "empty";
    case BatteryRunRecord::End::Unused:
      return "unused";
  }
  return "?";
}

void BatteryRun::onReading(const PowerReading& reading, uint32_t nowMs) {
  if (reading.source != PowerReading::Source::Battery) {
    resume(reading);
    if (active_ && stored_) store(BatteryRunRecord::End::Cable, nowMs);
    active_ = false;
    return;
  }
  if (reading.millivolts <= 0) return;
  if (!active_) begin(reading, nowMs);
  record_.endMv = reading.millivolts;
  record_.endLevel = reading.level;
  if (nowMs - storedMs_ >= kStoreIntervalMs) store(BatteryRunRecord::End::Open, nowMs);
}

void BatteryRun::begin(const PowerReading& reading, uint32_t nowMs) {
  active_ = true;
  startMs_ = storedMs_ = nowMs;
  stored_ = resume(reading);
  if (stored_) return;
  minutesBefore_ = 0;
  record_ = BatteryRunRecord();
  record_.startMv = reading.millivolts;
  record_.startLevel = reading.level;
}

// Only once after the start: whether the device has switched itself off unused and still runs on
// the same charge. If not, that run is over.
bool BatteryRun::resume(const PowerReading& reading) {
  if (checked_) return false;
  checked_ = true;
  if (!load(record_) || record_.end != BatteryRunRecord::End::Unused) return false;
  if (reading.source == PowerReading::Source::Battery &&
      reading.millivolts <= record_.endMv + kRecoveryMv) {
    minutesBefore_ = record_.minutes;
    return true;
  }
  write(BatteryRunRecord::End::Cable);
  return false;
}

void BatteryRun::finishUnused(uint32_t nowMs) {
  if (active_ && stored_) store(BatteryRunRecord::End::Unused, nowMs);
}

void BatteryRun::finishEmpty(uint32_t nowMs) {
  if (active_ && stored_) store(BatteryRunRecord::End::Empty, nowMs);
}

unsigned BatteryRun::minutes(uint32_t nowMs) const {
  return active_ ? minutesBefore_ + (nowMs - startMs_) / 60000 : 0;
}

void BatteryRun::store(BatteryRunRecord::End end, uint32_t nowMs) {
  record_.minutes = minutes(nowMs);
  write(end);
  storedMs_ = nowMs;
  stored_ = true;
}

void BatteryRun::write(BatteryRunRecord::End end) {
  record_.end = end;
  char text[64];
  snprintf(text, sizeof(text), "%u %d %d %d %d %s", record_.minutes, record_.startMv,
           record_.startLevel, record_.endMv, record_.endLevel, endName(end));
  store_.putString(kKey, text);
}

bool BatteryRun::load(BatteryRunRecord& record) const {
  char text[64];
  if (!store_.getString(kKey, text, sizeof(text))) return false;
  BatteryRunRecord read;
  char end[8] = "";
  if (sscanf(text, "%u %d %d %d %d %7s", &read.minutes, &read.startMv, &read.startLevel,
             &read.endMv, &read.endLevel, end) != 6) {
    return false;
  }
  for (const BatteryRunRecord::End candidate : kEnds) {
    if (strcmp(end, endName(candidate)) != 0) continue;
    read.end = candidate;
    record = read;
    return true;
  }
  return false;
}

}  // namespace lpu
