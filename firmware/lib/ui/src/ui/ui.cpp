#include "ui/ui.h"

#include <cstdio>

#include "core/log.h"
#include "ui/layout.h"
#include "ui/texts.h"
#include "ui/widgets.h"

namespace lpu {
namespace ui {

namespace {

constexpr char kTag[] = "ui";

struct Tile {
  Ui::Screen screen;
  Text title;
  const char* icon;
  uint32_t color;
};

constexpr Tile kTiles[kTileCount] = {
    {Ui::Screen::Devices, Text::Devices, LV_SYMBOL_BLUETOOTH, kBlue},
    {Ui::Screen::Programs, Text::Programs, LV_SYMBOL_PLAY, kGreen},
    {Ui::Screen::Settings, Text::Settings, LV_SYMBOL_SETTINGS, kOrange},
};

void forwardLvglLog(lv_log_level_t level, const char* message) {
  // LVGL ends its messages with a line break.
  int length = 0;
  while (message[length] && message[length] != '\n') ++length;
  if (level >= LV_LOG_LEVEL_ERROR) {
    LOG_E("lvgl", "%.*s", length, message);
  } else {
    LOG_W("lvgl", "%.*s", length, message);
  }
}

void addQuestion(lv_obj_t* parent, Text question) {
  lv_obj_t* label = addLabel(parent, text(question), &lpu_font_20);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 44);
}

}  // namespace

Ui& Ui::self(lv_event_t* event) { return *static_cast<Ui*>(lv_event_get_user_data(event)); }

void Ui::begin(const DeviceInfo& info, bool hasTouch) {
  info_ = info;
  hasTouch_ = hasTouch;
  lv_log_register_print_cb(forwardLvglLog);
  lv_display_add_event_cb(lv_display_get_default(), onDrawn, LV_EVENT_REFR_READY, this);
  screen_ = Screen::None;
  show(Screen::Home);
}

void Ui::show(Screen screen) {
  lv_obj_t* old = screen_ == Screen::None ? nullptr : lv_screen_active();
  // Without the buttons nobody could stop a train any more.
  // Beside the programs there is an emergency stop, and a program that still runs goes on.
  const bool goesOn = byHand_ && screen == Screen::Programs && programs_->runningProgram();
  if (screen_ == Screen::HubTest && screen != Screen::HubTest && !goesOn) stopShownMotors();
  if (screen_ == Screen::Search && screen != Screen::Search) discovery_->stopScan();
  statusLabel_ = nullptr;
  lockBar_ = nullptr;
  lockHeld_ = false;
  testContent_ = nullptr;
  networkLabel_ = nullptr;
  wifiList_ = nullptr;
  textArea_ = nullptr;
  deviceList_ = nullptr;
  searchHint_ = nullptr;
  searchButton_ = nullptr;
  testArea_ = nullptr;
  stateLabel_ = nullptr;
  for (lv_obj_t*& shape : keyShapes_) shape = nullptr;
  editArea_ = nullptr;
  programList_ = nullptr;
  const bool isEdit = screen == Screen::DeviceEdit || screen == Screen::DeviceLabel;
  if (isEdit && (!pairings_ || !pairings_->config().find(deviceId_))) screen = Screen::Devices;
  const bool isTest = screen == Screen::HubTest || screen == Screen::RemoteTest;
  if (isTest && !shownDevice()) screen = byHand_ ? Screen::Programs : Screen::Devices;
  if (screen == Screen::Search && !discovery_) screen = Screen::Devices;
  // The self-test may be started from outside; everything else is behind the lock.
  const bool forChildren = screen == Screen::Programs || (byHand_ && screen == Screen::HubTest);
  if (locked_ && !forChildren && screen != Screen::SelfTest) screen = Screen::Home;
  if (screen != Screen::HubTest) byHand_ = false;
  screen_ = screen;

  lv_obj_t* root = lv_obj_create(nullptr);
  lv_obj_set_scrollable(root, false);
  lv_obj_set_style_bg_color(root, lv_color_hex(kBackground), 0);
  lv_obj_set_style_text_color(root, lv_color_hex(kTextColor), 0);
  switch (screen) {
    case Screen::Settings:
      buildSettings(root);
      break;
    case Screen::Devices:
      if (registry_) {
        buildDevices(root);
      } else {
        buildPlaceholder(root);
      }
      break;
    case Screen::Search:
      buildSearch(root);
      break;
    case Screen::HubTest:
      buildHubTest(root);
      break;
    case Screen::RemoteTest:
      buildRemoteTest(root);
      break;
    case Screen::DeviceEdit:
      buildDeviceEdit(root);
      break;
    case Screen::Programs:
      if (programs_) {
        buildPrograms(root);
      } else {
        buildPlaceholder(root);
      }
      break;
    case Screen::SelfTest:
      buildSelfTest(root);
      break;
    case Screen::Network:
      buildNetwork(root);
      break;
    case Screen::WifiList:
      buildWifiList(root);
      break;
    case Screen::WifiPassword:
    case Screen::DeviceName:
    case Screen::DeviceLabel:
      buildTextInput(root);
      break;
    case Screen::None:
    case Screen::Home:
      screen_ = Screen::Home;
      buildHome(root);
      break;
  }
  lv_screen_load(root);
  // Deferred: show() is called from events of objects on the old screen.
  if (old) lv_obj_delete_async(old);
  LOG_I(kTag, "screen %u", static_cast<unsigned>(screen_));
}

void Ui::addHeader(lv_obj_t* root, const char* title, Screen backTo) {
  lv_obj_t* back = addButton(root, kBackButton, kBackground);
  lv_obj_set_style_text_color(back, lv_color_hex(kTextColor), 0);
  lv_obj_center(addLabel(back, LV_SYMBOL_LEFT, &lpu_font_20));
  setValue(back, backTo);
  lv_obj_add_event_cb(back, onNavigate, LV_EVENT_CLICKED, this);

  if (title) lv_obj_align(addLabel(root, title, &lpu_font_20), LV_ALIGN_TOP_MID, 0, 18);
}

void Ui::buildHome(lv_obj_t* root) {
  if (locked_) return buildLockedHome(root);
  lv_obj_t* title = addLabel(root, "BriNode", &lpu_font_20);
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, kMargin, 16);

