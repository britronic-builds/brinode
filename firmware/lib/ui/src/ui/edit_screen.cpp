// Screen to edit a remembered device: name, picture, top speed of its motors, what a remote
// control operates, and forgetting it.
#include <cstdio>
#include <cstring>

#include "ui/touch_input.h"
#include "ui/ui.h"
#include "ui/widgets.h"

namespace lpu {
namespace ui {

namespace {

constexpr int kLimitStep = 10;
constexpr int kSteps[] = {5, 10, 20, 25};  // of the remote control, percent

bool canBeOperated(const Device& device) {
  return device.has(CapabilityType::Motor) || device.has(CapabilityType::Light);
}

// Wide button with one line of text; long names are shortened.
lv_obj_t* addWideButton(lv_obj_t* parent, const Rect& rect, uint32_t color) {
  lv_obj_t* button = addTextButton(parent, rect, color, "");
  lv_obj_t* label = lv_obj_get_child(button, 0);
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_size(label, rect.w - 16, 24);
  return button;
}

void setButtonText(lv_obj_t* button, const char* value) {
  lv_label_set_text(lv_obj_get_child(button, 0), value);
}

}  // namespace

void Ui::buildDeviceEdit(lv_obj_t* root) {
  const PairedDevice& paired = *pairings_->config().find(deviceId_);
  addHeader(root, text(paired.kind == DeviceKind::Remote ? Text::Remote : Text::Train),
            Screen::Devices);
  editArea_ = addScrollArea(root, kDeviceArea);
  forgetAsked_ = false;
  limitCount_ = 0;
  editStep_ = nullptr;

  editName_ = addWideButton(editArea_, kEditName, kBlue);
  setValue(editName_, Screen::DeviceLabel);
  lv_obj_add_event_cb(editName_, onNavigate, LV_EVENT_CLICKED, this);
  for (int i = 0; i < kDeviceSymbolCount; ++i) {
    editSymbols_[i] = addButton(editArea_, editSymbol(i), kMutedColor);
    lv_obj_center(
        addLabel(editSymbols_[i], symbolIcon(static_cast<DeviceSymbol>(i)), &lpu_icons_40));
    setValue(editSymbols_[i], i);
    lv_obj_add_event_cb(editSymbols_[i], onSymbol, LV_EVENT_CLICKED, this);
  }

  int section = 0;
  if (paired.kind == DeviceKind::Remote) {
    section = addRemoteSettings();
  } else if (const Device* hub = shownDevice()) {
    section = addHubSettings(*hub);
  }
  editForget_ = addWideButton(editArea_, editWide(section), kRed);
  lv_obj_add_event_cb(editForget_, onForget, LV_EVENT_CLICKED, this);
  // Room below the last button, so that it does not end at the edge of the display.
  addShape(editArea_, Rect{0, static_cast<int16_t>(editContent(section) + 67), 1, 1}, kBackground);
  updateDeviceEdit();
}

void Ui::addEditTitle(int section, const char* title, const char* detail) {
  lv_obj_t* label = lv_label_create(editArea_);
  lv_label_set_text_fmt(label, "%s %s", title, detail);
  lv_obj_set_pos(label, kMargin, editContent(section) - kSectionTitleHeight + 1);
}

// Also if one motor was moved to another socket.
bool Ui::motorsChanged(const Device& hub) const {
  size_t count = 0;
  for (size_t i = 0; const Device* port = registry_->at(i); ++i) {
    if (port->parent() != &hub || !port->has(CapabilityType::Motor) || count >= kMaxPanels)
      continue;
    if (count >= limitCount_ || strcmp(limits_[count].motor, port->id()) != 0) return true;
    ++count;
  }
  return count != limitCount_;
}

// Both return the number of sections.
int Ui::addHubSettings(const Device& hub) {
  for (size_t i = 0; const Device* port = registry_->at(i); ++i) {
    if (port->parent() != &hub || !port->has(CapabilityType::Motor) || limitCount_ >= kMaxPanels) {
      continue;
    }
    const int section = static_cast<int>(limitCount_);
    LimitPanel& panel = limits_[limitCount_++];
    snprintf(panel.motor, sizeof(panel.motor), "%s", port->id());
    char motor[24];
    snprintf(motor, sizeof(motor), "%s %s", text(Text::Motor), port->name());
    addEditTitle(section, text(Text::MaxSpeed), motor);
    for (int plus = 0; plus < 2; ++plus) {
      lv_obj_t* button =
          addTextButton(editArea_, editStepper(section, plus), kBlue, plus ? "+" : "-");
      setValue(button, section * 2 + plus);
      lv_obj_add_event_cb(button, onLimit, LV_EVENT_CLICKED, this);
    }
    panel.value = addLabel(editArea_, "", &lpu_font_20);
    lv_obj_set_style_text_align(panel.value, LV_TEXT_ALIGN_CENTER, 0);
    place(panel.value, Rect{112, static_cast<int16_t>(editContent(section) + 18), 96, 24});
  }
  return static_cast<int>(limitCount_);
}

int Ui::addRemoteSettings() {
  for (int side = 0; side < PairedDevice::kSides; ++side) {
    addEditTitle(side, text(Text::Side), side ? "B" : "A");
    editSides_[side] = addWideButton(editArea_, editWide(side), kBlue);
    setValue(editSides_[side], side);
    lv_obj_add_event_cb(editSides_[side], onSide, LV_EVENT_CLICKED, this);
  }
  constexpr int kSection = PairedDevice::kSides;
  addEditTitle(kSection, text(Text::StepSize), "");
  lv_obj_t* title = addLabel(editArea_, text(Text::GreenButton), &lpu_font_14);
  lv_obj_set_pos(title, editHalf(kSection, 1).x, editContent(kSection) - kSectionTitleHeight + 1);
  editStep_ = addWideButton(editArea_, editHalf(kSection, 0), kBlue);
  lv_obj_add_event_cb(editStep_, onStep, LV_EVENT_CLICKED, this);
  editGreen_ = addWideButton(editArea_, editHalf(kSection, 1), kGreen);
  lv_obj_add_event_cb(editGreen_, onGreenButton, LV_EVENT_CLICKED, this);
  return kSection + 1;
}

// The hub may be off since the last restart: then only its name is known.
void Ui::formatTarget(const SideTarget& target, char* out, size_t outSize) const {
  if (target.mode != SideTarget::Mode::Device) {
    snprintf(out, outSize, "%s", text(Text::NoTarget));
    return;
  }
  const Device* device = registry_->find(target.device);
  if (!device) {
    const DeviceConfig& config = pairings_->config();
    const char* name = "";
    for (size_t i = 0; i < config.count(); ++i) {
      if (belongsTo(target.device, config.at(i).id)) name = config.at(i).name;
    }
    snprintf(out, outSize, "%s", name);
    return;
  }
  const char* kind = text(device->has(CapabilityType::Motor) ? Text::Motor : Text::Light);
  if (const Device* hub = device->parent()) {
    // The name comes last, because it may be cut off.
    snprintf(out, outSize, "%s %s, %s", kind, device->name(), nameOf(*hub));
  } else {
    snprintf(out, outSize, "%s", device->name());
  }
}

// Tapping goes through everything that can be operated, then to nothing.
const char* Ui::nextTarget(const SideTarget& target) const {
  bool passed = target.mode != SideTarget::Mode::Device || !registry_->find(target.device);
  for (size_t i = 0; const Device* device = registry_->at(i); ++i) {
    if (passed && canBeOperated(*device)) return device->id();
    if (strcmp(device->id(), target.device) == 0) passed = true;
  }
  return "";
}

void Ui::updateDeviceEdit() {
  const PairedDevice* paired = pairings_->config().find(deviceId_);
  if (!editArea_ || !paired) return;
  char line[80];
  snprintf(line, sizeof(line), "%s  " LV_SYMBOL_EDIT, paired->name);
  setButtonText(editName_, line);
  for (int i = 0; i < kDeviceSymbolCount; ++i) {
    const bool chosen = static_cast<int>(paired->symbol) == i;
    lv_obj_set_style_bg_color(editSymbols_[i], lv_color_hex(chosen ? kGreen : kMutedColor), 0);
  }
  for (size_t i = 0; i < limitCount_; ++i) {
    lv_label_set_text_fmt(limits_[i].value, "%d %%",
                          pairings_->config().motorLimit(limits_[i].motor));
  }
  setButtonText(editForget_, text(forgetAsked_ ? Text::ReallyForget : Text::Forget));
  if (!editStep_) return;
  for (int side = 0; side < PairedDevice::kSides; ++side) {
    formatTarget(paired->sides[side], editSideTexts_[side], sizeof(editSideTexts_[side]));
    setButtonText(editSides_[side], editSideTexts_[side]);
  }
  snprintf(line, sizeof(line), "%u %%", static_cast<unsigned>(paired->stepPercent));
  setButtonText(editStep_, line);
  setButtonText(editGreen_, text(paired->greenStops ? Text::EmergencyStop : Text::SwitchedOff));
  lv_obj_set_style_bg_color(editGreen_, lv_color_hex(paired->greenStops ? kGreen : kMutedColor), 0);
}

void Ui::tickDeviceEdit() {
  const PairedDevice* paired = pairings_->config().find(deviceId_);
  if (!paired) return show(Screen::Devices);
  const Device* hub = shownDevice();
  // Its motors are only known once it is connected.
  // Not under a finger: drawing the screen again would swallow the tap.
  if (paired->kind == DeviceKind::Hub && hub && !isTouched() && motorsChanged(*hub)) {
    return show(Screen::DeviceEdit);
  }
  if (paired->kind != DeviceKind::Remote) return;
  // A device that is connected meanwhile may have been assigned.
  for (int side = 0; side < PairedDevice::kSides; ++side) {
    char now[sizeof(editSideTexts_[side])];
    formatTarget(paired->sides[side], now, sizeof(now));
    if (strcmp(now, editSideTexts_[side]) != 0) return updateDeviceEdit();
  }
}

void Ui::onSymbol(lv_event_t* event) {
  Ui& ui = self(event);
  ui.pairings_->setSymbol(ui.deviceId_, getValue<DeviceSymbol>(event));
  ui.updateDeviceEdit();
}

void Ui::onLimit(lv_event_t* event) {
  Ui& ui = self(event);
  const size_t value = getValue<size_t>(event);
  if (value / 2 >= ui.limitCount_) return;
  const char* motor = ui.limits_[value / 2].motor;
  const int limit = ui.pairings_->config().motorLimit(motor);
  ui.pairings_->setMotorLimit(motor, limit + (value % 2 ? kLimitStep : -kLimitStep));
  ui.updateDeviceEdit();
}

void Ui::onSide(lv_event_t* event) {
  Ui& ui = self(event);
  const PairedDevice* paired = ui.pairings_->config().find(ui.deviceId_);
  if (!paired) return;
  const int side = getValue<int>(event);
  ui.pairings_->setTarget(ui.deviceId_, side, ui.nextTarget(paired->sides[side]));
  ui.updateDeviceEdit();
}

void Ui::onStep(lv_event_t* event) {
  Ui& ui = self(event);
  const PairedDevice* paired = ui.pairings_->config().find(ui.deviceId_);
  if (!paired) return;
  int next = kSteps[0];
  for (int step : kSteps) {
    if (next == kSteps[0] && step > paired->stepPercent) next = step;
  }
  ui.pairings_->setStep(ui.deviceId_, next);
  ui.updateDeviceEdit();
}

void Ui::onGreenButton(lv_event_t* event) {
  Ui& ui = self(event);
  const PairedDevice* paired = ui.pairings_->config().find(ui.deviceId_);
  if (paired) ui.pairings_->setGreenStops(ui.deviceId_, !paired->greenStops);
  ui.updateDeviceEdit();
}

// The first tap only asks.
void Ui::onForget(lv_event_t* event) {
  Ui& ui = self(event);
  if (!ui.forgetAsked_) {
    ui.forgetAsked_ = true;
    return ui.updateDeviceEdit();
  }
  ui.pairings_->forget(ui.deviceId_, *ui.discovery_);
  ui.show(Screen::Devices);
}

}  // namespace ui
}  // namespace lpu
