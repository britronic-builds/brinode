// Decides from battery, power supply and touches how bright the display is, when to warn and
// when the device has to switch itself off. Plain logic: whoever owns it reads the power chip
// and carries out what it says. App loop only.
#pragma once

#include <cstdint>

namespace lpu {

struct PowerReading {
  enum class Source : uint8_t {
    Unknown,  // the board cannot tell; treated like External
    External,
    Battery,
  };
  Source source = Source::Unknown;
  int millivolts = 0;    // of the battery, 0 or negative if unknown
  int level = -1;        // 0..100, -1 if unknown
  int milliamperes = 0;  // negative while the battery supplies the board
};

enum class DisplayState : uint8_t { Bright, Dim, Off };
const char* displayStateName(DisplayState state);

enum class BatteryState : uint8_t {
  Ok,
  Low,    // time to charge
  Empty,  // the device has to switch itself off now
};

class PowerManager {
 public:
  // Without a touch, on battery only.
  static constexpr uint32_t kDimMs = 30000;
  static constexpr uint32_t kOffMs = 60000;

  // Of a lithium battery under load. The power chip of the Core2 cuts everything off at
  // 3000 mV; motors should have been stopped and settings stored long before.
  static constexpr int kLowMv = 3500;
  static constexpr int kLowEndsMv = 3600;  // so that the warning does not flicker
  static constexpr int kEmptyMv = 3300;
  // Radio and backlight make the voltage dip for a moment, so several readings in a row count.
  static constexpr int kConfirmations = 4;

  // On battery only: after this long without use the device should switch itself off. Longer
  // while a tablet has the page open, since somebody may be building a program there.
  static constexpr uint32_t kUnusedMs = 15 * 60 * 1000;
  static constexpr uint32_t kUnusedConnectedMs = 60 * 60 * 1000;

  enum class Need : uint8_t {
    Normal,
    Visible,  // may become dim but not dark, e.g. with a stop button on it
    Bright,
  };

  void onReading(const PowerReading& reading, uint32_t nowMs);
  // Somebody is at the display.
  void onActivity(uint32_t nowMs) { lastActivityMs_ = lastUseMs_ = nowMs; }
  // Something is going on that needs no display, e.g. a train is running.
  void onUse(uint32_t nowMs) { lastUseMs_ = nowMs; }
  bool unused(uint32_t nowMs, bool tabletConnected) const;

  // What the touch panel says, every time it is read. Returns whether the user interface may
  // know of a finger: the touch that wakes a dark display must not press what nobody could see.
  bool onTouch(bool touched, uint32_t nowMs);

  void update(uint32_t nowMs, Need need);

  DisplayState display() const { return display_; }
  BatteryState battery() const { return battery_; }
  bool onBattery() const { return source_ == PowerReading::Source::Battery; }

  // For the self-test: this state until release(), or until a touch if `untilTouch`.
  void force(DisplayState state, bool untilTouch);
  void release() { forced_ = false; }

 private:
  void judge(int millivolts, uint32_t nowMs);

  PowerReading::Source source_ = PowerReading::Source::Unknown;
  BatteryState battery_ = BatteryState::Ok;
  int lowCount_ = 0;
  int emptyCount_ = 0;

  DisplayState display_ = DisplayState::Bright;
  uint32_t lastActivityMs_ = 0;
  uint32_t lastUseMs_ = 0;
  bool touched_ = false;
  bool swallow_ = false;  // the present touch only wakes the display
  bool forced_ = false;
  bool untilTouch_ = false;
};

}  // namespace lpu