  statusLabel_ = addLabel(root, "", &lpu_font_14);
  lv_obj_align(statusLabel_, LV_ALIGN_TOP_RIGHT, -kMargin, 20);
  updateStatusLabel();

  for (int i = 0; i < kTileCount; ++i) {
    const Tile& tile = kTiles[i];
    lv_obj_t* button = addButton(root, tileRect(i), tile.color);
    lv_obj_align(addLabel(button, tile.icon, &lpu_icons_40), LV_ALIGN_CENTER, 0, -14);
    lv_obj_align(addLabel(button, text(tile.title), &lpu_font_14), LV_ALIGN_BOTTOM_MID, 0, -14);
    setValue(button, tile.screen);
    lv_obj_add_event_cb(button, onNavigate, LV_EVENT_CLICKED, this);
  }

  lv_obj_t* footer = lv_label_create(root);
  lv_label_set_text_fmt(footer, "%s  \xE2\x80\xA2  v%s  \xE2\x80\xA2  %s", info_.board,
                        info_.version, info_.commit);
  lv_obj_set_style_text_color(footer, lv_color_hex(kMutedColor), 0);
  lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -14);
}

// --- Child lock ---------------------------------------------------------------------------

// Pictures only: whoever sees this may not be able to read.
void Ui::buildLockedHome(lv_obj_t* root) {
  statusLabel_ = addLabel(root, "", &lpu_font_14);
  lv_obj_align(statusLabel_, LV_ALIGN_TOP_RIGHT, -kMargin, 16);
  updateStatusLabel();

  lv_obj_t* programs = addButton(root, lockedTileRect(0), kGreen);
  lv_obj_center(addLabel(programs, LV_SYMBOL_PLAY, &lpu_icons_40));
  setValue(programs, Screen::Programs);
  lv_obj_add_event_cb(programs, onNavigate, LV_EVENT_CLICKED, this);
  if (engine_) {
    lv_obj_t* stop = addButton(root, lockedTileRect(1), kRed);
    lv_obj_center(addLabel(stop, kIconStopHand, &lpu_icons_40));
    // Not only when the finger leaves it again.
    lv_obj_add_event_cb(stop, onEmergencyStop, LV_EVENT_PRESSED, this);
  }
  addLock(root);
}

