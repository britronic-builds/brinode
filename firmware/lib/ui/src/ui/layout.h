// Sizes and positions on the 320 x 240 display. Touch targets are at least 60 px.
#pragma once

#include "selftest/self_test.h"

namespace lpu {
namespace ui {

using selftest::Rect;

constexpr int kScreenWidth = 320;
constexpr int kScreenHeight = 240;
constexpr int kMinTouchSize = 60;
constexpr int kMargin = 8;

// Home screen: three tiles side by side.
constexpr int kTileCount = 3;
constexpr Rect tileRect(int index) {
  return Rect{static_cast<int16_t>(kMargin + index * (96 + kMargin)), 56, 96, 136};
}

// Home screen with the child lock on: two tiles. The lock itself is at the edge.
constexpr Rect lockedTileRect(int index) {
  return Rect{static_cast<int16_t>(index ? 164 : kMargin), 52, 148, 120};
}
constexpr Rect kLockButton = {128, 180, 64, 60};

// Back button of all other screens, top left.
constexpr Rect kBackButton = {0, 0, 64, 60};

// Settings: two by two buttons.
constexpr Rect settingsRect(int index) {
  return Rect{static_cast<int16_t>(index % 2 ? 164 : kMargin),
              static_cast<int16_t>(index / 2 ? 156 : 76), 148, 64};
}

// Two buttons side by side at the bottom.
constexpr Rect bottomButton(int index) {
  return Rect{static_cast<int16_t>(index ? 164 : kMargin), 168, 148, 64};
}

// Second button in the header, top right.
constexpr Rect kHeaderButton = {216, 0, 104, 60};

// Emergency stop on all test screens, top right.
constexpr Rect kEmergencyButton = {248, 0, 72, 60};
// Beside it on the screen with the programs: to driving by hand.
constexpr Rect kByHandButton = {180, 0, 64, 60};

// On top of all screens while the battery is low: in the corner, below the buttons.
constexpr Rect kLowBattery = {290, 224, 28, 16};
constexpr Rect kEmptyBattery = {88, 72, 144, 72};

// Everything below the header of the device screens; scrolls if there is more.
constexpr Rect kDeviceArea = {0, 60, kScreenWidth, kScreenHeight - 60};

// Hub test, relative to the start of a section. The first section is a motor; it leaves a
// few pixels free, in which the title of the next one shows that there is more.
constexpr int kSectionTitleHeight = 20;
constexpr Rect motorButton(int index) {
  return Rect{static_cast<int16_t>(kMargin + index * (96 + kMargin)), kSectionTitleHeight, 96, 72};
}
constexpr int kMotorSectionHeight = 164;
constexpr Rect motorSlider(int top) { return Rect{28, static_cast<int16_t>(top), 204, 60}; }
constexpr Rect ledButton(int index) {
  return Rect{static_cast<int16_t>(kMargin + index % 3 * (96 + kMargin)),
              static_cast<int16_t>(kSectionTitleHeight + index / 3 * (kMinTouchSize + kMargin)), 96,
              kMinTouchSize};
}

// Position of the first section on the screen, for the self-test.
constexpr Rect onDeviceArea(const Rect& rect) {
  return Rect{rect.x, static_cast<int16_t>(rect.y + kDeviceArea.y), rect.w, rect.h};
}

// Remote control, relative to the area below the header: three buttons on each side, the
// green one in the middle. Order of enum RemoteKey.
constexpr Rect remoteKeyRect(int key) {
  return key == 0 ? Rect{140, 4, 40, 40}
                  : Rect{static_cast<int16_t>(key <= 3 ? 4 : 264),
                         static_cast<int16_t>(4 + (key - 1) % 3 * 58), 52, 54};
}
constexpr Rect remoteColorRect(int index) {
  return Rect{static_cast<int16_t>(66 + index % 3 * 64), static_cast<int16_t>(50 + index / 3 * 64),
              kMinTouchSize, kMinTouchSize};
}

// List of connected devices: open it, and edit it. `top` is where the row starts.
constexpr Rect deviceRowButton(int index, int top) {
  return index == 0 ? Rect{kMargin, static_cast<int16_t>(top), 236, kMinTouchSize}
                    : Rect{250, static_cast<int16_t>(top), 62, kMinTouchSize};
}

// List of the stored programs, relative to the area below the header.
constexpr int kProgramRowStep = kMinTouchSize + 4 + kMargin;
constexpr Rect programRow(int index) {
  return Rect{kMargin, static_cast<int16_t>(4 + index * kProgramRowStep),
              kScreenWidth - 2 * kMargin, kMinTouchSize + 4};
}

// Editing a device, relative to the area below the header: name, eight pictures in two rows,
// then sections with a title, whose number depends on the device.
constexpr Rect kEditName = {kMargin, 4, kScreenWidth - 2 * kMargin, kMinTouchSize};
constexpr Rect editSymbol(int index) {
  return Rect{static_cast<int16_t>(kMargin + index % 4 * 78),
              static_cast<int16_t>(72 + index / 4 * (kMinTouchSize + kMargin)), 70, kMinTouchSize};
}
constexpr int kEditSections = 208;
constexpr int kEditSectionHeight = kSectionTitleHeight + kMinTouchSize + kMargin;
constexpr int editContent(int section) {
  return kEditSections + section * kEditSectionHeight + kSectionTitleHeight;
}
constexpr Rect editWide(int section) {
  return Rect{kMargin, static_cast<int16_t>(editContent(section)), kScreenWidth - 2 * kMargin,
              kMinTouchSize};
}
constexpr Rect editHalf(int section, int index) {
  return Rect{static_cast<int16_t>(index ? 164 : kMargin),
              static_cast<int16_t>(editContent(section)), 148, kMinTouchSize};
}
// Minus and plus with the value in between.
constexpr Rect editStepper(int section, int index) {
  return Rect{static_cast<int16_t>(index ? 216 : kMargin),
              static_cast<int16_t>(editContent(section)), 96, kMinTouchSize};
}

// Self-test: touch targets in the four corners.
constexpr int kCornerCount = 4;
constexpr Rect cornerRect(int index) {
  return Rect{static_cast<int16_t>(index % 2 ? kScreenWidth - kMinTouchSize : 0),
              static_cast<int16_t>(index / 2 ? kScreenHeight - kMinTouchSize : 0), kMinTouchSize,
              kMinTouchSize};
}

// Targets of the measurement of the touch quality: where the buttons of the screens are.
constexpr Rect kTapTargets[] = {
    tileRect(0),       cornerRect(1),   bottomButton(0), tileRect(2), cornerRect(2),
    {160, 90, 96, 60}, bottomButton(1), cornerRect(0),   tileRect(1), cornerRect(3),
};
constexpr int kTapTargetCount = sizeof(kTapTargets) / sizeof(kTapTargets[0]);

}  // namespace ui
}  // namespace lpu
