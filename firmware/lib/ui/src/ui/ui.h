// Touch interface: owns the screens and the navigation between them.
//
// Uses LVGL only; display and touch drivers are set up by the caller. App loop only.
#pragma once

#include <lvgl.h>

#include <cstdint>

#include "core/network.h"
#include "devices/device_discovery.h"
#include "devices/device_registry.h"
#include "engine/engine.h"
#include "engine/program_shelf.h"
#include "engine/scene.h"
#include "pairing/pairings.h"
#include "selftest/self_test.h"
#include "ui/device_view.h"
#include "ui/scene_overlay.h"

namespace lpu {
namespace ui {

struct DeviceInfo {
  const char* version;
  const char* commit;
  const char* board;
};

class Ui : public selftest::Prompt, private DeviceListener {
 public:
  enum class Screen : uint8_t {
    None,
    Home,
    Devices,
    Programs,
    Settings,
    SelfTest,
    Network,
    WifiList,
    WifiPassword,
    DeviceName,
    Search,
    HubTest,
    RemoteTest,
    DeviceEdit,
    DeviceLabel,  // typing the name of the edited device
  };

  // Suites of the self-test with a button in the settings: the first two of the runner.
  static constexpr size_t kDeviceSuite = 0;
  static constexpr size_t kLegoSuite = 1;

  // Call after the LVGL display and input devices exist. `info` strings must stay
  // valid.
  void begin(const DeviceInfo& info, bool hasTouch);

  // The self-test is optional: without a runner the button in the settings is hidden.
  void attachSelfTest(selftest::Runner& runner) { runner_ = &runner; }

  // Optional as well: without it there is no Wi-Fi button.
  void attachNetwork(NetworkControl& network) { network_ = &network; }

  // Optional as well. The engine is needed for the emergency stop.
  void attachDevices(DeviceRegistry& registry, DeviceDiscovery& discovery, Engine& engine);

  // Optional as well: without it nothing is remembered, so nothing can be edited.
  void attachPairings(Pairings& pairings) { pairings_ = &pairings; }

  // Optional as well: without it no programs can be started.
  void attachPrograms(ProgramShelf& programs) { programs_ = &programs; }
  // Optional as well: pictures that cover the screens until somebody taps them.
  void attachScenes(SceneStage& stage) { scenes_.attach(stage); }
  // Child lock: the home screen only offers the programs (from there also driving by hand) and the
  // emergency stop, until somebody holds the lock for kUnlockMs. Locks again after kRelockMs
  // without a touch. Before begin().
  static constexpr uint32_t kUnlockMs = 3000;
  static constexpr uint32_t kRelockMs = 120000;
  void enableLock() { hasLock_ = locked_ = true; }
  bool locked() const { return locked_; }

  void show(Screen screen);
  Screen screen() const { return screen_; }

  // `level` 0..100 or -1 if unknown.
  void setBattery(int level, bool charging);

  // A small red battery in the corner of every screen.
  void setBatteryLow(bool low);
  // Covers all screens and blocks input: the device is about to switch itself off.
  void showBatteryEmpty(bool empty);

  // There is something on the display that has to be seen or reached at once.
  bool keepsDisplayOn() const;

  // Covers all screens and blocks input while an update is being installed.
  void showUpdateProgress(int percent);
  // Shows the result; after a failure it disappears again by itself.
  void showUpdateResult(bool success, uint32_t nowMs);

  // Keeps the screens in step with self-test and network. Once per tick.
  void tick(uint32_t nowMs);

  // Starts the self-test and shows its screen.
  void startSelfTest(uint32_t nowMs, const selftest::RunOptions& options);

  // selftest::Prompt
  bool hasTouch() const override { return hasTouch_; }
  void showTarget(const selftest::Rect& target) override;
  void showQuestion(selftest::Question question) override;
  void showInstruction(selftest::Instruction instruction, int detail) override;
  void clear() override;
  bool takeTouch(selftest::Point& point) override;
  selftest::Answer takeAnswer() override;
  void showTapTarget(const selftest::Rect& target, int number, int total) override;
  bool takeTap(selftest::TapOutcome& tap) override;

 private:
  void buildHome(lv_obj_t* root);
  void buildLockedHome(lv_obj_t* root);
  void addLock(lv_obj_t* root);
  void tickLock();
  void buildPlaceholder(lv_obj_t* root);
  void buildSettings(lv_obj_t* root);
  void buildSelfTest(lv_obj_t* root);
  void buildNetwork(lv_obj_t* root);
  void buildWifiList(lv_obj_t* root);
  void buildTextInput(lv_obj_t* root);
  // Back button and, unless nullptr, the title.
  void addHeader(lv_obj_t* root, const char* title, Screen backTo = Screen::Home);
  void updateStatusLabel();
  void tickNetwork(uint32_t nowMs);
  void updateNetworkLabel(const NetworkStatus& status);
  void fillWifiList(bool scanning);
  void acceptText();
  void showSelfTestResult();

