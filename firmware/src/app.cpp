#include "app.h"

#include <Arduino.h>
#include <lvgl.h>

#include <cstdio>
#include <cstring>

#include "bridge_test/remote_self_test.h"
#include "core/large_buffer.h"
#include "core/log.h"
#include "core/version.h"
#include "devices/remote_key.h"
#include "hal/board.h"
#include "hal/leds.h"
#include "hal/lvgl_port.h"
#include "hal/memory.h"
#include "hal/speaker.h"
#include "hardware_test.h"

namespace lpu {

namespace {
constexpr char kTag[] = "app";
// The updater waits up to 3 s for the app loop, see kAppLoopTimeoutMs in updater.cpp.
constexpr uint32_t kStopTimeoutMs = 1500;
// Hubs answer at once; one that is out of reach must not keep the device on.
constexpr uint32_t kHubsOffTimeoutMs = 2000;
// Whoever switches the device on may hold the button for longer than necessary.
constexpr uint32_t kIgnoreButtonMs = 2000;
}  // namespace

void App::begin() {
  hal::beginLog();
  if (!store_.begin()) LOG_E(kTag, "settings not available");
  network_.setUpdateListener(*this);
  network_.beginUpdater(millis());
  hal::logMemory("start");
  hal::beginBoard();
  logInfo();
  hal::logMemory("board");
  beginSpeaker();
  hal::logMemory("speaker");
  beginLeds();
  hal::logMemory("leds");

  if (!hal::beginLvgl()) return;  // loop() reports it
  lego_ = &bluetoothLegoAdapter();
  const Version& version = firmwareVersion();
  bridge_ = createLarge<RemoteBridge>(registry_, engine_);
  pairings_ = createLarge<Pairings>(store_, registry_, *bridge_);
  if (pairings_) {
    play_ = createLarge<PlayApi>(engine_, registry_, *pairings_, store_, programs_,
                                 network_.messageChannel());
  }
  if (play_) {
    setup_ = createLarge<SetupApi>(engine_, registry_, *lego_, *pairings_,
                                   network_.messageChannel(), *play_);
  }
  // At the start: nothing works without memory.
  if (!bridge_ || !pairings_ || !play_ || !setup_) abort();
  if (speaker_) {
    setup_->attachVolume(*speaker_);
    speaker_->attachLocomotives(*pairings_);
  }
  selfTest_ = &hardwareTestRunner(ui_, events_, network_, store_, *lego_, registry_, *bridge_,
                                  *pairings_, *play_, speaker_, leds_, loopMonitor_, power_);
  ui_.attachSelfTest(*selfTest_);
  ui_.attachNetwork(network_);
  ui_.attachDevices(registry_, *lego_, engine_);
  ui_.attachPairings(*pairings_);
  ui_.attachPrograms(*play_);
  ui_.attachScenes(play_->scenes());
  if (speaker_) play_->scenes().setListener(*speaker_);
  if (hal::hasTouch()) ui_.enableLock();
  ui_.begin({version.semver, version.commit, hal::boardName()}, hal::hasTouch());
  hal::setTouchGuard(power_);
  updateBattery(millis());
  lv_timer_handler();  // show the first screen before the network takes its time

  hal::logMemory("screens");

  network_.setBoardName(hal::boardName());
  network_.setMessageListener(*setup_);  // passes on to play_
  network_.begin(events_);
  play_->begin();  // the file system works by now
  hal::logMemory("network");
  bridge_->setClaims(*play_);
  // After Wi-Fi: as soon as Bluetooth runs, the power saving of Wi-Fi must stay on.
  bridge_->begin();
  pairings_->begin();
  if (lego_->begin(registry_)) pairings_->searchKnown(*lego_);
  hal::logMemory("bluetooth");

  const uint32_t now = millis();
  nextBatteryMs_ = now + kBatteryIntervalMs;
  ticker_.begin(now);
  power_.onActivity(now);
  startedMs_ = now;
  started_ = true;
  logBatteryRun();
  LOG_I(kTag, "ready");
}

void App::loop() {
  if (!started_) {
    // Nothing works without a display. Repeated for a monitor that connects late.
    LOG_E(kTag, "start failed: no memory for the display buffer");
    vTaskDelay(pdMS_TO_TICKS(2000));
    return;
  }

  loopMonitor_.beginPass(micros());
  loopMonitor_.enter(LoopStage::Board, micros());
  hal::updateBoard();
  // An update must not be cut off.
  if (hal::powerButtonHeld() && !updating_ && millis() - startedMs_ >= kIgnoreButtonMs) {
    switchOff("BUTTON");
  }
  loopMonitor_.enter(LoopStage::Events, micros());
  readCommands(millis());
  reportPauses();

  uint32_t tickMs = 0;
  const uint32_t passMs = millis();  // read once, see FixedTicker::next()
  while (ticker_.next(passMs, tickMs)) tick(tickMs);
  if (ticker_.dropped() > 0) {
    LOG_W(kTag, "loop stalled, %u ticks dropped", static_cast<unsigned>(ticker_.dropped()));
    ticker_.resetStats();
  }

  loopMonitor_.enter(LoopStage::Draw, micros());
  lv_timer_handler();
  loopMonitor_.enter(LoopStage::Wait, micros());

  // Give the time until the next tick to other tasks, at least one RTOS tick so that
  // the idle task runs and the watchdog stays quiet.
  const uint32_t wait = ticker_.remaining(millis());
  vTaskDelay(wait > 0 ? pdMS_TO_TICKS(wait) : 1);
}

// While the loop pauses, nobody looks at the touch panel.
void App::reportPauses() {
  LoopMonitor::Pause pause;
  if (!loopMonitor_.takeReport(micros(), pause)) return;
  LOG_I(kTag, "PAUSE %u ms, %s %u ms", static_cast<unsigned>(pause.us / 1000),
        loopStageName(pause.stage), static_cast<unsigned>(pause.stageUs / 1000));
}

void App::tick(uint32_t nowMs) {
  const auto enter = [this](LoopStage stage) { loopMonitor_.enter(stage, micros()); };
  enter(LoopStage::Events);
  AppEvent event;
  while (events_.pop(event)) dispatch(event);
  const uint32_t drops = events_.dropped();
  if (drops != reportedDrops_) {
    LOG_W(kTag, "event queue full, %u events lost", static_cast<unsigned>(drops - reportedDrops_));
    reportedDrops_ = drops;
  }

  watchSelfTest();  // before the devices report buttons
  enter(LoopStage::Lego);
  lego_->update(nowMs);
  registry_.update(nowMs, [&](const Device& device) {
    enter(&device == speaker_ ? LoopStage::Sound
          : &device == leds_  ? LoopStage::Lamps
                              : LoopStage::Devices);
  });
  enter(LoopStage::Remote);
  bridge_->update();
  if (!updating_) {
    enter(LoopStage::Pairings);
    pairings_->update();
    enter(LoopStage::Program);
    engine_.tick(nowMs);
    enter(LoopStage::Play);
    play_->update(nowMs);
  }
  // Again, for the motor commands of this tick: drawing the screen before the next one can take
  // 60 ms, by which a train would start late and drive for a shorter time.
  enter(LoopStage::Lego);
  lego_->update(nowMs);
  enter(LoopStage::Network);
  network_.update(nowMs);
  improv_.update();

  enter(LoopStage::SelfTest);
  hardwareTestOnTick();
  selfTest_->tick(nowMs);
  publishSelfTestReport();
  enter(LoopStage::Screens);
  ui_.tick(nowMs);

  if (static_cast<int32_t>(nowMs - nextBatteryMs_) >= 0) {
    enter(LoopStage::Battery);
    // Somebody may be plugging in the cable right now.
    nextBatteryMs_ = nowMs + (lastCall_ ? 1000 : kBatteryIntervalMs);
    updateBattery(millis());
  }
  // Not the nominal time of the tick: touches carry the real one.
  updatePower(millis());
}

void App::dispatch(const AppEvent& event) {
  switch (event.target) {
    case AppEvent::Target::SelfTest:
      hardwareTestOnEvent(event);
      break;
    case AppEvent::Target::Net:
      network_.onEvent(event);
      break;
    case AppEvent::Target::None:
    case AppEvent::Target::Modules:  // WP-40
      LOG_W(kTag, "event for missing module %u", static_cast<unsigned>(event.target));
      break;
  }
}

void App::updateBattery(uint32_t nowMs) {
  const PowerReading reading = hal::readPower();
  power_.onReading(reading, nowMs);
  batteryRun_.onReading(reading, nowMs);
  ui_.setBattery(reading.level, hal::batteryCharging());
  ui_.setBatteryLow(power_.battery() != BatteryState::Ok);
  if (!power_.onBattery()) {
    nextBatteryLogMs_ = nowMs;  // the first line right after the cable is out
  } else if (static_cast<int32_t>(nowMs - nextBatteryLogMs_) >= 0) {
    nextBatteryLogMs_ = nowMs + kBatteryLogMs;
    LOG_I(kTag, "BATTERY %d mV, %d %%, %d mA, %u min, display %s", reading.millivolts,
          reading.level, reading.milliamperes, batteryRun_.minutes(nowMs),
          displayStateName(power_.display()));
  }
}

void App::updatePower(uint32_t nowMs) {
  using Need = PowerManager::Need;
  // A program may wait for a tap on the picture, and the train stands still until then.
  const bool asked = play_->scenes().scene() != Scene::None;
  power_.update(nowMs, updating_ || lastCall_ || asked || selfTest_->running() ? Need::Bright
                       : ui_.keepsDisplayOn()                                  ? Need::Visible
                                                                               : Need::Normal);
  if (power_.display() != shownDisplay_) {
    shownDisplay_ = power_.display();
    hal::setDisplayState(shownDisplay_);
  }

  const bool empty = power_.battery() == BatteryState::Empty;
  if (updating_) return;  // motors stand still, and an update must not be cut off
  if (empty != lastCall_) return empty ? beginLastCall(nowMs) : endLastCall();
  if (!lastCall_) {
    watchUse(nowMs);
    if (!power_.unused(nowMs, play_->hasClients())) return;
    updateBattery(nowMs);  // the cable may have come in the last moment
    if (!power_.onBattery()) return;
    LOG_I(kTag, "BATTERY unused, switching off");
    batteryRun_.finishUnused(nowMs);
    return switchOff("UNUSED");
  }
  if (static_cast<int32_t>(nowMs - lastCallEndMs_) < 0) return;
  updateBattery(nowMs);  // the cable may have come in the last moment
  if (power_.battery() != BatteryState::Empty) return endLastCall();
  batteryRun_.finishEmpty(nowMs);
  LOG_W(kTag, "BATTERY empty, switching off");
  switchOff("BATTERY");
}

// A train that is switched off or out of reach does not count: a program would wait for it forever.
void App::watchUse(uint32_t nowMs) {
  uint32_t count = setup_->messages();
  bool connected = false;
  bool moving = false;
  for (size_t i = 0; const Device* device = registry_.at(i); ++i) {
    const auto* motor = device->as<MotorCapability>();
    if (!motor || !device->connected()) continue;
    connected = true;
    moving = moving || motor->speed() != 0;
    count += motor->commandCount();
  }
  if (moving || (connected && play_->runningProgram()) || count != useCount_) power_.onUse(nowMs);
  useCount_ = count;
}

void App::beginLastCall(uint32_t nowMs) {
  LOG_W(kTag, "BATTERY empty");
  lastCall_ = true;
  lastCallEndMs_ = nowMs + kLastCallMs;
  nextBatteryMs_ = nowMs;
  selfTest_->abort();  // it may keep the display dark
  applyEnabled();
  ui_.showBatteryEmpty(true);
  stopMotors("BATTERY");
}

void App::endLastCall() {
  LOG_I(kTag, "BATTERY cable plugged in");
  lastCall_ = false;
  ui_.showBatteryEmpty(false);
  lego_->setUpdateRunning(false);
  applyEnabled();
}

// Read by scripts/power_check.py; keep the format in step.
void App::logBatteryRun() {
  BatteryRunRecord record;
  if (!batteryRun_.load(record)) {
    LOG_I(kTag, "BATTERY RUN none");
    return;
  }
  LOG_I(kTag, "BATTERY RUN minutes=%u start=%d%%/%dmV end=%d%%/%dmV reason=%s", record.minutes,
        record.startLevel, record.startMv, record.endLevel, record.endMv, endName(record.end));
}

// Read by scripts/hw_check.py; keep the format in step.
void App::logInfo() {
  const Version& version = firmwareVersion();
  LOG_I(kTag, "INFO version=%s commit=%s env=%s board=\"%s\" power=%s", version.semver,
        version.commit, version.env, hal::boardName(), hal::powerChipName());
}

void App::writeSerial(const uint8_t* data, size_t size) { Serial.write(data, size); }

void App::readCommands(uint32_t nowMs) {
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c >= 0 && improv_.receive(static_cast<uint8_t>(c))) continue;
    if (c == '\n' || c == '\r') {
      command_[commandLength_] = '\0';
      if (commandLength_ > 0) runCommand(command_, nowMs);
      commandLength_ = 0;
    } else if (c >= 0 && commandLength_ < sizeof(command_) - 1) {
      command_[commandLength_++] = static_cast<char>(c);
    }
  }
}

