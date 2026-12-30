// The lamps built into the M5Stack as a device: colors and effects. App loop only.
//
// The lamps hang on the 5 V supply, which costs battery even while they are dark. So it is on only
// as long as something shines (docs/decisions.md E60).
#pragma once

#include <cstdint>

#include "devices/device_registry.h"
#include "leds/led_strip.h"

namespace lpu {

class LedBar : public Device, private RgbCapability, private LightShowCapability {
 public:
  static constexpr char kId[] = "leds";
  static constexpr uint32_t kFrameMs = 40;
  // A lamp that has missed a frame shows the right color again after this time.
  static constexpr uint32_t kRepeatMs = 1000;
  static constexpr uint32_t kPowerUpMs = 20;  // from the supply to the first frame

  LedBar(DeviceRegistry& registry, LedStrip& strip);

  // Puts the lamps into the registry. Without lamps nobody is offered any.
  bool begin();

  // Dark while something else needs the device to itself (update, self-test). Afterwards they
  // shine as before.
  void setEnabled(bool enabled) { enabled_ = enabled; }

  // For a self-test, also while not enabled.
  void startTest(LightEffect effect, Color color);
  void endTest() { testing_ = false; }
  uint32_t frames() const { return frames_; }      // written since the start
  uint32_t failures() const { return failures_; }  // supply or output did not work

  // Device
  void update(uint32_t nowMs) override;

 private:
  struct Show {
    LightEffect effect = LightEffect::Steady;
    Color color = Color::Off;
    uint32_t startMs = 0;
    uint32_t frozenMs = 0;
    bool frozen = false;

    bool dark() const {
      return effect != LightEffect::Rainbow && (color == Color::Off || color == Color::Black);
    }
    bool moves() const { return effect != LightEffect::Steady && !frozen; }
  };

  // RgbCapability
  void setColor(Color color) override { show(LightEffect::Steady, color); }
  // LightShowCapability
  void show(LightEffect effect, Color color) override;
  void freeze() override;

  Show showOf(LightEffect effect, Color color) const;
  void wait(uint32_t nowMs, uint32_t durationMs) {
    waitSinceMs_ = nowMs;
    waitMs_ = durationMs;
  }
  bool due(uint32_t nowMs) const { return nowMs - waitSinceMs_ >= waitMs_; }
  void switchOff(uint32_t nowMs);
  bool write(const LedFrame& frame, uint32_t nowMs);

  DeviceRegistry& registry_;
  LedStrip& strip_;
  bool enabled_ = true;
  bool testing_ = false;
  bool powered_ = false;
  bool dirty_ = true;  // something else is to be shown
  uint32_t nowMs_ = 0;
  uint32_t waitSinceMs_ = 0;
  uint32_t waitMs_ = 0;
  uint32_t frames_ = 0;
  uint32_t failures_ = 0;
  Show show_;
  Show test_;
  const Show* shown_ = nullptr;  // nullptr: dark
};

}  // namespace lpu
