// Screen with the stored programs: tapping one starts it, tapping the running one stops it. The
// programs are shown as pictures, for children who cannot read.
#include <cstring>

#include "ui/device_view.h"
#include "ui/touch_input.h"
#include "ui/ui.h"
#include "ui/widgets.h"

namespace lpu {
namespace ui {

namespace {

constexpr uint32_t kCardColor = 0xFFFFFF;
constexpr uint32_t kRefusedShownMs = 4000;
constexpr int kPictureWidth = 32;

struct Look {
  const char* icon;
  uint32_t color;
};

// Colors as on the tablet.
Look lookOf(const StepPicture& picture) {
  using Kind = StepPicture::Kind;
  switch (picture.kind) {
    case Kind::Forwards:
      return {kStepForwards, kGreen};
    case Kind::Backwards:
      return {kStepBackwards, kOrange};
    case Kind::MotorStop:
      return {kStepStop, kRed};
    case Kind::Wait:
      return {kStepWait, kMutedColor};
    case Kind::LightOn:
      return {kStepLight, 0xF2A900};
    case Kind::LightOff:
      return {kStepLight, kLight};
    case Kind::Blink:
      return {kStepBlink, 0xF2A900};
    case Kind::Color:
      // White would not be visible on the card, and "off" is no color.
      if (picture.color == Color::White || picture.color == Color::Off) {
        return {kStepColor, picture.color == Color::Off ? kTextColor : kLight};
      }
      return {kStepColor, displayColor(picture.color)};
    case Kind::Sound:
      return {kStepSound, kBlue};
    case Kind::Repeat:
      return {kStepRepeat, kBlue};
    case Kind::Scene:
      switch (picture.scene) {
        case Scene::Board:
          return {kStepBoard, kGreen};
        case Scene::Alight:
          return {kStepAlight, kOrange};
        case Scene::Load:
          return {kStepLoad, kGreen};
        case Scene::Unload:
          return {kStepUnload, kOrange};
        case Scene::None:
          break;
      }
      break;
    case Kind::Other:
      break;
  }
  return {kStepOther, kMutedColor};
}

// 1 to 6 for "p1" to "p6", the places on the tablet; otherwise 0.
int placeOf(const char* id) {
  const bool isPlace = id[0] == 'p' && id[1] >= '1' && id[1] < '1' + kDiceCount && !id[2];
  return isPlace ? id[1] - '0' : 0;
}

// The places first, then the others by name.
bool comesBefore(const char* a, const char* b) {
  const int placeA = placeOf(a);
  const int placeB = placeOf(b);
  if (placeA != 0 && placeB != 0) return placeA < placeB;
  if (placeA != 0 || placeB != 0) return placeA != 0;
  return strcmp(a, b) < 0;
}

void addPicture(lv_obj_t* row, int cell, const Look& look) {
  lv_obj_t* label = addLabel(row, look.icon, &lpu_icons_24);
  lv_obj_set_style_text_color(label, lv_color_hex(look.color), 0);
  const int middle = 58 + cell * kPictureWidth + kPictureWidth / 2;
  lv_obj_align(label, LV_ALIGN_CENTER, middle - programRow(0).w / 2, 0);
}

}  // namespace

void Ui::buildPrograms(lv_obj_t* root) {
  addHeader(root, nullptr);
  programTitle_ = addLabel(root, "", &lpu_font_20);
  lv_obj_set_style_text_align(programTitle_, LV_TEXT_ALIGN_CENTER, 0);
  if (registry_) {
    lv_obj_t* byHand = addButton(root, kByHandButton, kBlue);
    lv_obj_center(addLabel(byHand, kIconRemote, &lpu_icons_40));
    lv_obj_add_event_cb(byHand, onByHand, LV_EVENT_CLICKED, this);
  }
  lv_obj_t* stop = addButton(root, kEmergencyButton, kRed);
  lv_obj_center(addLabel(stop, kIconStopHand, &lpu_icons_40));
  lv_obj_add_event_cb(stop, onEmergencyStop, LV_EVENT_PRESSED, this);
  programList_ = addScrollArea(root, kDeviceArea);
  startRefused_ = false;
  fillProgramList();
  showProgramHint(false);
}

void Ui::fillProgramList() {
  lv_obj_clean(programList_);
  programsRevision_ = programs_->programsRevision();
  programRowCount_ = 0;
  for (size_t slot = 0; slot < programs_->programSlots(); ++slot) {
    const char* id = programs_->programId(slot);
    if (!id || programRowCount_ == kMaxProgramRows) continue;
    size_t at = programRowCount_++;
    for (; at > 0 && comesBefore(id, programs_->programId(programRows_[at - 1].slot)); --at) {
      programRows_[at] = programRows_[at - 1];
    }
    programRows_[at].slot = slot;
  }
  for (size_t i = 0; i < programRowCount_; ++i)
    addProgramRow(static_cast<int>(i), programRows_[i].slot);
  if (programRowCount_ == 0) {
    lv_obj_t* label = addLabel(programList_, text(Text::NoPrograms), &lpu_font_20);
    lv_obj_set_style_text_color(label, lv_color_hex(kMutedColor), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label);
    return;
  }
  // Room below the last row, so that it does not end at the edge of the display.
  const Rect end = programRow(static_cast<int>(programRowCount_));
  addShape(programList_, Rect{0, end.y, 1, 1}, kBackground);
  showRunningProgram();
}

void Ui::addProgramRow(int index, size_t slot) {
  const ProgramPreview& preview = programs_->programPreview(slot);
  lv_obj_t* row = addButton(programList_, programRow(index), kCardColor);
  lv_obj_set_style_text_color(row, lv_color_hex(kTextColor), 0);
  const int place = placeOf(programs_->programId(slot));
  lv_obj_t* dice = addLabel(row, place ? kIconDice[place - 1] : kIconUnknown, &lpu_icons_40);
  lv_obj_align(dice, LV_ALIGN_CENTER, 32 - programRow(0).w / 2, 0);

  int cell = 0;
  for (; cell < preview.count; ++cell) addPicture(row, cell, lookOf(preview.pictures[cell]));
  if (preview.more) addPicture(row, cell++, {kStepMore, kMutedColor});
  if (preview.repeats > 1) {
    const bool forever = preview.repeats == ProgramPreview::kForever;
    addPicture(row, cell, {forever ? kStepForever : kStepRepeat, kBlue});
  }
  programRows_[index].button = row;
  programRows_[index].sign = addLabel(row, "", &lpu_icons_40);
  setValue(row, index);
  lv_obj_add_event_cb(row, onProgram, LV_EVENT_CLICKED, this);
}

// Frame and sign of every row; does nothing to those that look right already.
void Ui::showRunningProgram() {
  const char* running = programs_->runningProgram();
  for (size_t i = 0; i < programRowCount_; ++i) {
    const char* id = programs_->programId(programRows_[i].slot);
    const bool runs = running && id && strcmp(running, id) == 0;
    const char* sign = runs ? LV_SYMBOL_STOP : LV_SYMBOL_PLAY;
    lv_obj_t* label = programRows_[i].sign;
    if (strcmp(lv_label_get_text(label), sign) == 0) continue;
    lv_label_set_text(label, sign);
    lv_obj_set_style_text_color(label, lv_color_hex(runs ? kRed : kGreen), 0);
    lv_obj_align(label, LV_ALIGN_CENTER, programRow(0).w / 2 - 28, 0);
    lv_obj_t* button = programRows_[i].button;
    lv_obj_set_style_border_width(button, runs ? 5 : 2, 0);
    lv_obj_set_style_border_color(button, lv_color_hex(runs ? kGreen : kLight), 0);
  }
}

// Instead of the title: why nothing moves.
void Ui::showProgramHint(bool shown) {
  bool trainThere = false;
  for (size_t i = 0; registry_ && registry_->at(i); ++i) {
    const Device& device = *registry_->at(i);
    trainThere = trainThere || (device.connected() && device.has(CapabilityType::Motor));
  }
  const Text wanted = !shown ? Text::Programs : trainThere ? Text::WrongTrain : Text::SwitchOnTrain;
  if (strcmp(lv_label_get_text(programTitle_), text(wanted)) == 0) return;
  lv_label_set_text(programTitle_, text(wanted));
  // Two lines for the reason: beside the buttons there is little room.
  place(programTitle_, shown ? Rect{50, 6, 130, 50} : Rect{50, 18, 130, 24});
  lv_obj_set_style_text_color(programTitle_, lv_color_hex(shown ? kRed : kTextColor), 0);
}

void Ui::tickPrograms(uint32_t nowMs) {
  if (programs_->programsRevision() != programsRevision_) {
    if (isTouched()) return;  // the rows are out of date, do not use them
    fillProgramList();
  }
  showRunningProgram();
  if (startRefused_ && refusedMs_ == 0) refusedMs_ = nowMs ? nowMs : 1;
  if (startRefused_ && nowMs - refusedMs_ >= kRefusedShownMs) startRefused_ = false;
  showProgramHint(startRefused_ || (programs_->runningProgram() && programs_->programFailed()));
}

void Ui::onProgram(lv_event_t* event) {
  Ui& ui = self(event);
  // Changed under the finger: this row may stand for another program now.
  if (ui.programs_->programsRevision() != ui.programsRevision_) return;
  const char* id = ui.programs_->programId(ui.programRows_[getValue<size_t>(event)].slot);
  if (!id) return;
  const char* running = ui.programs_->runningProgram();
  if (running && strcmp(running, id) == 0) {
    ui.startRefused_ = false;
    ui.engine_->stopAll();
    return;
  }
  // Two programs do not mix: a motor that this one does not use would go on for ever.
  if (running) ui.engine_->stopAll();
  ui.startRefused_ = ui.programs_->startProgram(id) != ProgramShelf::StartResult::Started;
  ui.refusedMs_ = 0;
}

}  // namespace ui
}  // namespace lpu