void App::runCommand(const char* command, uint32_t nowMs) {
  if (strcmp(command, "info") == 0) {
    logInfo();
  } else if (strncmp(command, "selftest", 8) == 0 && (command[8] == '\0' || command[8] == ' ')) {
    startSelfTest(command + 8, nowMs);
  } else if (strcmp(command, "lego") == 0) {
    logLego();
  } else if (strcmp(command, "network") == 0) {
    logNetwork();
  } else if (strcmp(command, "battery") == 0) {
    logBatteryRun();
  } else if (strcmp(command, "credentials") == 0) {
    printCredentials();
  } else if (strcmp(command, "restart") == 0) {
    restart();
  } else {
    LOG_W(kTag,
          "unknown command \"%s\", known: info, battery, network, credentials, lego, restart, "
          "selftest",
          command);
  }
}

// selftest [auto]                    this device
// selftest <suite> [skip <groups>]   see hardware_test.h, groups separated by commas
void App::startSelfTest(const char* arguments, uint32_t nowMs) {
  selftest::RunOptions options;
  char suite[16] = "";
  sscanf(arguments, " %15s skip %63s", suite, options.skipGroups);
  if (strcmp(suite, "auto") == 0) {
    options.skipManual = true;
  } else if (suite[0]) {
    options.suite = selfTest_->findSuite(suite);
  }
  if (options.suite >= selfTest_->suiteCount()) {
    LOG_W(kTag, "unknown self-test \"%s\"", suite);
    return;
  }
  ui_.startSelfTest(nowMs, options);
}

