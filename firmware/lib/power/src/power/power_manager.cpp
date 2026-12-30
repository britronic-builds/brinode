#include "power/power_manager.h"

namespace lpu {

namespace {
// Anything else is a failed reading or a board without its battery.
constexpr int kPlausibleMinMv = 2500;
constexpr int kPlausibleMaxMv = 4600;
}  // namespace

const char* displayStateName(DisplayState state) {
  switch (state) {
    case DisplayState::Bright:
      return "bright";
    case DisplayState::Dim:
      return "dim";
    case DisplayState::Off:
      return "off";
  }
  return "?";
}

void PowerManager::onReading(const PowerReading& reading, uint32_t nowMs) {
  const bool plausible =
      reading.millivolts >= kPlausibleMinMv && reading.millivolts <= kPlausibleMaxMv;
  // A power chip that does not answer looks like a missing cable, with 0 mV.
  if (reading.source == PowerReading::Source::Battery && !plausible) return;

  const bool wasOnBattery = onBattery();
  source_ = reading.source;
  // Light up as an answer to the cable, and start counting from there.
  if (onBattery() != wasOnBattery) onActivity(nowMs);
  if (onBattery()) {
    judge(reading.millivolts, nowMs);
  } else {
    battery_ = BatteryState::Ok;
    lowCount_ = emptyCount_ = 0;
  }
}

void PowerManager::judge(int millivolts, uint32_t nowMs) {
  if (battery_ == BatteryState::Empty) return;  // only a cable helps
  emptyCount_ = millivolts <= kEmptyMv ? emptyCount_ + 1 : 0;
  if (emptyCount_ >= kConfirmations) {
    battery_ = BatteryState::Empty;
    onActivity(nowMs);
    return;
  }
  if (battery_ == BatteryState::Ok) {
    lowCount_ = millivolts <= kLowMv ? lowCount_ + 1 : 0;
    if (lowCount_ < kConfirmations) return;
    battery_ = BatteryState::Low;
    onActivity(nowMs);  // somebody should see the warning
  } else if (millivolts >= kLowEndsMv) {
    battery_ = BatteryState::Ok;
    lowCount_ = 0;
  }
}

bool PowerManager::onTouch(bool touched, uint32_t nowMs) {
  if (!touched) {
    touched_ = swallow_ = false;
    return true;
  }
  if (!touched_) {
    touched_ = true;
    swallow_ = display_ == DisplayState::Off;
    if (forced_ && untilTouch_) forced_ = false;
  }
  onActivity(nowMs);
  return !swallow_;
}

void PowerManager::update(uint32_t nowMs, Need need) {
  if (!onBattery() || need == Need::Bright) onUse(nowMs);
  if (forced_) return;
  if (!onBattery() || need == Need::Bright) {
    onActivity(nowMs);
    display_ = DisplayState::Bright;
    return;
  }
  // A touch may be newer than `nowMs`.
  const int32_t sinceMs = static_cast<int32_t>(nowMs - lastActivityMs_);
  const uint32_t idleMs = sinceMs > 0 ? static_cast<uint32_t>(sinceMs) : 0;
  if (idleMs >= kOffMs && need == Need::Normal) {
    display_ = DisplayState::Off;
  } else {
    display_ = idleMs >= kDimMs ? DisplayState::Dim : DisplayState::Bright;
  }
}

bool PowerManager::unused(uint32_t nowMs, bool tabletConnected) const {
  if (!onBattery()) return false;
  // A touch may be newer than `nowMs`.
  const int32_t sinceMs = static_cast<int32_t>(nowMs - lastUseMs_);
  return sinceMs >= static_cast<int32_t>(tabletConnected ? kUnusedConnectedMs : kUnusedMs);
}

void PowerManager::force(DisplayState state, bool untilTouch) {
  forced_ = true;
  untilTouch_ = untilTouch;
  display_ = state;
}

}  // namespace lpu
