// How loud this device is, as parents choose it. Implemented by whatever makes the sounds; here so
// that the settings do not depend on it. App loop only.
#pragma once

namespace lpu {

class VolumeControl {
 public:
  static constexpr int kLoudest = 2;  // 0 = off, 1 = quiet, 2 = loud

  virtual ~VolumeControl() = default;
  virtual int volume() const = 0;
  virtual void setVolume(int volume) = 0;  // stored, takes effect at once
};

}  // namespace lpu