void Ui::addLock(lv_obj_t* root) {
  lv_obj_t* button = addButton(root, kLockButton, kBackground);
  lv_obj_t* shackle = addShape(button, Rect{23, 12, 18, 24}, kBackground);
  lv_obj_set_style_border_width(shackle, 4, 0);
  lv_obj_set_style_border_color(shackle, lv_color_hex(kMutedColor), 0);
  addShape(button, Rect{18, 26, 28, 22}, kMutedColor);
  lv_obj_set_style_radius(lv_obj_get_child(button, 1), 4, 0);
  lockBar_ = addShape(root, Rect{kMargin, kScreenHeight - 5, 0, 5}, kBlue);
  lv_obj_add_event_cb(button, onLock, LV_EVENT_PRESSED, this);
  lv_obj_add_event_cb(button, onLock, LV_EVENT_RELEASED, this);
  lv_obj_add_event_cb(button, onLock, LV_EVENT_PRESS_LOST, this);
}

void Ui::onLock(lv_event_t* event) {
  Ui& ui = self(event);
  ui.lockHeld_ = lv_event_get_code(event) == LV_EVENT_PRESSED;
  ui.lockHeldMs_ = lv_tick_get();
  if (!ui.lockHeld_ && ui.lockBar_) lv_obj_set_width(ui.lockBar_, 0);
}

void Ui::tickLock() {
  if (!hasLock_) return;
  if (!locked_) {
    const bool testRuns = screen_ == Screen::SelfTest && runner_ && !runner_->finished();
    if (testRuns || updateOverlay_ || lv_display_get_inactive_time(nullptr) < kRelockMs) return;
    locked_ = true;
    LOG_I(kTag, "locked");
    // Programs and driving by hand are for children too, and a train may be moving.
    if (screen_ != Screen::Programs && !byHand_) show(Screen::Home);
    return;
  }
  if (!lockHeld_ || !lockBar_) return;
  const uint32_t heldMs = lv_tick_elaps(lockHeldMs_);
  if (heldMs < kUnlockMs) {
    lv_obj_set_width(lockBar_,
                     static_cast<int32_t>(heldMs * (kScreenWidth - 2 * kMargin) / kUnlockMs));
    return;
  }
  locked_ = false;
  LOG_I(kTag, "unlocked");
  show(Screen::Home);
}

void Ui::buildPlaceholder(lv_obj_t* root) {
  addHeader(root, text(screen_ == Screen::Devices ? Text::Devices : Text::Programs));
  lv_obj_t* label = addLabel(root, text(Text::ComingSoon), &lpu_font_20);
  lv_obj_set_style_text_color(label, lv_color_hex(kMutedColor), 0);
  lv_obj_center(label);
}

