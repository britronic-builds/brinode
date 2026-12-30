// Screens for Wi-Fi, device name and running updates.
#include <cstdio>
#include <cstring>

#include "ui/texts.h"
#include "ui/ui.h"
#include "ui/widgets.h"

namespace lpu {
namespace ui {

namespace {

constexpr uint32_t kRefreshMs = 500;
constexpr uint32_t kResultMs = 5000;
constexpr Rect kListArea = {0, 60, kScreenWidth, kScreenHeight - 60};
constexpr int kRowHeight = kMinTouchSize;
constexpr size_t kMinWifiPassword = 8;  // WPA2

const char* joinError(JoinResult result) {
  switch (result) {
    case JoinResult::WrongPassword:
      return text(Text::WrongPassword);
    case JoinResult::NotFound:
      return text(Text::NetworkNotFound);
    case JoinResult::Failed:
      return text(Text::JoinFailed);
    case JoinResult::None:
    case JoinResult::Pending:
    case JoinResult::Joined:
      break;
  }
  return nullptr;
}

}  // namespace

void Ui::buildNetwork(lv_obj_t* root) {
  addHeader(root, text(Text::Wifi), Screen::Settings);
  // Scrolls if a wide name takes a second line: the passwords must stay readable.
  lv_obj_t* area = addScrollArea(root, Rect{kMargin, 62, kScreenWidth - 2 * kMargin, 100});
  networkLabel_ = addLabel(area, "", &lpu_font_14);
  lv_obj_set_width(networkLabel_, LV_PCT(100));
  updateNetworkLabel(network_->status());

  lv_obj_t* name = addTextButton(root, bottomButton(0), kBlue, text(Text::ChangeName));
  setValue(name, Screen::DeviceName);
  lv_obj_add_event_cb(name, onNavigate, LV_EVENT_CLICKED, this);
  lv_obj_t* choose = addTextButton(root, bottomButton(1), kGreen, text(Text::ChooseNetwork));
  setValue(choose, Screen::WifiList);
  lv_obj_add_event_cb(choose, onNavigate, LV_EVENT_CLICKED, this);
}

void Ui::updateNetworkLabel(const NetworkStatus& status) {
  char lines[320] = "";
  size_t used = 0;
  auto add = [&](const char* format, auto... values) {
    if (used >= sizeof(lines)) return;
    const int length = snprintf(lines + used, sizeof(lines) - used, format, values...);
    if (length > 0) used += static_cast<size_t>(length);
  };
  const char* error = joinError(status.join);
  if (error) add(LV_SYMBOL_WARNING " %s\n", error);
  if (status.join == JoinResult::Pending || status.mode == WifiMode::Connecting) {
    add("%s %s\n", text(Text::Connecting), status.ssid);
  } else if (status.mode == WifiMode::Online) {
    add(LV_SYMBOL_WIFI " %s (%d dBm)\n%s\n", status.ssid, status.rssi, status.ip);
  }
  if (status.mode == WifiMode::AccessPoint) {
    add("%s: %s\n%s: %s\n", text(Text::Wifi), status.name, text(Text::Password),
        status.ownPassword);
    add("http://%s/diag\n", status.ip);
  } else {
    add("%s.local/diag\n", status.name);
  }
  add("%s: %s / %s", text(Text::UpdateAccess), kUpdateUser, status.updatePassword);
  // Setting the same text again would redraw the screen for nothing.
  if (strcmp(lines, lv_label_get_text(networkLabel_)) != 0) lv_label_set_text(networkLabel_, lines);
}

void Ui::buildWifiList(lv_obj_t* root) {
  addHeader(root, text(Text::ChooseNetwork), Screen::Network);
  wifiList_ = addScrollArea(root, kListArea);
  network_->startScan();
  listScanning_ = true;
  fillWifiList(true);
}

void Ui::fillWifiList(bool scanning) {
  lv_obj_clean(wifiList_);
  const WifiNetworkList& networks = network_->networks();
  if (scanning || networks.count() == 0) {
    lv_obj_center(
        addLabel(wifiList_, text(scanning ? Text::Searching : Text::NothingFound), &lpu_font_20));
    return;
  }
  for (size_t i = 0; i < networks.count(); ++i) {
    const WifiNetwork& network = networks.at(i);
    const Rect rect = {kMargin, static_cast<int16_t>(i * (kRowHeight + 4)),
                       kScreenWidth - 2 * kMargin, kRowHeight};
    lv_obj_t* row = addButton(wifiList_, rect, kBlue);
    lv_obj_t* name = addLabel(row, network.ssid, &lpu_font_20);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(name, 190, lv_font_get_line_height(&lpu_font_20));
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_t* details = lv_label_create(row);
    lv_obj_set_style_text_font(details, &lpu_font_14, 0);
    if (network.secured) {
      lv_label_set_text_fmt(details, "%d dBm", network.rssi);
    } else {
      lv_label_set_text_fmt(details, "%s\n%d dBm", text(Text::OpenNetwork), network.rssi);
    }
    lv_obj_align(details, LV_ALIGN_RIGHT_MID, -10, 0);
    setValue(row, i);
    lv_obj_add_event_cb(row, onSelectNetwork, LV_EVENT_CLICKED, this);
  }
}

void Ui::onSelectNetwork(lv_event_t* event) {
  Ui& ui = self(event);
  const size_t index = getValue<size_t>(event);
  const WifiNetworkList& networks = ui.network_->networks();
  if (index >= networks.count()) return;
  const WifiNetwork& network = networks.at(index);
  snprintf(ui.selectedSsid_, sizeof(ui.selectedSsid_), "%s", network.ssid);
  if (network.secured) {
    ui.show(Screen::WifiPassword);
  } else {
    ui.network_->join(ui.selectedSsid_, "");
    ui.show(Screen::Network);
  }
}

// Password of the selected network, the name of this device or of a LEGO device.
void Ui::buildTextInput(lv_obj_t* root) {
  const bool isPassword = screen_ == Screen::WifiPassword;
  const bool isLabel = screen_ == Screen::DeviceLabel;
  addHeader(root, nullptr,
            isPassword ? Screen::WifiList
            : isLabel  ? Screen::DeviceEdit
                       : Screen::Network);
  textArea_ = lv_textarea_create(root);
  lv_textarea_set_one_line(textArea_, true);
  lv_obj_set_style_text_font(textArea_, &lpu_font_20, 0);
  lv_obj_set_pos(textArea_, 70, 4);
  lv_obj_set_width(textArea_, kScreenWidth - 70 - kMargin);
  lv_textarea_set_max_length(textArea_, (isPassword ? kWifiPasswordSize
                                         : isLabel  ? kDisplayNameSize
                                                    : kDeviceNameSize) -
                                            1);
  if (isLabel) {
    lv_textarea_set_text(textArea_, pairings_->config().find(deviceId_)->name);
  } else {
    lv_textarea_set_text(textArea_, isPassword ? "" : network_->status().name);
  }
  if (isPassword) lv_textarea_set_placeholder_text(textArea_, text(Text::Password));
  lv_obj_add_event_cb(textArea_, onTextReady, LV_EVENT_READY, this);
  lv_obj_add_event_cb(textArea_, onTextCancelled, LV_EVENT_CANCEL, this);

  lv_obj_t* keyboard = lv_keyboard_create(root);
  lv_obj_set_size(keyboard, kScreenWidth, kScreenHeight - 76);  // LVGL puts it at the bottom
  lv_obj_set_style_text_font(keyboard, &lpu_font_20, 0);
  lv_keyboard_set_textarea(keyboard, textArea_);

  textHint_ = addLabel(root, isPassword ? selectedSsid_ : text(Text::ChangeName), &lpu_font_14);
  lv_obj_set_style_text_color(textHint_, lv_color_hex(kMutedColor), 0);
  lv_label_set_long_mode(textHint_, LV_LABEL_LONG_MODE_DOTS);
  place(textHint_, Rect{74, 54, kScreenWidth - 74 - kMargin, 18});
}

void Ui::onTextReady(lv_event_t* event) { self(event).acceptText(); }

void Ui::onTextCancelled(lv_event_t* event) {
  Ui& ui = self(event);
  ui.show(ui.screen_ == Screen::DeviceLabel ? Screen::DeviceEdit : Screen::Network);
}

void Ui::acceptText() {
  const char* value = lv_textarea_get_text(textArea_);
  if (screen_ == Screen::DeviceLabel) {
    pairings_->rename(deviceId_, value);  // an empty name changes nothing
    return show(Screen::DeviceEdit);
  }
  Text problem = Text::Count;
  if (screen_ == Screen::WifiPassword) {
    if (strlen(value) < kMinWifiPassword) {
      problem = Text::ShortPassword;
    } else {
      network_->join(selectedSsid_, value);
    }
  } else if (!network_->setDeviceName(value)) {
    problem = Text::InvalidName;
  }
  if (problem == Text::Count) {
    show(Screen::Network);
  } else {
    lv_label_set_text(textHint_, text(problem));
    lv_obj_set_style_text_color(textHint_, lv_color_hex(kRed), 0);
  }
}

void Ui::tickNetwork(uint32_t nowMs) {
  if (updateFailed_ && static_cast<int32_t>(nowMs - updateHideMs_) >= 0) {
    updateFailed_ = false;
    lv_obj_delete(updateOverlay_);
    updateOverlay_ = nullptr;
    if (!emptyBattery_) lv_indev_enable(nullptr, true);
  }
  if (!network_ || static_cast<int32_t>(nowMs - nextNetworkMs_) < 0) return;
  nextNetworkMs_ = nowMs + kRefreshMs;
  const NetworkStatus status = network_->status();
  if (status.mode != wifiMode_) {
    wifiMode_ = status.mode;
    updateStatusLabel();
  }
  if (networkLabel_) updateNetworkLabel(status);
  if (wifiList_ && listScanning_ && !status.scanning) {
    listScanning_ = false;
    fillWifiList(false);
  }
}

void Ui::showUpdateProgress(int percent) {
  if (!updateOverlay_) {
    updateOverlay_ = addOverlay();
    updateLabel_ = addLabel(updateOverlay_, "", &lpu_font_20);
    lv_obj_align(updateLabel_, LV_ALIGN_CENTER, 0, -30);
    updateBar_ = lv_bar_create(updateOverlay_);
    lv_obj_set_size(updateBar_, 240, 20);
    lv_obj_align(updateBar_, LV_ALIGN_CENTER, 0, 14);
  }
  updateFailed_ = false;
  lv_label_set_text_fmt(updateLabel_, "%s %d %%", text(Text::Updating), percent);
  lv_obj_set_hidden(updateBar_, false);
  lv_bar_set_value(updateBar_, percent, LV_ANIM_OFF);
}

void Ui::showUpdateResult(bool success, uint32_t nowMs) {
  if (!updateOverlay_) showUpdateProgress(100);
  lv_label_set_text(updateLabel_, text(success ? Text::Restarting : Text::UpdateFailed));
  lv_obj_set_hidden(updateBar_, true);
  updateFailed_ = !success;
  updateHideMs_ = nowMs + kResultMs;
}

}  // namespace ui
}  // namespace lpu
