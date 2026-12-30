#include "hardware_test.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <M5Unified.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>

#include <cstdio>
#include <cstring>

#include "bridge_test/remote_self_test.h"
#include "core/large_buffer.h"
#include "core/log.h"
#include "core/version.h"
#include "hal/board.h"
#include "hal/lvgl_port.h"
#include "hal/memory.h"
#include "hal/speaker.h"
#include "hal/touch_watch.h"
#include "leds_test/leds_self_test.h"
#include "lego/lego_self_test.h"
#include "net/socket_probe.h"
#include "play_test/play_self_test.h"
#include "selftest/tap_quality.h"
#include "sound_test/sound_self_test.h"
#include "ui/layout.h"

namespace lpu {

namespace {

using selftest::CheckStep;
using selftest::Prompt;
using selftest::Question;
using selftest::QuestionStep;
using selftest::Status;
using selftest::Step;
using selftest::TouchTargetStep;

#if defined(LPU_BOARD_CORE_BASIC)
constexpr bool kExpectPsram = false;
#else
constexpr bool kExpectPsram = true;
#endif

constexpr uint32_t kPersonArrivesMs = 300000;  // first manual step
constexpr uint32_t kPersonTimeoutMs = 60000;   // the others
// A new viewer first gets all lines in memory, up to 256. Measured: about 25 ms for each.
constexpr uint32_t kLogReplayMs = 15000;
constexpr int kWeakSignalDbm = -80;
constexpr uint32_t kMegabyte = 1024 * 1024;

EspNetwork* network = nullptr;
KeyValueStore* store = nullptr;
LegoAdapter* lego = nullptr;

Status passIf(bool ok) { return ok ? Status::Pass : Status::Fail; }

Status checkVersion(Step& step) {
  const Version& version = firmwareVersion();
  step.setDetail("%s %s %s", version.semver, version.commit, version.env);
  return passIf(version.semver[0] != '\0' && strcmp(version.commit, "unknown") != 0);
}

Status checkBoard(Step& step) {
  step.setDetail("%s, power chip %s", hal::boardName(), hal::powerChipName());
  return passIf(hal::boardMatchesBuild());
}

Status checkReset(Step& step) {
  const esp_reset_reason_t reason = esp_reset_reason();
  step.setDetail("reset reason %d", static_cast<int>(reason));
  switch (reason) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
    case ESP_RST_BROWNOUT:
      return Status::Fail;
    default:
      return Status::Pass;
  }
}

Status checkFlash(Step& step) {
  uint32_t size = 0;
  const bool read = esp_flash_get_physical_size(nullptr, &size) == ESP_OK;
  step.setDetail("%u MB", static_cast<unsigned>(size / kMegabyte));
  return passIf(read && size >= 16 * kMegabyte);
}

Status checkPartitions(Step& step) {
  struct Expected {
    esp_partition_type_t type;
    esp_partition_subtype_t subtype;
    const char* name;
    uint32_t minSize;
  };
  static constexpr Expected kExpected[] = {
      {ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, "app0", 6 * kMegabyte},
      {ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, "app1", 6 * kMegabyte},
      {ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, "otadata", 0x2000},
      {ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs", 0x5000},
      {ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs", 3 * kMegabyte},
  };
  for (const Expected& expected : kExpected) {
    const esp_partition_t* found =
        esp_partition_find_first(expected.type, expected.subtype, expected.name);
    if (!found || found->size < expected.minSize) {
      step.setDetail("%s missing or too small", expected.name);
      return Status::Fail;
    }
  }
  step.setDetail("2 app slots, nvs, otadata, file system");
  return Status::Pass;
}

Status checkPsram(Step& step) {
  if (!kExpectPsram) {
    step.setDetail("board has none");
    return Status::Skip;
  }
  // The ESP32 maps at most 4 MB of its 8 MB, so that is what can be expected.
  const size_t size = ESP.getPsramSize();
  const bool bufferThere = esp_ptr_external_ram(hal::drawBuffer());
  step.setDetail("%u kB, LVGL buffer %s", static_cast<unsigned>(size / 1024),
                 bufferThere ? "in PSRAM" : "NOT in PSRAM");
  return passIf(size >= 3 * kMegabyte && bufferThere);
}

Status checkMemory(Step& step) {
  // Wi-Fi and Bluetooth are running, what is left is for connections and updates. The limits
  // are estimates. The lowest value since the start shows what is left at the worst moment.
  hal::logMemory(step.id());
  const hal::InternalMemory memory = hal::internalMemory();
  step.setDetail("internal %u kB, block %u kB, lowest %u kB",
                 static_cast<unsigned>(memory.free / 1024),
                 static_cast<unsigned>(memory.largestBlock / 1024),
                 static_cast<unsigned>(memory.minimum / 1024));
  return passIf(memory.free >= 30 * 1024 && memory.largestBlock >= 10 * 1024 &&
                memory.minimum >= 15 * 1024);
}

// Bytes that were never used, so far.
Status checkStacks(Step& step) {
  char stacks[Step::kDetailSize - 8];
  const size_t smallest = hal::describeStacks(stacks, sizeof(stacks));
  step.setDetail("left: %s", stacks);
  return passIf(smallest >= 1024);
}

Status checkDisplay(Step& step) {
  const int width = M5.Display.width();
  const int height = M5.Display.height();
  step.setDetail("%dx%d, %u flushes", width, height, static_cast<unsigned>(hal::flushCount()));
  return passIf(width == ui::kScreenWidth && height == ui::kScreenHeight && hal::flushCount() > 0);
}

Status checkTouchPanel(Step& step) {
#if defined(LPU_BOARD_CORE_BASIC)
  step.setDetail("board has none");
  return Status::Skip;
#else
  step.setDetail(hal::hasTouch() ? "found" : "not found");
  return passIf(hal::hasTouch());
#endif
}

Status checkBattery(Step& step) {
  const int level = hal::batteryLevel();
  const int millivolts = hal::batteryMillivolts();
  step.setDetail("%d %%, %d mV, %s", level, millivolts,
                 hal::batteryCharging() ? "charging" : "not charging");
#if defined(LPU_BOARD_CORE_BASIC)
  return passIf(level >= 0);  // the IP5306 reports coarse steps and no voltage
#else
  // The battery bottom may be removed for stacking modules; then nothing is measured.
  if (millivolts <= 0) return Status::Skip;
  return passIf(level >= 0 && millivolts >= 3000 && millivolts <= 4400);
#endif
}

Status checkLogRing(Step& step) {
  LogRecord record;
  Logger& logger = Logger::instance();
  LOG_I("selftest", "ring buffer probe");
  const bool ok = logger.read(logger.nextSeq() - 1, record) &&
                  strcmp(record.tag, "selftest") == 0 &&
                  strcmp(record.text, "ring buffer probe") == 0;
  step.setDetail("%u lines stored", static_cast<unsigned>(logger.nextSeq() - logger.oldestSeq()));
  return passIf(ok);
}

Status checkSettings(Step& step) {
  char value[8] = "";
  const bool ok = store->putString("selftest", "probe") &&
                  store->getString("selftest", value, sizeof(value)) &&
                  strcmp(value, "probe") == 0 && store->remove("selftest");
  step.setDetail(ok ? "stored, read and removed" : "not stored");
  return passIf(ok);
}

Status checkFileSystem(Step& step) {
  constexpr char kPath[] = "/selftest";
  File file = LittleFS.open(kPath, "w");
  bool ok = file && file.print("probe") == 5;
  file.close();
  file = LittleFS.open(kPath, "r");
  ok = ok && file && file.readString() == "probe";
  file.close();
  LittleFS.remove(kPath);
  step.setDetail("%u of %u kB used", static_cast<unsigned>(LittleFS.usedBytes() / 1024),
                 static_cast<unsigned>(LittleFS.totalBytes() / 1024));
  return passIf(ok);
}

Status checkFirmwareSlots(Step& step) {
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  const UpdateGuard::Outcome lastUpdate = network->lastUpdate();
  step.setDetail("running %s, next %s, last update %s", Updater::runningPartition(),
                 next ? next->label : "missing", outcomeName(lastUpdate));
  return passIf(next && lastUpdate != UpdateGuard::Outcome::OnProbation);
}

Status checkWifi(Step& step) {
  const NetworkStatus status = network->status();
  if (status.mode != WifiMode::Online) {
    step.setDetail("%s, choose a network: Optionen > WLAN", wifiModeName(status.mode));
    return Status::Fail;
  }
  const bool weak = status.rssi < kWeakSignalDbm;
  step.setDetail("%s, %d dBm, %s ch %u%s", status.ip, status.rssi, status.accessPoint,
                 status.channel, weak ? ", WEAK SIGNAL" : "");
  if (weak) LOG_W("selftest", "WARN wifi: weak signal, updates will be slow or fail");
  return passIf(status.ip[0] != '\0');
}

Status checkMdns(Step& step) {
  step.setDetail("%s.local", network->status().name);
  return passIf(network->mdnsRunning());
}

// Talks to a server on this device and waits for a text in the answer.
class ProbeStep : public Step {
 public:
  // An empty `expected` stands for a log line that the step writes itself.
  ProbeStep(const char* id, uint16_t port, const char* request, const char* expected,
            uint32_t timeoutMs = 5000)
      : Step(id, timeoutMs), port_(port), request_(request), expected_(expected) {}

  Status begin(Prompt&, uint32_t) override {
    const char* expected = expected_;
    if (expected[0] == '\0') {
      snprintf(logText_, sizeof(logText_), "%s probe %u", id(), static_cast<unsigned>(++count_));
      LOG_I("selftest", "%s", logText_);
      expected = logText_;
    }
    if (probe_.begin(port_, request_, expected)) return Status::Running;
    setDetail("no connection");
    return Status::Fail;
  }

  Status poll(Prompt&, uint32_t) override {
    switch (probe_.update()) {
      case SocketProbe::State::Found:
        setDetail("%s", probe_.firstLine());
        return Status::Pass;
      case SocketProbe::State::Failed:
        setDetail("connection closed: %s", probe_.firstLine());
        return Status::Fail;
      default:
        setDetail("waiting: %s", probe_.firstLine());
        return Status::Running;
    }
  }

 private:
  uint16_t port_;
  const char* request_;
  const char* expected_;
  char logText_[40] = "";
  uint32_t count_ = 0;
  SocketProbe probe_;
};

// Counts app loop ticks for two seconds of real time.
class TickRateStep : public Step {
 public:
  TickRateStep() : Step("ticks", 4000) {}

  Status begin(Prompt&, uint32_t) override {
    ticks_ = 0;
    startUs_ = micros();
    return Status::Running;
  }

  Status poll(Prompt&, uint32_t) override {
    const uint32_t elapsedUs = micros() - startUs_;
    if (elapsedUs < 2000000) return Status::Running;
    const uint32_t periodUs = elapsedUs / (ticks_ ? ticks_ : 1);
    setDetail("average %u us, expected 10000", static_cast<unsigned>(periodUs));
    return passIf(periodUs >= 9500 && periodUs <= 10500);
  }

  void onTick() { ++ticks_; }

 private:
  uint32_t ticks_ = 0;
  uint32_t startUs_ = 0;
};

// Sends events from a task on the other core and checks order and completeness.
class QueueStep : public Step {
 public:
  QueueStep() : Step("queue", 3000) {}
  void setQueue(AppEventQueue& queue) { queue_ = &queue; }

  Status begin(Prompt&, uint32_t) override {
    received_ = 0;
    ordered_ = true;
    run_ = static_cast<uint16_t>(run_ + 1);
    const BaseType_t core = xPortGetCoreID() == 0 ? 1 : 0;
    if (xTaskCreatePinnedToCore(produce, "queuetest", 3072, this, 1, nullptr, core) != pdPASS) {
      setDetail("could not start the task");
      return Status::Fail;
    }
    return Status::Running;
  }

  Status poll(Prompt&, uint32_t) override {
    setDetail("%u of %u events, %s", static_cast<unsigned>(received_),
              static_cast<unsigned>(kEvents), ordered_ ? "in order" : "wrong order");
    if (!ordered_) return Status::Fail;
    return received_ == kEvents ? Status::Pass : Status::Running;
  }

  void onEvent(const AppEvent& event) {
    if (event.code != run_) return;  // late event of an aborted run
    ordered_ = ordered_ && event.value == received_;
    ++received_;
  }

 private:
  static constexpr uint32_t kEvents = 200;

  static void produce(void* argument) {
    auto* self = static_cast<QueueStep*>(argument);
    AppEvent event;
    event.target = AppEvent::Target::SelfTest;
    event.code = self->run_;
    for (event.value = 0; event.value < kEvents; ++event.value) {
      self->queue_->push(event);
      if (event.value % 8 == 7) vTaskDelay(pdMS_TO_TICKS(20));
    }
    vTaskDelete(nullptr);
  }

  AppEventQueue* queue_ = nullptr;
  uint32_t received_ = 0;
  volatile uint16_t run_ = 0;
  bool ordered_ = true;
};

// Searches for a moment, which also shows that Wi-Fi survives it: the network steps follow.
class BluetoothStep : public Step {
 public:
  BluetoothStep() : Step("bluetooth", 6000) {}

  Status begin(Prompt&, uint32_t nowMs) override {
    startMs_ = nowMs;
    if (lego->startScan()) return Status::Running;
    setDetail("did not start");
    return Status::Fail;
  }

  Status poll(Prompt&, uint32_t nowMs) override {
    if (nowMs - startMs_ < 3000) return Status::Running;
    setDetail("%u LEGO devices waiting for a connection",
              static_cast<unsigned>(lego->foundCount()));
    return Status::Pass;
  }

  void end() override { lego->stopScan(); }

 private:
  uint32_t startMs_ = 0;
};

CheckStep versionStep("version", checkVersion);
CheckStep boardStep("board", checkBoard);
CheckStep resetStep("reset", checkReset);
CheckStep flashStep("flash", checkFlash);
CheckStep partitionStep("partitions", checkPartitions);
CheckStep psramStep("psram", checkPsram);
CheckStep memoryStep("memory", checkMemory);
CheckStep displayStep("display", checkDisplay);
CheckStep touchPanelStep("touchpanel", checkTouchPanel);
CheckStep batteryStep("battery", checkBattery);
CheckStep logStep("log", checkLogRing);
TickRateStep tickRateStep;
QueueStep queueStep;
CheckStep settingsStep("settings", checkSettings);
CheckStep fileSystemStep("filesystem", checkFileSystem);
CheckStep slotStep("slots", checkFirmwareSlots);
BluetoothStep bluetoothStep;
CheckStep wifiStep("wifi", checkWifi);
CheckStep mdnsStep("mdns", checkMdns);
ProbeStep infoStep("http-info", WebServer::kPort,
                   "GET /api/info HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n",
                   "\"commit\":");
ProbeStep diagStep("http-diag", WebServer::kPort,
                   "GET /diag HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n",
                   "BriNode diagnostics");
// admin:wrong
ProbeStep passwordStep("update-password", WebServer::kPort,
                       "POST /update HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n"
                       "Authorization: Basic YWRtaW46d3Jvbmc=\r\nContent-Length: 0\r\n\r\n",
                       "HTTP/1.1 401");
ProbeStep webSocketStep("log-websocket", WebServer::kPort,
                        "GET /ws/log HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\n"
                        "Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
                        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n",
                        "", kLogReplayMs);
ProbeStep telnetStep("log-telnet", EspNetwork::kTelnetPort, "", "");
CheckStep stackStep("stacks", checkStacks);  // after the web server had to work
QuestionStep pictureStep("picture", Question::DisplayOk, kPersonArrivesMs);
TouchTargetStep cornerSteps[] = {
    {"corner-top-left", ui::cornerRect(0), kPersonTimeoutMs},
    {"corner-top-right", ui::cornerRect(1), kPersonTimeoutMs},
    {"corner-bottom-left", ui::cornerRect(2), kPersonTimeoutMs},
    {"corner-bottom-right", ui::cornerRect(3), kPersonTimeoutMs},
};
TouchTargetStep tileSteps[] = {
    {"tile-left", ui::tileRect(0), kPersonTimeoutMs},
    {"tile-middle", ui::tileRect(1), kPersonTimeoutMs},
    {"tile-right", ui::tileRect(2), kPersonTimeoutMs},
};

Step* const steps[] = {
    &versionStep,  &boardStep,      &resetStep,      &flashStep,      &partitionStep,
    &psramStep,    &memoryStep,     &displayStep,    &touchPanelStep, &batteryStep,
    &logStep,      &tickRateStep,   &queueStep,      &settingsStep,   &fileSystemStep,
    &slotStep,     &bluetoothStep,  &wifiStep,       &mdnsStep,       &infoStep,
    &diagStep,     &passwordStep,   &webSocketStep,  &telnetStep,     &stackStep,
    &pictureStep,  &cornerSteps[0], &cornerSteps[1], &cornerSteps[2], &cornerSteps[3],
    &tileSteps[0], &tileSteps[1],   &tileSteps[2],
};

// --- LEGO devices -----------------------------------------------------------------------

constexpr uint32_t kSwitchOnMs = 150000;  // somebody fetches train and remote control
constexpr uint32_t kReadyMs = 90000;
constexpr uint32_t kNextKeyMs = 30000;

// The names of the groups, i.e. the parts before the first hyphen, are used by
// scripts/hw_check.py to leave out what has passed before.
struct LegoSteps {
  LegoSteps(LegoAdapter& adapter, DeviceRegistry& registry) : bench(adapter, registry) {}

  LegoTestBench bench;
  ConnectStep connect{"connect-devices", bench, kSwitchOnMs};
  MotorFoundStep motorFound{"connect-motor", bench};
  CheckStep memory{"connect-memory", checkMemory};
  HoldTrainStep hold{"motor-hold", bench, kReadyMs};
  MotorStep forward{"motor-forward", bench, MotorStep::Kind::Stop, 50};
  MotorStep backward{"motor-backward", bench, MotorStep::Kind::Stop, -50};
  MotorStep tempo{"motor-tempo", bench, MotorStep::Kind::Tempo, 0};
  MotorStep emergency{"motor-emergency", bench, MotorStep::Kind::EmergencyStop, 50};
  QuestionStep moved{"motor-moved", Question::TrainMoved, kPersonTimeoutMs};
  LightsStep lights{"light-colors", bench, kPersonTimeoutMs};
  KeyStep keys[kRemoteKeyCount] = {
      {"keys-a-plus", bench, RemoteKey::APlus, kPersonTimeoutMs},
      {"keys-a-stop", bench, RemoteKey::AStop, kNextKeyMs},
      {"keys-a-minus", bench, RemoteKey::AMinus, kNextKeyMs},
      {"keys-b-plus", bench, RemoteKey::BPlus, kNextKeyMs},
      {"keys-b-stop", bench, RemoteKey::BStop, kNextKeyMs},
      {"keys-b-minus", bench, RemoteKey::BMinus, kNextKeyMs},
      {"keys-green", bench, RemoteKey::Green, kNextKeyMs},
  };
  // Where the buttons of the hub test are: for the finger of a child.
  TouchTargetStep touches[4] = {
      {"touch-backward", ui::onDeviceArea(ui::motorButton(0)), kPersonTimeoutMs},
      {"touch-stop", ui::onDeviceArea(ui::motorButton(1)), kNextKeyMs},
      {"touch-forward", ui::onDeviceArea(ui::motorButton(2)), kNextKeyMs},
      {"touch-emergency", ui::kEmergencyButton, kNextKeyMs},
  };
  SwitchOffStep off{"off-hub", bench};
  ReconnectStep back{"off-back", bench, 120000};
  CheckStep stacks{"off-stacks", checkStacks};
  MotorStep update{"update-stop", bench, MotorStep::Kind::Update, 50};
  // During the update, with both devices connected: the lowest value counts.
  CheckStep updateMemory{"update-memory", checkMemory};
  CheckStep updateStacks{"update-stacks", checkStacks};

  Step* const all[24] = {&connect,    &motorFound, &memory,     &hold,    &forward, &backward,
                         &tempo,      &emergency,  &moved,      &lights,  &keys[0], &keys[1],
                         &keys[2],    &keys[3],    &keys[4],    &keys[5], &keys[6], &touches[0],
                         &touches[1], &touches[2], &touches[3], &off,     &back,    &stacks};
  Step* const connectOnly[3] = {&connect, &motorFound, &memory};
  Step* const duringUpdate[6] = {&connect, &motorFound,   &hold,
                                 &update,  &updateMemory, &updateStacks};
};

// The remote control drives the train. The parts of the IDs before the first hyphen are used by
// scripts/hw_check.py as in LegoSteps.
struct RemoteSteps {
  using Kind = RemoteDriveStep::Kind;

  RemoteSteps(LegoTestBench& bench, RemoteBridge& bridge, Pairings& pairings)
      : connect("connect-devices", bench, kSwitchOnMs),
        motorFound("connect-motor", bench),
        hold("hold-train", bench, kReadyMs),
        faster("plus-faster", bench, bridge, Kind::Faster, kPersonTimeoutMs),
        slower("minus-slower", bench, bridge, Kind::Slower, kPersonTimeoutMs),
        reverse("minus-reverse", bench, bridge, Kind::Reverse, kPersonTimeoutMs),
        stop("red-stop", bench, bridge, Kind::Stop, kPersonTimeoutMs),
        limit("limit-keeps", bench, bridge, Kind::Limit, kPersonTimeoutMs),
        green("green-stops", bench, bridge, Kind::Green, kPersonTimeoutMs),
        reversed("wheels-reversed", Question::TrainReversed, kNextKeyMs),
        color("color-same", bridge, kNextKeyMs),
        back("restart-connected", bench, pairings, kSwitchOnMs),
        remembered("restart-settings", bench, pairings, bridge, *store) {}

  ConnectStep connect;
  MotorFoundStep motorFound;
  HoldTrainStep hold;
  RemoteDriveStep faster;
  RemoteDriveStep slower;
  RemoteDriveStep reverse;
  RemoteDriveStep stop;
  RemoteDriveStep limit;
  RemoteDriveStep green;
  QuestionStep reversed;
  SameColorStep color;
  CheckStep memory{"connect-memory", checkMemory};
  ReturnStep back;
  RememberedStep remembered;
  CheckStep restartMemory{"restart-memory", checkMemory};
  CheckStep restartStacks{"restart-stacks", checkStacks};

  // The question about the direction follows right after the wheels have turned both ways.
  Step* const drive[12] = {&connect, &motorFound, &memory, &hold,  &faster, &slower,
                           &reverse, &reversed,   &stop,   &limit, &green,  &color};
  Step* const restart[4] = {&back, &remembered, &restartMemory, &restartStacks};
};

// A tablet drives the train; scripts/play_check.py takes its place.
struct PlaySteps {
  PlaySteps(LegoTestBench& bench, PlayApi& play)
      : hub("connect-hub", bench, kSwitchOnMs),
        motorFound("connect-motor", bench),
        hold("hold-train", bench, kReadyMs),
        drive("web-drive", bench, play),
        leave("web-leave", bench, play),
        program("web-program", bench, play),
        stored("stored-program", bench, play, "hwcheck"),
        button("remote-button", bench, play),
        scene("display-scene", play.scenes()) {}

  HubStep hub;
  MotorFoundStep motorFound;
  HoldTrainStep hold;
  WebDriveStep drive;
  WebDriveStep leave;
  WebDriveStep program;
  WebDriveStep stored;  // ID as in scripts/play_check.py
  ButtonProgramStep button;
  SceneStep scene;
  CheckStep memory{"web-memory", checkMemory};
  CheckStep stacks{"web-stacks", checkStacks};

  Step* const all[11] = {&hub,    &motorFound, &hold,  &drive,  &leave, &program,
                         &stored, &button,     &scene, &memory, &stacks};
};

// --- Touch ------------------------------------------------------------------------------

// Every tap while the device searches for LEGO devices, which is when the radio is busiest.
class SearchingTapStep : public selftest::TapQualityStep {
 public:
  using TapQualityStep::TapQualityStep;

  Status begin(Prompt& prompt, uint32_t nowMs) override {
    if (!lego->startScan()) {
      setDetail("the search does not start");
      return Status::Fail;
    }
    return TapQualityStep::begin(prompt, nowMs);
  }
  Status poll(Prompt& prompt, uint32_t nowMs) override {
    if (!lego->scanning()) lego->startScan();  // ends by itself after a while
    return TapQualityStep::poll(prompt, nowMs);
  }
  void end() override {
    TapQualityStep::end();
    lego->stopScan();
  }
};

// The person says when the cable is out and the device lies on the table. What the board
// measures is recorded.
class UnplugStep : public QuestionStep {
 public:
  UnplugStep() : QuestionStep("battery-unplug", Question::OnBattery, 90000) {}
  Status poll(Prompt& prompt, uint32_t nowMs) override {
    const Status status = QuestionStep::poll(prompt, nowMs);
    if (status == Status::Pass) {
      setDetail("battery %d mA, %d mV, %d %%, USB input %d mV", hal::batteryMilliamperes(),
                hal::batteryMillivolts(), hal::batteryLevel(), hal::usbMillivolts());
    }
    return status;
  }
};

constexpr uint32_t kThirtyTapsMs = 150000;

struct TouchSteps {
  explicit TouchSteps(LoopMonitor& monitor) : loop(monitor) {}

  LoopMonitor& loop;
  selftest::ContactSource& contacts = hal::touchWatch();
  selftest::TapQualityStep idle{"idle-taps",         contacts,     loop, ui::kTapTargets,
                                ui::kTapTargetCount, kThirtyTapsMs};
  SearchingTapStep search{"search-taps",       contacts,     loop, ui::kTapTargets,
                          ui::kTapTargetCount, kThirtyTapsMs};
  UnplugStep unplug;
  selftest::TapQualityStep battery{"battery-taps",      contacts,     loop, ui::kTapTargets,
                                   ui::kTapTargetCount, kThirtyTapsMs};

  QuestionStep better{"feel-better", Question::TouchBetter, kPersonTimeoutMs};

  Step* const quality[3] = {&idle, &search, &better};
  Step* const onBattery[2] = {&unplug, &battery};
};

// --- Sound ------------------------------------------------------------------------------

// The playback task is not among those of checkStacks(): it has only 2 kB from the start.
Status checkSpeakerStack(Step& step) {
  const size_t left = hal::speakerStackLeft();
  step.setDetail("%u bytes left", static_cast<unsigned>(left));
  return passIf(left >= 256);
}

struct SoundSteps {
  explicit SoundSteps(TrainSpeaker& speaker) : horn(speaker), drive(speaker) {}

  HornStep horn;
  QuestionStep heardHorn{"heard-horn", Question::HeardHorn, kPersonTimeoutMs};
  DriveNoiseStep drive;
  QuestionStep heardTrain{"heard-drive", Question::HeardTrain, kPersonTimeoutMs};
  CheckStep memory{"sound-memory", checkMemory};
  CheckStep stack{"sound-stack", checkSpeakerStack};

  Step* const all[6] = {&horn, &heardHorn, &drive, &heardTrain, &memory, &stack};
};

// --- Power ------------------------------------------------------------------------------

constexpr int kBatteryCapacityMah = 500;  // Core2 for AWS

Status checkCable(Step& step) {
  const PowerReading reading = hal::readPower();
  if (reading.source == PowerReading::Source::Unknown) {
    step.setDetail("the board cannot tell");
    return Status::Skip;
  }
  const bool seen = reading.source == PowerReading::Source::External;
  step.setDetail("%s, USB %d mV", seen ? "plugged in" : "NOT seen", hal::usbMillivolts());
  return passIf(seen);
}

// The person moves the cable, the board notices.
class CableStep : public Step {
 public:
  CableStep(const char* id, selftest::Instruction instruction, PowerReading::Source expected)
      : Step(id, 90000), instruction_(instruction), expected_(expected) {}

  bool needsPerson() const override { return true; }
  Status begin(Prompt& prompt, uint32_t nowMs) override {
    prompt.showInstruction(instruction_, 0);
    sinceMs_ = nextMs_ = nowMs;
    return Status::Running;
  }
  Status poll(Prompt&, uint32_t nowMs) override {
    if (static_cast<int32_t>(nowMs - nextMs_) < 0) return Status::Running;
    nextMs_ = nowMs + 200;
    const PowerReading reading = hal::readPower();
    setDetail("USB %d mV, battery %d mV, %d mA", hal::usbMillivolts(), reading.millivolts,
              reading.milliamperes);
    if (reading.source != expected_ || reading.millivolts <= 0) sinceMs_ = nowMs;
    return nowMs - sinceMs_ >= 1000 ? Status::Pass : Status::Running;
  }

 private:
  selftest::Instruction instruction_;
  PowerReading::Source expected_;
  uint32_t sinceMs_ = 0;
  uint32_t nextMs_ = 0;
};

// Average current from the battery with a certain display, optionally with 5 V at the ports. Starts
// again if somebody plugs in the cable or touches a display that looks dead.
class CurrentStep : public Step {
 public:
  // Compared with `reference`, unless nullptr: at least `minSaving` mA less.
  CurrentStep(const char* id, PowerManager& power, DisplayState display, bool portSupply,
              const CurrentStep* reference, int minSaving)
      : Step(id, 120000),
        power_(power),
        display_(display),
        portSupply_(portSupply),
        reference_(reference),
        minSaving_(minSaving) {}

  Status begin(Prompt& prompt, uint32_t nowMs) override {
    average_ = interruptions_ = 0;
    if (portSupply_ && !hal::setPortSupply(true)) {
      setDetail("this board cannot switch it");
      return Status::Skip;
    }
    start(prompt, nowMs);
    return Status::Running;
  }
  Status poll(Prompt& prompt, uint32_t nowMs) override {
    if (static_cast<int32_t>(nowMs - nextMs_) < 0) return Status::Running;
    nextMs_ = nowMs + 100;
    const PowerReading reading = hal::readPower();
    const bool cable = reading.source == PowerReading::Source::External;
    if (paused_) {
      if (cable) pausedMs_ = nowMs;
      if (nowMs - pausedMs_ >= kHintMs) start(prompt, nowMs);
      return Status::Running;
    }
    if (cable || power_.display() != display_) {
      pause(prompt, cable, nowMs);
      return Status::Running;
    }
    if (nowMs - startMs_ < kSettleMs) return Status::Running;
    sum_ -= reading.milliamperes;
    ++count_;
    if (nowMs - startMs_ < kSettleMs + kMeasureMs) return Status::Running;
    return judge();
  }
  void end() override {
    if (portSupply_) hal::setPortSupply(false);
    power_.release();
  }

 private:
  static constexpr uint32_t kSettleMs = 3000;
  static constexpr uint32_t kMeasureMs = 15000;
  static constexpr uint32_t kHintMs = 4000;  // time to read, and for the hand to leave

  void start(Prompt& prompt, uint32_t nowMs) {
    prompt.showInstruction(selftest::Instruction::Measuring, 0);
    paused_ = false;
    sum_ = count_ = 0;
    power_.force(display_, true);
    startMs_ = nextMs_ = nowMs;
  }
  // With a bright display, so that the person can read what to do.
  void pause(Prompt& prompt, bool cable, uint32_t nowMs) {
    prompt.showInstruction(
        cable ? selftest::Instruction::UnplugCable : selftest::Instruction::Measuring, 0);
    paused_ = true;
    pausedMs_ = nowMs;
    ++interruptions_;
    power_.release();
    setDetail(cable ? "the cable was plugged in" : "the display was touched");
  }

  Status judge() {
    average_ = sum_ / count_;
    if (sum_ == 0) {
      setDetail("the board does not measure it");
      return Status::Skip;
    }
    if (average_ <= 0) {
      setDetail("%d mA, but the battery should supply the board", average_);
      return Status::Fail;
    }
    const int tenths = kBatteryCapacityMah * 10 / average_;
    if (!reference_ || reference_->average_ <= 0) {
      setDetail("%d mA, %d.%d h, %d x interrupted", average_, tenths / 10, tenths % 10,
                interruptions_);
      return Status::Pass;
    }
    const int saving = reference_->average_ - average_;
    setDetail("%d mA, %d.%d h, %d mA less than %s, %d x interrupted", average_, tenths / 10,
              tenths % 10, saving, reference_->id(), interruptions_);
    return passIf(saving >= minSaving_);
  }

  PowerManager& power_;
  DisplayState display_;
  bool portSupply_;
  const CurrentStep* reference_;
  int minSaving_;
  int average_ = 0;  // mA from the battery, positive
  int sum_ = 0;
  int count_ = 0;
  int interruptions_ = 0;
  bool paused_ = false;
  uint32_t pausedMs_ = 0;
  uint32_t startMs_ = 0;
  uint32_t nextMs_ = 0;
};

// The display turns off; a tap turns it on and must not reach the user interface. Only on battery,
// so it waits until the cable is out.
class WakeStep : public Step {
 public:
  WakeStep(const char* id, PowerManager& power) : Step(id, 90000), power_(power) {}

  bool needsPerson() const override { return true; }
  Status begin(Prompt& prompt, uint32_t nowMs) override {
    if (!prompt.hasTouch()) {
      setDetail("no touch panel");
      return Status::Skip;
    }
    announce(prompt, nowMs);
    return Status::Running;
  }
  Status poll(Prompt& prompt, uint32_t nowMs) override {
    selftest::Point point;
    if (phase_ != Phase::Awake && cablePlugged(nowMs)) {
      if (phase_ != Phase::Cable) {
        phase_ = Phase::Cable;
        power_.release();
        prompt.showInstruction(selftest::Instruction::UnplugCable, 0);
        setDetail("the cable was plugged in");
      }
      return Status::Running;
    }
    switch (phase_) {
      case Phase::Cable:
        announce(prompt, nowMs);
        return Status::Running;
      case Phase::Announced:
        if (nowMs - phaseMs_ < 4000) return Status::Running;
        prompt.takeTouch(point);  // before it was dark
        power_.force(DisplayState::Off, true);
        phase_ = Phase::Dark;
        setDetail("no touch noticed");
        return Status::Running;
      case Phase::Dark:
        if (power_.display() == DisplayState::Off) return Status::Running;
        phase_ = Phase::Awake;
        phaseMs_ = nowMs;
        return Status::Running;
      case Phase::Awake:
        if (prompt.takeTouch(point)) {
          setDetail("the touch at %d,%d also reached the screen", point.x, point.y);
          return Status::Fail;
        }
        if (nowMs - phaseMs_ < 400) return Status::Running;
        setDetail("display on, touch not passed on");
        return Status::Pass;
    }
    return Status::Fail;
  }
  void end() override { power_.release(); }

 private:
  enum class Phase : uint8_t { Cable, Announced, Dark, Awake };

  void announce(Prompt& prompt, uint32_t nowMs) {
    prompt.showInstruction(selftest::Instruction::DarkTap, 0);
    phase_ = Phase::Announced;
    phaseMs_ = nowMs;
  }
  bool cablePlugged(uint32_t nowMs) {
    if (static_cast<int32_t>(nowMs - nextMs_) >= 0) {
      nextMs_ = nowMs + 200;
      cable_ = hal::readPower().source == PowerReading::Source::External;
    }
    return cable_;
  }

  PowerManager& power_;
  Phase phase_ = Phase::Announced;
  uint32_t phaseMs_ = 0;
  uint32_t nextMs_ = 0;
  bool cable_ = false;
};

struct PowerSteps {
  explicit PowerSteps(PowerManager& manager) : power(manager) {}

  PowerManager& power;
  CheckStep cable{"cable-seen", checkCable};
  CableStep out{"cable-out", selftest::Instruction::UnplugCable, PowerReading::Source::Battery};
  CurrentStep bright{"current-bright", power, DisplayState::Bright, false, nullptr, 0};
  CurrentStep dim{"current-dim", power, DisplayState::Dim, false, &bright, 0};
  CurrentStep dark{"current-dark", power, DisplayState::Off, false, &bright, 10};
  // Recorded only: whether it pays to keep the ports without supply.
  CurrentStep ports{"current-ports", power, DisplayState::Off, true, &dark, -1000};
  WakeStep wake{"wake-touch", power};
  CableStep in{"cable-in", selftest::Instruction::PlugCable, PowerReading::Source::External};

  Step* const all[8] = {&cable, &out, &bright, &dim, &dark, &ports, &wake, &in};
};

struct LedSteps {
  explicit LedSteps(LedBar& bar) : output(bar), seen(bar, kPersonTimeoutMs) {}

  LedOutputStep output;
  SeenLedsStep seen;
  CheckStep memory{"leds-memory", checkMemory};

  Step* const all[3] = {&output, &seen, &memory};
};

template <size_t Count>
selftest::Suite suiteOf(const char* name, Step* const (&list)[Count]) {
  static_assert(Count <= selftest::Runner::kMaxSteps, "raise Runner::kMaxSteps");
  return {name, list, Count};
}

}  // namespace

selftest::Runner& hardwareTestRunner(selftest::Prompt& prompt, AppEventQueue& queue,
                                     EspNetwork& espNetwork, KeyValueStore& keyValueStore,
                                     LegoAdapter& legoAdapter, DeviceRegistry& registry,
                                     RemoteBridge& bridge, Pairings& pairings, PlayApi& play,
                                     TrainSpeaker* speaker, LedBar* leds, LoopMonitor& loopMonitor,
                                     PowerManager& power) {
  network = &espNetwork;
  store = &keyValueStore;
  lego = &legoAdapter;
  queueStep.setQueue(queue);
  static LegoSteps* const created = createLarge<LegoSteps>(legoAdapter, registry);
  static TouchSteps* const touchCreated = createLarge<TouchSteps>(loopMonitor);
  static PowerSteps* const powerSteps = createLarge<PowerSteps>(power);
  if (!created || !touchCreated || !powerSteps)
    abort();  // at the start, nothing works without memory
  const LegoSteps& legoSteps = *created;
  static RemoteSteps* const remoteSteps =
      createLarge<RemoteSteps>(created->bench, bridge, pairings);
  static PlaySteps* const playSteps = createLarge<PlaySteps>(created->bench, play);
  if (!remoteSteps || !playSteps) abort();
  const TouchSteps& touchSteps = *touchCreated;
  static SoundSteps* const soundSteps = speaker ? createLarge<SoundSteps>(*speaker) : nullptr;
  static LedSteps* const ledSteps = leds ? createLarge<LedSteps>(*leds) : nullptr;
  // The first two have a button, see Ui::kDeviceSuite and Ui::kLegoSuite.
  static const selftest::Suite suites[] = {
      suiteOf("device", steps),
      suiteOf("lego", legoSteps.all),
      suiteOf("lego-connect", legoSteps.connectOnly),
      suiteOf("lego-update", legoSteps.duringUpdate),
      suiteOf("remote", remoteSteps->drive),
      suiteOf("remote-restart", remoteSteps->restart),
      suiteOf("touch-quality", touchSteps.quality),
      suiteOf("touch-battery", touchSteps.onBattery),
      suiteOf("play", playSteps->all),
      soundSteps ? suiteOf("sound", soundSteps->all) : selftest::Suite{"sound", nullptr, 0},
      suiteOf("power", powerSteps->all),
      ledSteps ? suiteOf("leds", ledSteps->all) : selftest::Suite{"leds", nullptr, 0},
  };
  static selftest::Runner runner(suites, sizeof(suites) / sizeof(suites[0]), prompt);
  return runner;
}

void hardwareTestOnEvent(const AppEvent& event) { queueStep.onEvent(event); }

void hardwareTestOnTick() { tickRateStep.onTick(); }

}  // namespace lpu
