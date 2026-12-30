#include "leds/led_bar.h"

#include "core/log.h"

namespace lpu {

namespace {
constexpr char kTag[] = "leds";
}

LedBar::LedBar(DeviceRegistry& registry, LedStrip& strip)
    : Device(kId, "leds", "light"), registry_(registry), strip_(strip) {
  addCapability(static_cast<RgbCapability&>(*this));
  addCapability(static_cast<LightShowCapability&>(*this));
}

bool LedBar::begin() {
  if (!strip_.begin()) return false;
  strip_.setPower(false);
  return registry_.add(*this);
}

LedBar::Show LedBar::showOf(LightEffect effect, Color color) const {
  Show show;
  show.effect = effect;
  show.color = color;
  show.startMs = nowMs_;
  return show;
}

void LedBar::show(LightEffect effect, Color color) {
  show_ = showOf(effect, color);
  dirty_ = true;
}

void LedBar::freeze() {
  if (!show_.moves()) return;
  if (show_.effect == LightEffect::Rainbow) {
    show_.frozenMs = nowMs_ - show_.startMs;
    show_.frozen = true;
  } else {
    show_.effect = LightEffect::Steady;  // not in a dark moment
  }
  dirty_ = true;
}

void LedBar::startTest(LightEffect effect, Color color) {
  test_ = showOf(effect, color);
  testing_ = true;
  dirty_ = true;
}

bool LedBar::write(const LedFrame& frame, uint32_t nowMs) {
  if (!strip_.write(frame)) {
    ++failures_;
    return false;  // again in the next tick
  }
  ++frames_;
  wait(nowMs, kFrameMs);
  return true;
}

// Dark first: the lamps would keep their color until the voltage is gone.
void LedBar::switchOff(uint32_t nowMs) {
  if (!powered_) return;
  if (shown_) {
    const LedFrame dark = {};
    if (write(dark, nowMs)) shown_ = nullptr;
    return;
  }
  if (!due(nowMs)) return;
  if (strip_.setPower(false)) {
    powered_ = false;
  } else {
    ++failures_;
    wait(nowMs, kRepeatMs);
  }
}

void LedBar::update(uint32_t nowMs) {
  nowMs_ = nowMs;
  const Show* wanted = testing_ ? &test_ : enabled_ ? &show_ : nullptr;
  if (!wanted || wanted->dark()) return switchOff(nowMs);

  if (!powered_) {
    if (!due(nowMs)) return;
    if (!strip_.setPower(true)) {
      if (failures_++ == 0) LOG_W(kTag, "no supply for the lamps");
      wait(nowMs, kRepeatMs);
      return;
    }
    powered_ = true;
    dirty_ = false;
    shown_ = wanted;
    wait(nowMs, kPowerUpMs);
    return;
  }
  const bool changed = dirty_ || shown_ != wanted;
  if (!changed && !due(nowMs)) return;

  LedFrame frame;
  const uint32_t elapsed = wanted->frozen ? wanted->frozenMs : nowMs - wanted->startMs;
  renderLeds(wanted->effect, wanted->color, elapsed, frame);
  if (!write(frame, nowMs)) return;
  dirty_ = false;
  shown_ = wanted;
  if (!wanted->moves()) wait(nowMs, kRepeatMs);
}

}  // namespace lpu
