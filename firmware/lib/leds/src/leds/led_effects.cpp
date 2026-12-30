#include "leds/led_effects.h"

namespace lpu {

namespace {

constexpr int kFull = 255;

// Mixed for light, not for a display: green and blue lamps look brighter than red ones.
Pixel pixelOf(Color color) {
  switch (color) {
    case Color::Red:
      return {255, 0, 0};
    case Color::Orange:
      return {255, 70, 0};
    case Color::Yellow:
      return {255, 150, 0};
    case Color::Green:
      return {0, 255, 0};
    case Color::Cyan:
      return {0, 200, 120};
    case Color::LightBlue:
      return {40, 120, 255};
    case Color::Blue:
      return {0, 0, 255};
    case Color::Purple:
      return {150, 0, 255};
    case Color::Pink:
      return {255, 40, 120};
    case Color::White:
      return {200, 170, 130};
    case Color::Black:
    case Color::Off:
      break;
  }
  return {};
}

// `level`: 0 to kFull.
Pixel dimmed(const Pixel& pixel, int level) {
  const auto scale = [level](uint8_t value) {
    return static_cast<uint8_t>(value * level / kFull * kLedLimit / kFull);
  };
  return {scale(pixel.red), scale(pixel.green), scale(pixel.blue)};
}

// Once around the color wheel: 0 to 767.
Pixel wheel(uint32_t position) {
  const auto part = static_cast<uint8_t>(position % 256);
  const auto rest = static_cast<uint8_t>(255 - part);
  switch (position / 256 % 3) {
    case 0:
      return {rest, part, 0};
    case 1:
      return {0, rest, part};
    default:
      return {part, 0, rest};
  }
}

// Dark for a moment only: from a tenth to full brightness and back.
int pulseLevel(uint32_t elapsedMs) {
  constexpr int kHalf = kLedPulseMs / 2;
  constexpr int kLowest = kFull / 10;
  const int phase = static_cast<int>((elapsedMs + kHalf) % kLedPulseMs);  // begins bright
  const int rising = phase < kHalf ? phase : 2 * kHalf - phase;
  // Squared, because the eye sees small differences in the dark.
  const int eased = rising * rising / kHalf;
  return kLowest + (kFull - kLowest) * eased / kHalf;
}

// The same on both sides, from one end to the other with a fading tail.
int chaseLevel(size_t index, uint32_t elapsedMs) {
  constexpr size_t kSide = kLedCount / 2;
  constexpr int kTail[] = {kFull, kFull / 3, kFull / 10};
  const size_t place = index < kSide ? index : kLedCount - 1 - index;
  const size_t head = elapsedMs / kLedChaseStepMs % kSide;
  const size_t behind = (head + kSide - place) % kSide;
  return behind < 3 ? kTail[behind] : 0;
}

}  // namespace

void renderLeds(LightEffect effect, Color color, uint32_t elapsedMs, LedFrame& frame) {
  const Pixel pixel = pixelOf(color);
  for (size_t i = 0; i < kLedCount; ++i) {
    switch (effect) {
      case LightEffect::Steady:
        frame[i] = dimmed(pixel, kFull);
        break;
      case LightEffect::Blink:
        frame[i] = dimmed(pixel, elapsedMs / kLedBlinkMs % 2 == 0 ? kFull : 0);
        break;
      case LightEffect::Pulse:
        frame[i] = dimmed(pixel, pulseLevel(elapsedMs));
        break;
      case LightEffect::Chase:
        frame[i] = dimmed(pixel, chaseLevel(i, elapsedMs));
        break;
      case LightEffect::Rainbow:
        frame[i] = dimmed(
            wheel(768 * i / kLedCount + 768 * (elapsedMs % kLedRainbowMs) / kLedRainbowMs), kFull);
        break;
    }
  }
}

}  // namespace lpu