// During a self-test the buttons of the remote control belong to its steps: in "keys" nobody
// expects the train to start. The same goes for the tablet. The steps that need one of them switch
// it on for themselves.
void App::watchSelfTest() {
  if (selfTest_->running() == testing_) return;
  testing_ = !testing_;
  bridge_->setEnabled(!testing_);
  applyEnabled();
}

// Before Wi-Fi and Bluetooth take their share of the internal RAM.
void App::beginSpeaker() {
  AudioOutput* output = hal::speaker();
  TrainSpeaker* speaker = output ? createLarge<TrainSpeaker>(registry_, store_, *output) : nullptr;
  if (speaker && speaker->begin()) speaker_ = speaker;
  if (!speaker_) LOG_W(kTag, "no sound on this board");
}

// Tablets, programs, the speaker and the lamps rest while the motors have to stand still or belong
// to a self-test. A tablet that cannot start the train is told so.
void App::applyEnabled() {
  const bool enabled = !updating_ && !testing_ && !lastCall_;
  play_->setEnabled(enabled);
  setup_->setEnabled(enabled);
  if (speaker_) speaker_->setEnabled(enabled);
  if (leds_) leds_->setEnabled(enabled);
}

void App::beginLeds() {
  LedStrip* strip = hal::ledStrip();
  LedBar* leds = strip ? createLarge<LedBar>(registry_, *strip) : nullptr;
  if (leds && leds->begin()) leds_ = leds;
}

