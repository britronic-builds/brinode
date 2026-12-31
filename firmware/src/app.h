// Application: assembles the modules and runs the app loop.
//
// The loop is the only place where devices, engine and user interface change state.
// Other tasks (BLE, network) hand their data over through the event queue.
#pragma once

#include <sdkconfig.h>

#include <cstddef>
#include <cstdint>

#include "bridge/remote_bridge.h"
#include "core/app_event.h"
#include "core/fixed_ticker.h"
#include "core/loop_monitor.h"
#include "devices/device_registry.h"
#include "engine/engine.h"
#include "leds/led_bar.h"
#include "lego/lego_adapter.h"
#include "net/esp32/esp_network.h"
#include "net/improv.h"
#include "pairing/pairings.h"
#include "play/play_api.h"
#include "power/battery_run.h"
#include "power/power_manager.h"
#include "selftest/self_test.h"
#include "setup/setup_api.h"
#include "sound/train_speaker.h"
#include "storage/littlefs_programs.h"
#include "storage/nvs_store.h"
#include "ui/ui.h"

namespace lpu {

class App : private UpdateListener {
 public:
  void begin();
  void loop();

 private:
  static constexpr uint32_t kTickMs = 10;
  static constexpr uint32_t kMaxCatchUpTicks = 20;
  static constexpr uint32_t kBatteryIntervalMs = 5000;
  static constexpr uint32_t kBatteryLogMs = 60000;
  // With an empty battery: time to plug in the cable before the device switches itself off.
  static constexpr uint32_t kLastCallMs = 10000;

  void tick(uint32_t nowMs);
  void dispatch(const AppEvent& event);
  void updateBattery(uint32_t nowMs);
  void updatePower(uint32_t nowMs);
  void watchUse(uint32_t nowMs);
  void beginLastCall(uint32_t nowMs);
  void endLastCall();
  void logBatteryRun();
  void reportPauses();
  void stopMotors(const char* reason);
  void logInfo();
  static void writeSerial(const uint8_t* data, size_t size);
  void readCommands(uint32_t nowMs);
  void runCommand(const char* command, uint32_t nowMs);
  void startSelfTest(const char* arguments, uint32_t nowMs);
  void watchSelfTest();
  void applyEnabled();
  void beginSpeaker();
  void beginLeds();
  void restart();
  void switchOff(const char* reason);
  void logNetwork();
  void logLego();
  void printCredentials();
  void publishSelfTestReport();

  // UpdateListener
  void onUpdateStart() override;
  void onUpdateProgress(int percent) override;
  void onUpdateEnd(bool success) override;

  bool started_ = false;  // false if the display could not be set up
  AppEventQueue events_;
  uint32_t reportedDrops_ = 0;
  FixedTicker ticker_{kTickMs, kMaxCatchUpTicks};
  LoopMonitor loopMonitor_;
  DeviceRegistry registry_;
  Engine engine_{registry_};
  LegoAdapter* lego_ = nullptr;  // from begin() on: PSRAM is not ready any earlier
  RemoteBridge* bridge_ = nullptr;
  Pairings* pairings_ = nullptr;
  PlayApi* play_ = nullptr;
  TrainSpeaker* speaker_ = nullptr;  // stays nullptr on boards that cannot play
  LedBar* leds_ = nullptr;           // the same for lamps
  SetupApi* setup_ = nullptr;
  ui::Ui ui_;
  selftest::Runner* selfTest_ = nullptr;
  bool selfTestReported_ = true;
  bool testing_ = false;
  NvsStore store_;
  LittleFsPrograms programs_;
  EspNetwork network_{store_};
  ImprovSerial improv_{network_, firmwareVersion().semver, CONFIG_IDF_TARGET, writeSerial};
  bool updating_ = false;
  PowerManager power_;
  BatteryRun batteryRun_{store_};
  DisplayState shownDisplay_ = DisplayState::Bright;
  uint32_t nextBatteryMs_ = 0;
  uint32_t nextBatteryLogMs_ = 0;
  bool lastCall_ = false;
  uint32_t lastCallEndMs_ = 0;
  uint32_t startedMs_ = 0;
  uint32_t useCount_ = 0;  // commands and messages so far
  char command_[96] = "";
  size_t commandLength_ = 0;
};

}  // namespace lpu