void Ui::buildSettings(lv_obj_t* root) {
  addHeader(root, text(Text::Settings));
  lv_obj_t* languageButton = addTextButton(root, settingsRect(0), kBlue, text(Text::LanguageName));
  lv_obj_add_event_cb(languageButton, onLanguage, LV_EVENT_CLICKED, this);
  if (network_) {
    lv_obj_t* wifi = addTextButton(root, settingsRect(1), kOrange, text(Text::Wifi));
    setValue(wifi, Screen::Network);
    lv_obj_add_event_cb(wifi, onNavigate, LV_EVENT_CLICKED, this);
  }
  if (runner_) {
    lv_obj_t* test = addTextButton(root, settingsRect(2), kGreen, text(Text::SelfTest));
    setValue(test, kDeviceSuite);
    lv_obj_add_event_cb(test, onStartSelfTest, LV_EVENT_CLICKED, this);
  }
  if (runner_ && runner_->suiteCount() > kLegoSuite) {
    lv_obj_t* test = addTextButton(root, settingsRect(3), kGreen, text(Text::LegoTest));
    setValue(test, kLegoSuite);
    lv_obj_add_event_cb(test, onStartSelfTest, LV_EVENT_CLICKED, this);
  }
}

void Ui::buildSelfTest(lv_obj_t* root) {
  // A plain container without own input handling: presses reach the screen itself, so
  // that touches beside a target are measured as well.
  testContent_ = lv_obj_create(root);
  lv_obj_remove_style_all(testContent_);
  place(testContent_, Rect{0, 0, kScreenWidth, kScreenHeight});
  lv_obj_set_clickable(testContent_, false);
  lv_obj_set_scrollable(testContent_, false);
  lv_obj_add_event_cb(root, onSelfTestPressed, LV_EVENT_PRESSED, this);
  resultShown_ = false;
  touchPending_ = false;
  answer_ = selftest::Answer::None;
  clear();
}

void Ui::setBattery(int level, bool charging) {
  if (level == batteryLevel_ && charging == charging_) return;
  batteryLevel_ = level;
  charging_ = charging;
  updateStatusLabel();
}

void Ui::setBatteryLow(bool low) {
  if (low == (lowBattery_ != nullptr)) return;
  if (low) {
    lowBattery_ = addBatteryPicture(lv_layer_top(), kLowBattery, kRed);
  } else {
    lv_obj_delete(lowBattery_);
    lowBattery_ = nullptr;
  }
}

void Ui::showBatteryEmpty(bool empty) {
  if (empty == (emptyBattery_ != nullptr)) return;
  if (empty) {
    emptyBattery_ = addOverlay();
    addBatteryPicture(emptyBattery_, kEmptyBattery, kRed);
    lv_obj_t* label = addLabel(emptyBattery_, text(Text::BatteryEmpty), &lpu_font_20);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 168);
  } else {
    lv_obj_delete(emptyBattery_);
    emptyBattery_ = nullptr;
    if (!updateOverlay_) lv_indev_enable(nullptr, true);
  }
}

bool Ui::keepsDisplayOn() const {
  switch (screen_) {
    case Screen::HubTest:     // stop buttons
    case Screen::RemoteTest:  // shows what is pressed on the remote control
    case Screen::Search:
      return true;
    case Screen::Programs:  // emergency stop, which a dark display would only act on at the second
                            // tap
      return programs_ && programs_->runningProgram();
    default:
      return false;
  }
}

// How many of the known LEGO devices are connected, "1/2". Then the Wi-Fi symbol while part of
// a network, "AP" for the own network, then the battery.
void Ui::updateStatusLabel() {
  if (!statusLabel_) return;
  const char* wifi = wifiMode_ == WifiMode::Online        ? LV_SYMBOL_WIFI "  "
                     : wifiMode_ == WifiMode::AccessPoint ? LV_SYMBOL_WIFI " AP  "
                                                          : "";
  char devices[24] = "";
  if (knownDevices_ > 0) {
    snprintf(devices, sizeof(devices), LV_SYMBOL_BLUETOOTH " %u/%u ",
             static_cast<unsigned>(connectedDevices_), static_cast<unsigned>(knownDevices_));
  }
  if (batteryLevel_ < 0) {
    lv_label_set_text_fmt(statusLabel_, "%s%s", devices, wifi);
    return;
  }
  static constexpr const char* kIcons[] = {LV_SYMBOL_BATTERY_EMPTY, LV_SYMBOL_BATTERY_1,
                                           LV_SYMBOL_BATTERY_2, LV_SYMBOL_BATTERY_3,
                                           LV_SYMBOL_BATTERY_FULL};
  const int index = batteryLevel_ >= 100 ? 4 : (batteryLevel_ + 12) / 25;
  lv_label_set_text_fmt(statusLabel_, "%s%s%s%d %% %s", devices, wifi,
                        charging_ ? LV_SYMBOL_CHARGE : "", batteryLevel_,
                        kIcons[index > 4 ? 4 : index]);
}

