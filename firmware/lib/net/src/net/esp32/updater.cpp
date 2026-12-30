#include "net/esp32/updater.h"

#if defined(ESP_PLATFORM)

#include <ArduinoOTA.h>
#include <LittleFS.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_bt.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <cstring>

#include "core/log.h"

// Tells the Arduino core not to confirm a new firmware by itself at start.
extern "C" bool verifyRollbackLater() { return true; }

namespace lpu {

namespace {

constexpr char kTag[] = "update";
constexpr char kKeyTestRollback[] = "test_rollback";
constexpr int kAppLoopTimeoutMs = 3000;  // less than the task watchdog of the web server, 5 s
constexpr int32_t kUploadIdleMs = 20000;
// Data that trickles in over a bad connection must not block the device for ever.
constexpr int32_t kUploadMaxMs = 300000;
// If even the upload task does not let go of the upload, only a restart helps.
constexpr int32_t kHangMs = 30000;
constexpr int kOtaTimeoutMs = 3000;         // default 1 s, too short for a weak signal
constexpr uint32_t kRestartDelayMs = 1500;  // time for the HTTP response and the display

esp_timer_handle_t watchdog = nullptr;

// With power saving the radio sleeps between two beacons, and every few packets wait for
// the next one. Not possible while Bluetooth is on: both share the radio.
void setWifiPowerSaving(bool on) {
  if (on || esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_ENABLED) WiFi.setSleep(on);
}

// The app loop decides first; this only fires if it hangs.
void onWatchdog(void*) { esp_ota_mark_app_invalid_rollback_and_reboot(); }

void startWatchdog() {
  esp_timer_create_args_t args = {};
  args.callback = onWatchdog;
  args.name = "probation";
  if (esp_timer_create(&args, &watchdog) == ESP_OK) {
    esp_timer_start_once(watchdog, (UpdateGuard::kTimeoutMs + 30000) * 1000ULL);
  }
}

}  // namespace

const char* Updater::runningPartition() {
  const esp_partition_t* partition = esp_ota_get_running_partition();
  return partition ? partition->label : "";
}

void Updater::begin(uint32_t nowMs) {
  esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
  const bool onProbation =
      esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
      state == ESP_OTA_IMG_PENDING_VERIFY;
  if (onProbation) startWatchdog();

  // Self-test of the rollback: a restart without confirmation is what a crash looks like
  // to the bootloader.
  if (store_.remove(kKeyTestRollback) && onProbation) {
    LOG_W(kTag, "failing on purpose to test the rollback");
    esp_restart();
  }

  guard_.begin(runningPartition(), onProbation, nowMs);
  LOG_I(kTag, "running from %s, last update: %s", runningPartition(),
        outcomeName(guard_.outcome()));
}

void Updater::beginArduinoOta(const char* password) {
  ArduinoOTA.setMdnsEnabled(false);  // announced together with the other services
  ArduinoOTA.setRebootOnSuccess(false);
  ArduinoOTA.setPassword(password);
  // All callbacks run inside ArduinoOTA.handle(), that is in the app loop, which is
  // blocked until the update is through.
  ArduinoOTA.onStart([this] {
    otaRunning_ = true;
    firmware_ = ArduinoOTA.getCommand() == U_FLASH;
    testRollback_ = false;
    if (!firmware_) LittleFS.end();
    begun("ArduinoOTA", 0);
  });
  ArduinoOTA.onProgress([this](unsigned int done, unsigned int total) {
    const int percent = total ? static_cast<int>(uint64_t{done} * 100 / total) : 0;
    receivedBytes_ = done;
    percent_ = percent;
    if (static_cast<int32_t>(millis() - startMs_) >= kUploadMaxMs && Update.isRunning()) {
      LOG_E(kTag, "ArduinoOTA too slow, giving up");
      Update.abort();  // ends the loop inside handle()
      return;
    }
    if (percent == reportedPercent_) return;
    reportedPercent_ = percent;
    logProgress(percent);
    if (listener_) listener_->onUpdateProgress(percent);
  });
  ArduinoOTA.onEnd([this] { phase_ = Phase::Installed; });
  ArduinoOTA.onError([this](ota_error_t error) {
    if (error == OTA_AUTH_ERROR) {
      LOG_W(kTag, "ArduinoOTA: wrong password");
      return;
    }
    LOG_E(kTag, "ArduinoOTA failed (%d): %s", static_cast<int>(error), Update.errorString());
    if (otaRunning_) phase_ = Phase::Failed;
  });
  ArduinoOTA.setTimeout(kOtaTimeoutMs);
  ArduinoOTA.begin();
}

void Updater::update(uint32_t nowMs, WifiMode mode) {
  if (restartMs_ != 0) {
    if (static_cast<int32_t>(nowMs - restartMs_) >= 0) esp_restart();
    return;
  }

  switch (guard_.update(nowMs, mode)) {
    case UpdateGuard::Action::Confirm:
      esp_ota_mark_app_valid_cancel_rollback();
      if (watchdog) esp_timer_stop(watchdog);
      LOG_I(kTag, "new firmware confirmed");
      break;
    case UpdateGuard::Action::Rollback:
      LOG_E(kTag, "no network with the new firmware, going back to the previous one");
      esp_ota_mark_app_invalid_rollback_and_reboot();
      LOG_E(kTag, "no previous firmware to go back to");
      break;
    case UpdateGuard::Action::None:
      break;
  }

  pollArduinoOta();
  checkUpload();

  const Phase phase = phase_;
  if (phase == Phase::Idle) return;
  if (reported_ == Phase::Idle && !otaRunning_) begun("upload", expectedSize_);
  prepared_ = true;
  reported_ = phase;
  if (phase == Phase::Receiving) {
    const int percent = percent_;
    if (percent != reportedPercent_) {
      reportedPercent_ = percent;
      logProgress(percent);
      if (listener_) listener_->onUpdateProgress(percent);
    }
    return;
  }

  if (phase == Phase::Installed) {
    LOG_I(kTag, "%s installed, restarting", firmware_ ? "firmware" : "file system");
    prepareRestart(nowMs, mode);
  } else {
    LittleFS.begin(false);  // may have been released for the update
    setWifiPowerSaving(true);
    LOG_W(kTag, "ended after %u kB in %u s", static_cast<unsigned>(receivedBytes_ / 1024),
          static_cast<unsigned>((millis() - startMs_) / 1000));
  }
  if (listener_) listener_->onUpdateEnd(phase == Phase::Installed);
  reported_ = Phase::Idle;
  reportedPercent_ = -1;
  otaRunning_ = false;
  if (phase == Phase::Failed) phase_ = Phase::Idle;  // ready for the next attempt
}

// Blocks while it receives an update.
void Updater::pollArduinoOta() {
  Phase expected = Phase::Idle;
  if (!phase_.compare_exchange_strong(expected, Phase::ArduinoOta)) return;
  ArduinoOTA.handle();
  if (phase_ == Phase::ArduinoOta) phase_ = otaRunning_ ? Phase::Failed : Phase::Idle;
}

int Updater::progress() const {
  return phase_ == Phase::Receiving || phase_ == Phase::Installed || otaRunning_ ? percent_.load()
                                                                                 : -1;
}

void Updater::begun(const char* way, size_t size) {
  startMs_ = millis();
  receivedBytes_ = 0;
  percent_ = 0;
  loggedPercent_ = 0;
  setWifiPowerSaving(false);
  LOG_I(kTag, "%s started, %u kB, signal %d dBm", way, static_cast<unsigned>(size / 1024),
        static_cast<int>(WiFi.RSSI()));
  if (listener_) listener_->onUpdateStart();
}

void Updater::logProgress(int percent) {
  if (percent < loggedPercent_ + 10) return;
  loggedPercent_ = percent;
  const uint32_t elapsedMs = millis() - startMs_;
  LOG_I(kTag, "%d %%, %u kB/s, signal %d dBm", percent,
        static_cast<unsigned>(receivedBytes_ / (elapsedMs ? elapsedMs : 1)),
        static_cast<int>(WiFi.RSSI()));
}

// Frees the device in every case: no data, too little data, or a hanging upload task.
void Updater::checkUpload() {
  // reported_: startMs_ belongs to this upload.
  if (phase_ != Phase::Receiving || reported_ != Phase::Receiving) return;
  // Signed: the web server may store a newer time than the one read here.
  const auto idleMs = [this] { return static_cast<int32_t>(millis() - lastDataMs_); };
  const auto totalMs = [this] { return static_cast<int32_t>(millis() - startMs_); };
  if (idleMs() < kUploadIdleMs && totalMs() < kUploadMaxMs) return;

  std::unique_lock<std::mutex> lock(uploadMutex_, std::try_to_lock);
  if (!lock.owns_lock()) {
    // Busy is fine for a moment. The lock is free between two parts of the file.
    if (idleMs() >= kUploadIdleMs + kHangMs || totalMs() >= kUploadMaxMs + kHangMs) {
      LOG_E(kTag, "upload task hangs, restarting");
      vTaskDelay(pdMS_TO_TICKS(200));  // let the serial port finish
      esp_restart();
    }
    return;
  }
  if (phase_ != Phase::Receiving) return;
  const bool idle = idleMs() >= kUploadIdleMs;
  if (!idle && totalMs() < kUploadMaxMs) return;
  cancelled_ = true;
  failWeb(idle ? "no data received" : "connection too slow");
}

void Updater::prepareRestart(uint32_t nowMs, WifiMode mode) {
  if (firmware_) {
    const esp_partition_t* next = esp_ota_get_boot_partition();
    if (next) guard_.expect(next->label, mode == WifiMode::AccessPoint);
    if (testRollback_) store_.putString(kKeyTestRollback, "1");
  }
  restartMs_ = nowMs + kRestartDelayMs;
  if (restartMs_ == 0) restartMs_ = 1;
}

bool Updater::webBegin(size_t expectedSize) {
  std::lock_guard<std::mutex> lock(uploadMutex_);
  // ArduinoOTA takes its turn in every tick; only give up if it really has an update.
  for (int waitedMs = 0;; waitedMs += 10) {
    Phase expected = Phase::Idle;
    if (phase_.compare_exchange_strong(expected, Phase::Receiving)) break;
    if (expected != Phase::ArduinoOta || otaRunning_ || waitedMs >= kAppLoopTimeoutMs) return false;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  lastDataMs_ = millis();
  prepared_ = false;
  cancelled_ = false;
  headerLength_ = written_ = 0;
  expectedSize_ = expectedSize;
  opened_ = false;
  error_ = "";
  percent_ = 0;
  return true;
}

void Updater::failWeb(const char* error) {
  error_ = error;
  if (opened_) Update.abort();
  opened_ = false;
  LOG_E(kTag, "upload failed: %s", error);
  phase_ = Phase::Failed;
}

// Motors must stand still before the first write: flash access slows down everything else.
bool Updater::waitForAppLoop() {
  for (int waitedMs = 0; !prepared_; waitedMs += 10) {
    if (waitedMs >= kAppLoopTimeoutMs) return false;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return true;
}

bool Updater::openImage() {
  const ImageType type = detectImageType(header_, headerLength_);
  if (type == ImageType::Unknown) {
    failWeb("neither firmware nor file system image");
    return false;
  }
  if (!waitForAppLoop()) {
    failWeb("device is busy, motors not confirmed as stopped");
    return false;
  }
  firmware_ = type == ImageType::Firmware;
  if (!firmware_) LittleFS.end();
  LOG_I(kTag, "receiving %s by upload", firmware_ ? "firmware" : "file system");
  if (!Update.begin(UPDATE_SIZE_UNKNOWN, firmware_ ? U_FLASH : U_FLASHFS)) {
    failWeb(Update.errorString());
    return false;
  }
  opened_ = true;
  if (Update.write(header_, headerLength_) != headerLength_) {
    failWeb(Update.errorString());
    return false;
  }
  return true;
}

bool Updater::webWrite(uint8_t* data, size_t length) {
  std::lock_guard<std::mutex> lock(uploadMutex_);
  if (error_[0]) return false;
  lastDataMs_ = millis();
  written_ += length;
  receivedBytes_ = written_;
  if (!opened_) {
    const size_t missing = kImageHeaderSize - headerLength_;
    const size_t taken = length < missing ? length : missing;
    memcpy(header_ + headerLength_, data, taken);
    headerLength_ += taken;
    data += taken;
    length -= taken;
    if (headerLength_ < kImageHeaderSize) return true;
    if (!openImage()) return false;
  }
  if (length > 0 && Update.write(data, length) != length) {
    failWeb(Update.errorString());
    return false;
  }
  setProgress(written_, expectedSize_);
  lastDataMs_ = millis();  // writing takes time, too
  return true;
}

void Updater::setProgress(size_t done, size_t total) {
  const int percent = total ? static_cast<int>(uint64_t{done} * 100 / total) : 0;
  percent_ = percent > 100 ? 100 : percent;
}

bool Updater::webEnd(bool testRollback) {
  std::lock_guard<std::mutex> lock(uploadMutex_);
  if (error_[0]) return false;
  if (!opened_) {
    failWeb("file too short");
    return false;
  }
  // Verifies the checksum of a firmware image and makes it the one to start.
  if (!Update.end(true)) {
    failWeb(Update.errorString());
    return false;
  }
  opened_ = false;
  testRollback_ = testRollback;
  phase_ = Phase::Installed;
  return true;
}

void Updater::webAbort() {
  std::lock_guard<std::mutex> lock(uploadMutex_);
  if (!error_[0]) failWeb("connection lost");
}

}  // namespace lpu

#endif  // ESP_PLATFORM