// Does not return. Takes the hubs and remote controls along, see LegoAdapter::switchOffAll().
void App::switchOff(const char* reason) {
  stopMotors(reason);
  pairings_->update();
  lego_->switchOffAll();
  const uint32_t startMs = millis();
  while (!lego_->allSwitchedOff() && millis() - startMs < kHubsOffTimeoutMs) {
    lego_->update(millis());
    vTaskDelay(1);
  }
  LOG_I(kTag, "%s hubs %s after %u ms", reason, lego_->allSwitchedOff() ? "off" : "still on",
        static_cast<unsigned>(millis() - startMs));
  hal::powerOff();
}

// Read by scripts/remote_check.py, together with "ready" from begin(); keep both in step.
void App::restart() {
  stopMotors("RESTART");
  pairings_->update();
  char settings[Pairings::kFingerprintSize];
  pairings_->fingerprint(settings);
  store_.putString(kBeforeRestartKey, settings);
  LOG_I(kTag, "RESTART now");
  Serial.flush();
  ESP.restart();
}

// Read by scripts/hw_check.py; keep the format in step.
void App::logNetwork() {
  const NetworkStatus status = network_.status();
  hal::logMemory("now");
  LOG_I(kTag, "NETWORK mode=%s name=%s ip=%s", wifiModeName(status.mode), status.name,
        status.ip[0] ? status.ip : "-");
}