void Ui::startSelfTest(uint32_t nowMs, const selftest::RunOptions& options) {
  if (!runner_) return;
  startRequested_ = false;
  show(Screen::SelfTest);
  runner_->start(nowMs, options);
}

void Ui::tick(uint32_t nowMs) {
  if (startRequested_) startSelfTest(nowMs, startOptions_);
  if (screen_ == Screen::SelfTest && runner_ && runner_->finished() && !resultShown_) {
    resultShown_ = true;
    showSelfTestResult();
  }
  tickNetwork(nowMs);
  tickDevices(nowMs);
  if (screen_ == Screen::Programs) tickPrograms(nowMs);
  scenes_.tick(nowMs);
  tickLock();
}

void Ui::showSelfTestResult() {
  lv_obj_clean(testContent_);
  const bool passed = runner_->passed();
  lv_obj_t* title = lv_label_create(testContent_);
  lv_label_set_text_fmt(title, "%s %s", passed ? LV_SYMBOL_OK : LV_SYMBOL_CLOSE,
                        text(passed ? Text::Passed : Text::Failed));
  lv_obj_set_style_text_font(title, &lpu_font_20, 0);
  lv_obj_set_style_text_color(title, lv_color_hex(passed ? kGreen : kRed), 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 14);

  // Counters and the first failed steps; the complete report is in the log.
  char lines[256];
  int used = snprintf(lines, sizeof(lines), "PASS %u   FAIL %u   SKIP %u",
                      static_cast<unsigned>(runner_->passCount()),
                      static_cast<unsigned>(runner_->failCount()),
                      static_cast<unsigned>(runner_->skipCount()));
  int listed = 0;
  for (size_t i = 0; i < runner_->stepCount() && listed < 3; ++i) {
    if (runner_->status(i) != selftest::Status::Fail) continue;
    ++listed;
    used += snprintf(lines + used, sizeof(lines) - static_cast<size_t>(used), "\n%s: %.40s",
                     runner_->step(i).id(), runner_->step(i).detail());
  }
  lv_obj_t* details = addLabel(testContent_, lines, &lpu_font_14);
  lv_obj_set_width(details, kScreenWidth - 2 * kMargin);
  lv_label_set_long_mode(details, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_max_height(details, 100, 0);
  lv_obj_set_style_text_align(details, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(details, LV_ALIGN_TOP_MID, 0, 48);

  lv_obj_t* back = addTextButton(testContent_, bottomButton(0), kMutedColor, LV_SYMBOL_LEFT);
  setValue(back, Screen::Home);
  lv_obj_add_event_cb(back, onNavigate, LV_EVENT_CLICKED, this);
  lv_obj_t* again = addTextButton(testContent_, bottomButton(1), kGreen, text(Text::Again));
  setValue(again, runner_->options().suite);
  lv_obj_add_event_cb(again, onStartSelfTest, LV_EVENT_CLICKED, this);
}

void Ui::showTarget(const selftest::Rect& target) {
  if (!testContent_) return;
  lv_obj_clean(testContent_);
  lv_obj_t* square = lv_obj_create(testContent_);
  lv_obj_remove_style_all(square);
  place(square, target);
  lv_obj_set_style_bg_color(square, lv_color_hex(kBlue), 0);
  lv_obj_set_style_bg_opa(square, LV_OPA_COVER, 0);
  lv_obj_set_clickable(square, false);
  // Above the tiles and between the corners, so the hint never covers a target.
  lv_obj_align(addLabel(testContent_, text(Text::TouchTarget), &lpu_font_14), LV_ALIGN_TOP_MID, 0,
               20);
}

// Everything as on the screens: a button on a page that is higher than the display.
void Ui::showTapTarget(const selftest::Rect& target, int number, int total) {
  if (!testContent_) return;
  lv_obj_clean(testContent_);
  tapCount_ = 0;
  lv_obj_t* page = addScrollArea(testContent_, Rect{0, 0, kScreenWidth, kScreenHeight});
  lv_obj_set_clickable(page, false);  // presses beside the target reach the screen
  lv_obj_add_event_cb(page, onTapTarget, LV_EVENT_SCROLL_BEGIN, this);
  addShape(page, Rect{0, 2 * kScreenHeight, 1, 1}, kBackground);
  lv_obj_t* label = lv_label_create(page);
  lv_label_set_text_fmt(label, "%s  %d / %d", text(Text::TouchTarget), number, total);
  lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 20);
  lv_obj_t* button = addButton(page, target, kBlue);
  tapTarget_ = button;
  lv_obj_add_event_cb(button, onTapTarget, LV_EVENT_PRESSED, this);
  lv_obj_add_event_cb(button, onTapTarget, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(button, onTapTarget, LV_EVENT_DELETE, this);
}

void Ui::showQuestion(selftest::Question question) {
  if (!testContent_) return;
  lv_obj_clean(testContent_);
  switch (question) {
    case selftest::Question::DisplayOk: {
      constexpr uint32_t kBars[] = {0xFF0000, 0x00FF00, 0x0000FF};
      for (int i = 0; i < 3; ++i) {
        lv_obj_t* bar = lv_obj_create(testContent_);
        lv_obj_remove_style_all(bar);
        place(bar, tileRect(i));
        lv_obj_set_pos(bar, tileRect(i).x, kMargin);
        lv_obj_set_height(bar, 72);
        lv_obj_set_style_bg_color(bar, lv_color_hex(kBars[i]), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
      }
      lv_obj_t* label = addLabel(testContent_, text(Text::QuestionDisplay), &lpu_font_20);
      lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 96);
      break;
    }
    case selftest::Question::HoldTrain:
      addQuestion(testContent_, Text::HoldTrain);
      break;
    case selftest::Question::TrainMoved:
      addQuestion(testContent_, Text::QuestionMoved);
      break;
    case selftest::Question::SameColor:
      addQuestion(testContent_, Text::QuestionSameColor);
      break;
    case selftest::Question::TrainReversed:
      addQuestion(testContent_, Text::QuestionDirection);
      break;
    case selftest::Question::LightsOk:
      addQuestion(testContent_, Text::QuestionLights);
      break;
    case selftest::Question::TouchBetter:
      addQuestion(testContent_, Text::QuestionTouch);
      break;
    case selftest::Question::HeardHorn:
      addQuestion(testContent_, Text::QuestionHorn);
      break;
    case selftest::Question::HeardTrain:
      addQuestion(testContent_, Text::QuestionTrainNoise);
      break;
    case selftest::Question::SeenLeds:
      addQuestion(testContent_, Text::QuestionLeds);
      break;
    case selftest::Question::OnBattery:
      addQuestion(testContent_, Text::QuestionBattery);
      break;
  }
  lv_obj_t* no = addTextButton(testContent_, bottomButton(0), kRed, text(Text::No));
  setValue(no, selftest::Answer::No);
  lv_obj_add_event_cb(no, onAnswer, LV_EVENT_CLICKED, this);
  lv_obj_t* yes = addTextButton(testContent_, bottomButton(1), kGreen, text(Text::Yes));
  setValue(yes, selftest::Answer::Yes);
  lv_obj_add_event_cb(yes, onAnswer, LV_EVENT_CLICKED, this);
}

void Ui::clear() {
  if (!testContent_) return;
  lv_obj_clean(testContent_);
  lv_obj_center(addLabel(testContent_, text(Text::Testing), &lpu_font_20));
}

bool Ui::takeTouch(selftest::Point& point) {
  if (!touchPending_) return false;
  touchPending_ = false;
  point = touchPoint_;
  return true;
}

selftest::Answer Ui::takeAnswer() {
  const selftest::Answer answer = answer_;
  answer_ = selftest::Answer::None;
  return answer;
}

bool Ui::takeTap(selftest::TapOutcome& tap) {
  if (tapCount_ == 0) return false;
  tap = taps_[0];
  --tapCount_;
  for (size_t i = 0; i < tapCount_; ++i) taps_[i] = taps_[i + 1];
  return true;
}

void Ui::locateTap(lv_obj_t* target) {
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  lv_area_t area;
  lv_obj_get_coords(target, &area);
  const auto beyond = [](int32_t value, int32_t low, int32_t high) {
    return static_cast<int16_t>(value < low ? value - low : value > high ? value - high : 0);
  };
  tap_.beyondX = beyond(point.x, area.x1, area.x2);
  tap_.beyondY = beyond(point.y, area.y1, area.y2);
}

void Ui::addTap(selftest::TapOutcome::Kind kind) {
  tap_.kind = kind;
  if (tapCount_ < kMaxTaps) taps_[tapCount_++] = tap_;
}

void Ui::onNavigate(lv_event_t* event) { self(event).show(getValue<Screen>(event)); }

void Ui::onLanguage(lv_event_t* event) {
  setLanguage(language() == Language::German ? Language::English : Language::German);
  self(event).show(Screen::Settings);
}

// Again with all steps, whatever an earlier run left out.
void Ui::onStartSelfTest(lv_event_t* event) {
  Ui& ui = self(event);
  ui.startOptions_ = selftest::RunOptions();
  ui.startOptions_.suite = getValue<size_t>(event);
  ui.startRequested_ = true;
}

void Ui::onSelfTestPressed(lv_event_t* event) {
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  Ui& ui = self(event);
  ui.touchPoint_ = {static_cast<int16_t>(point.x), static_cast<int16_t>(point.y)};
  ui.touchPending_ = true;
  if (!ui.tapTarget_) return;
  ui.tap_ = selftest::TapOutcome();
  ui.tap_.pressMs = lv_tick_get();
  ui.locateTap(ui.tapTarget_);
  ui.addTap(selftest::TapOutcome::Kind::Beside);
}

void Ui::onTapTarget(lv_event_t* event) {
  Ui& ui = self(event);
  switch (lv_event_get_code(event)) {
    case LV_EVENT_PRESSED:
      ui.tap_ = selftest::TapOutcome();
      ui.tap_.pressMs = lv_tick_get();
      ui.locateTap(ui.tapTarget_);
      break;
    case LV_EVENT_CLICKED:
      ui.addTap(selftest::TapOutcome::Kind::Click);
      break;
    case LV_EVENT_DELETE:
      if (lv_event_get_target_obj(event) == ui.tapTarget_) ui.tapTarget_ = nullptr;
      break;
    default:
      ui.addTap(selftest::TapOutcome::Kind::Scrolled);
      break;
  }
}

// The display shows everything as it is now. A very short touch may be over by then, and
// nobody has seen the button as pressed.
void Ui::onDrawn(lv_event_t* event) {
  Ui& ui = self(event);
  if (!ui.tapTarget_ || ui.tap_.drawn || !lv_obj_has_state(ui.tapTarget_, LV_STATE_PRESSED)) return;
  ui.tap_.drawn = true;
  ui.tap_.drawnMs = lv_tick_get();
}

void Ui::onAnswer(lv_event_t* event) { self(event).answer_ = getValue<selftest::Answer>(event); }

}  // namespace ui
}  // namespace lpu