  // Device screens (device_screens.cpp).
  struct PortPanel {
    char id[Device::kIdSize] = "";
    unsigned controls = 0;  // see controlsOf()
    MotorPanel motor;
    MotorPanel::Button active = MotorPanel::Button::Stop;
    lv_obj_t* buttons[3] = {};
    lv_obj_t* slider = nullptr;
    lv_obj_t* percent = nullptr;
    lv_obj_t* swatch = nullptr;
    lv_obj_t* bar = nullptr;
  };
  static constexpr size_t kMaxPanels = 6;

  void onDeviceEvent(const DeviceEvent& event) override;
  Device* shownDevice() const { return registry_ ? registry_->find(deviceId_) : nullptr; }
  void buildDevices(lv_obj_t* root);
  void fillDeviceList();
  void buildSearch(lv_obj_t* root);
  void startSearch();
  void fillFoundList();
  void showSearchProblem(Text problem);
  void addTestHeader(lv_obj_t* root, const Device& device);
  void buildHubTest(lv_obj_t* root);
  int addPortSection(PortPanel& panel, Device& port, int top);
  void addMotorSection(PortPanel& panel, const Device& port, int top);
  lv_obj_t* addSlider(PortPanel& panel, int top, int low, int value);
  void buildRemoteTest(lv_obj_t* root);
  void addColorButton(const selftest::Rect& rect, int index);
  void tickDevices(uint32_t nowMs);
  void updateTestScreen(Device& device);
  bool portsChanged(const Device& hub) const;
  void stopShownMotors();
  bool takeOver();
  Device* nextTrain(const Device* after) const;
  size_t trainCount() const;
  bool isTrain(const Device& hub) const;
  static void setPercent(PortPanel& panel, int value);
  const char* nameOf(const Device& device) const;
  const char* iconOf(const Device& device) const;

  // Editing a device (edit_screen.cpp).
  void buildDeviceEdit(lv_obj_t* root);
  void addEditTitle(int section, const char* title, const char* detail);
  int addHubSettings(const Device& hub);
  int addRemoteSettings();
  void updateDeviceEdit();
  void tickDeviceEdit();
  bool motorsChanged(const Device& hub) const;
  void formatTarget(const SideTarget& target, char* out, size_t outSize) const;
  const char* nextTarget(const SideTarget& target) const;

  // Stored programs (program_screen.cpp).
  void buildPrograms(lv_obj_t* root);
  void fillProgramList();
  void addProgramRow(int index, size_t slot);
  void showRunningProgram();
  void showProgramHint(bool shown);
  void tickPrograms(uint32_t nowMs);
  static void onProgram(lv_event_t* event);
  static void onByHand(lv_event_t* event);
  static void onNextTrain(lv_event_t* event);

  static void onNavigate(lv_event_t* event);
  static void onLock(lv_event_t* event);
  static void onLanguage(lv_event_t* event);
  static void onStartSelfTest(lv_event_t* event);
  static void onSelfTestPressed(lv_event_t* event);
  static void onAnswer(lv_event_t* event);
  static void onTapTarget(lv_event_t* event);
  static void onDrawn(lv_event_t* event);
  void locateTap(lv_obj_t* target);
  void addTap(selftest::TapOutcome::Kind kind);
  static void onSelectNetwork(lv_event_t* event);
  static void onTextReady(lv_event_t* event);
  static void onTextCancelled(lv_event_t* event);
  static void onOpenDevice(lv_event_t* event);
  static void onDisconnectDevice(lv_event_t* event);
  static void onSearch(lv_event_t* event);
  static void onConnectFound(lv_event_t* event);
  static void onEmergencyStop(lv_event_t* event);
  static void onAbortSelfTest(lv_event_t* event);
  static void onMotorButton(lv_event_t* event);
  static void onSlider(lv_event_t* event);
  static void onColor(lv_event_t* event);
  static void onEditDevice(lv_event_t* event);
  static void onSymbol(lv_event_t* event);
  static void onLimit(lv_event_t* event);
  static void onSide(lv_event_t* event);
  static void onStep(lv_event_t* event);
  static void onGreenButton(lv_event_t* event);
  static void onForget(lv_event_t* event);
  static Ui& self(lv_event_t* event);

