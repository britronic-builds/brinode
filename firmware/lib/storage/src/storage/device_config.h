// What this device remembers about other devices: which ones belong to it, their names and
// pictures, what a remote control operates, what a train sounds like, and the greatest speed of
// every motor.
//
// Plain data and its text form, one line per entry. An entry that cannot be read is left out
// and the others stay.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/locomotive.h"
#include "storage/key_value_store.h"

namespace lpu {

constexpr size_t kStoredIdSize = 24;     // Device::kIdSize
constexpr size_t kRoleSize = 12;         // "remote1"
constexpr size_t kDisplayNameSize = 32;  // UTF-8, including the terminator, as all sizes here

enum class DeviceKind : uint8_t { Hub, Remote };

// Pictures to choose from. The numbers are stored: add new ones at the end.
enum class DeviceSymbol : uint8_t { Train, Remote, Car, Truck, Ship, Plane, Rocket, Robot };
constexpr int kDeviceSymbolCount = 8;

constexpr int kMinMotorLimit = 10;  // percent
constexpr int kMaxMotorLimit = 100;

// What one side of a remote control operates.
struct SideTarget {
  enum class Mode : uint8_t {
    Automatic,  // not chosen yet: the next motor or light that nobody uses
    None,
    Device,
  };
  Mode mode = Mode::Automatic;
  char device[kStoredIdSize] = "";
};

// Percent for the speeds of a program and of the web page: slow, medium, fast.
struct SpeedTable {
  static constexpr int kCount = 3;
  uint8_t percent[kCount] = {30, 60, 90};

  bool operator==(const SpeedTable& other) const {
    return percent[0] == other.percent[0] && percent[1] == other.percent[1] &&
           percent[2] == other.percent[2];
  }
};

struct PairedDevice {
  char id[kStoredIdSize] = "";  // contains the Bluetooth address: "lego-001122334400"
  DeviceKind kind = DeviceKind::Hub;
  char role[kRoleSize] = "";  // for programs (docs/program-format.md): "train1", "remote1"
  char name[kDisplayNameSize] = "";
  DeviceSymbol symbol = DeviceSymbol::Train;

  // Hubs only.
  SpeedTable speeds;
  Locomotive locomotive = Locomotive::Diesel;

  // Remote controls only.
  static constexpr int kSides = 2;  // A, B
  SideTarget sides[kSides];
  uint8_t stepPercent = 10;
  bool greenStops = true;  // the green button is the emergency stop
};

struct MotorLimit {
  char motor[kStoredIdSize] = "";
  uint8_t percent = kMaxMotorLimit;
};

class DeviceConfig {
 public:
  static constexpr size_t kMaxDevices = 8;
  static constexpr size_t kMaxLimits = 16;
  static constexpr size_t kTextSize = 2560;  // the longest possible text fits, see the tests

  size_t count() const { return count_; }
  PairedDevice& at(size_t index) { return devices_[index]; }
  const PairedDevice& at(size_t index) const { return devices_[index]; }
  PairedDevice* find(const char* id);
  const PairedDevice* find(const char* id) const;

  // With the next free role and the picture of its kind. nullptr if there is no room, or if
  // the ID is not valid. Returns the entry if the device is known already.
  PairedDevice* add(const char* id, DeviceKind kind, const char* name);
  // Together with everything that refers to it or to a device plugged into it.
  bool remove(const char* id);

  int motorLimit(const char* motor) const;  // kMaxMotorLimit unless set
  bool setMotorLimit(const char* motor, int percent);

  // False if `text` has another format; then nothing is known. Otherwise true, and `damaged`
  // is the number of lines that were left out.
  bool parse(const char* text, size_t& damaged);
  // Length without terminator.
  size_t format(char* out, size_t outSize) const;

 private:
  bool parseLine(const char* line);

  PairedDevice devices_[kMaxDevices];
  size_t count_ = 0;
  MotorLimit limits_[kMaxLimits];
  size_t limitCount_ = 0;
};

// Copies as much of a name as fits, without control characters or half a UTF-8 letter.
void copyDisplayName(char (&out)[kDisplayNameSize], const char* name);

// Whether `device` is `owner` or plugged into it: "lego-…00-p1" belongs to "lego-…00".
bool belongsTo(const char* device, const char* owner);

}  // namespace lpu