// Read by scripts/hw_check.py; keep the format in step.
void App::logLego() {
  const char* hub = "none";
  const char* remote = "none";
  int motor = 0;
  for (size_t i = 0; const Device* device = registry_.at(i); ++i) {
    const char* state = device->connected() ? "connected" : "lost";
    if (strcmp(device->typeName(), kHubType) == 0) hub = state;
    if (strcmp(device->typeName(), kRemoteType) == 0) remote = state;
    if (const auto* capability = device->as<MotorCapability>()) motor = capability->speed();
  }
  LOG_I(kTag, "LEGO hub=%s remote=%s motor=%d", hub, remote, motor);
}

// Only for whoever holds the USB cable, therefore not through the logger, which also
// feeds the open log streams in the network.
void App::printCredentials() {
  const NetworkStatus status = network_.status();
  Serial.printf("CREDENTIALS name=%s password=%s\r\n", status.name, status.updatePassword);
}

void App::publishSelfTestReport() {
  if (selfTest_->running()) selfTestReported_ = false;
  if (selfTestReported_ || !selfTest_->finished()) return;
  selfTestReported_ = true;
  network_.setSelfTestReport(
      [this](char* out, size_t size) { return selfTest_->report(out, size); });
}

void App::onUpdateStart() {
  updating_ = true;
  updatePower(millis());  // light, because the update may block the app loop from here on
  applyEnabled();
  stopMotors("UPDATE");
  hal::logMemory("update started");
  onUpdateProgress(0);
}

// No motor can start afterwards. Returns once the hubs have confirmed it, because an update may
// block the app loop from here on. Read by scripts/network_check.py; keep the format in step.
void App::stopMotors(const char* reason) {
  const uint32_t startMs = millis();
  engine_.stopAll();
  lego_->setUpdateRunning(true);
  while (!lego_->motorsStopped() && millis() - startMs < kStopTimeoutMs) {
    lego_->update(millis());
    registry_.update(millis());
    vTaskDelay(1);
  }
  const unsigned elapsedMs = millis() - startMs;
  if (lego_->motorsStopped()) {
    LOG_I(kTag, "%s motors stopped after %u ms", reason, elapsedMs);
  } else {
    LOG_E(kTag, "%s motors not confirmed as stopped after %u ms", reason, elapsedMs);
  }
}

void App::onUpdateProgress(int percent) {
  ui_.showUpdateProgress(percent);
  // ArduinoOTA blocks the app loop, so draw here and take in what the hubs send.
  // The registry repeats stop commands that were not confirmed.
  lv_timer_handler();
  lego_->update(millis());
  registry_.update(millis());
}

void App::onUpdateEnd(bool success) {
  updating_ = success;  // restarting: stay quiet
  lego_->setUpdateRunning(updating_ || lastCall_);
  applyEnabled();
  hal::logMemory("update ended");
  ui_.showUpdateResult(success, millis());
  lv_timer_handler();
}

}  // namespace lpu