  DeviceInfo info_ = {"", "", ""};
  bool hasTouch_ = true;
  Screen screen_ = Screen::None;
  selftest::Runner* runner_ = nullptr;
  bool hasLock_ = false;
  bool locked_ = false;
  bool lockHeld_ = false;
  uint32_t lockHeldMs_ = 0;      // since when
  lv_obj_t* lockBar_ = nullptr;  // only on the locked home screen: how long it is still to be held

  int batteryLevel_ = -1;
  bool charging_ = false;
  WifiMode wifiMode_ = WifiMode::Off;
  lv_obj_t* statusLabel_ = nullptr;  // only on the home screen

  NetworkControl* network_ = nullptr;
  uint32_t nextNetworkMs_ = 0;
  lv_obj_t* networkLabel_ = nullptr;  // only on the network screen
  lv_obj_t* wifiList_ = nullptr;      // only on the list of networks
  bool listScanning_ = false;
  lv_obj_t* textArea_ = nullptr;  // only on the password and name screens
  lv_obj_t* textHint_ = nullptr;
  char selectedSsid_[kSsidSize] = "";

  DeviceRegistry* registry_ = nullptr;
  DeviceDiscovery* discovery_ = nullptr;
  Engine* engine_ = nullptr;
  uint32_t nextDevicesMs_ = 0;
  DeviceRows rows_;
  lv_obj_t* deviceList_ = nullptr;  // on the lists of connected and of found devices
  lv_obj_t* searchHint_ = nullptr;
  lv_obj_t* searchButton_ = nullptr;
  uint32_t foundFingerprint_ = 0;
  char deviceId_[Device::kIdSize] = "";  // on the test screens
  // The screen of a train was opened from the programs: also while locked, and it leads back there.
  bool byHand_ = false;
  lv_obj_t* testArea_ = nullptr;
  lv_obj_t* stateLabel_ = nullptr;
  DeviceRow shownState_;
  PortPanel panels_[kMaxPanels];
  size_t panelCount_ = 0;
  lv_obj_t* keyShapes_[kRemoteKeyCount] = {};
  PressedKeys pressedKeys_;

  Pairings* pairings_ = nullptr;
  size_t knownDevices_ = 0;  // as shown on the home screen
  size_t connectedDevices_ = 0;
  // Only while a device is edited; deviceId_ is its ID.
  lv_obj_t* editArea_ = nullptr;
  lv_obj_t* editName_ = nullptr;
  lv_obj_t* editSymbols_[kDeviceSymbolCount] = {};
  struct LimitPanel {
    char motor[Device::kIdSize] = "";
    lv_obj_t* value = nullptr;
  };
  LimitPanel limits_[kMaxPanels];
  size_t limitCount_ = 0;
  lv_obj_t* editSides_[PairedDevice::kSides] = {};
  char editSideTexts_[PairedDevice::kSides][56] = {};
  lv_obj_t* editStep_ = nullptr;
  lv_obj_t* editGreen_ = nullptr;
  lv_obj_t* editForget_ = nullptr;
  bool forgetAsked_ = false;

  ProgramShelf* programs_ = nullptr;
  // Only on the screen with the programs.
  static constexpr size_t kMaxProgramRows = 8;
  struct ProgramRow {
    lv_obj_t* button = nullptr;
    lv_obj_t* sign = nullptr;  // start or stop
    size_t slot = 0;
  };
  lv_obj_t* programList_ = nullptr;
  lv_obj_t* programTitle_ = nullptr;
  ProgramRow programRows_[kMaxProgramRows];
  size_t programRowCount_ = 0;
  uint32_t programsRevision_ = 0;
  bool startRefused_ = false;
  uint32_t refusedMs_ = 0;
  SceneOverlay scenes_;

  lv_obj_t* lowBattery_ = nullptr;    // while the battery is low
  lv_obj_t* emptyBattery_ = nullptr;  // while the device is about to switch off
  lv_obj_t* updateOverlay_ = nullptr;
  lv_obj_t* updateLabel_ = nullptr;
  lv_obj_t* updateBar_ = nullptr;
  bool updateFailed_ = false;
  uint32_t updateHideMs_ = 0;

  lv_obj_t* testContent_ = nullptr;  // only on the self-test screen
  bool startRequested_ = false;
  selftest::RunOptions startOptions_;
  bool resultShown_ = false;
  bool touchPending_ = false;
  selftest::Point touchPoint_ = {0, 0};
  selftest::Answer answer_ = selftest::Answer::None;
  static constexpr size_t kMaxTaps = 4;
  selftest::TapOutcome taps_[kMaxTaps];
  size_t tapCount_ = 0;
  selftest::TapOutcome tap_;       // the present touch on the target
  lv_obj_t* tapTarget_ = nullptr;  // only during the measurement
};

}  // namespace ui
}  // namespace lpu
