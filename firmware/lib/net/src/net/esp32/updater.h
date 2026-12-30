// Installs updates that arrive through ArduinoOTA or /update, and takes them back if the
// new firmware does not work.
#pragma once

#if defined(ESP_PLATFORM)

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include "net/image_type.h"
#include "net/update_guard.h"
#include "storage/key_value_store.h"

namespace lpu {

// Told about updates in the app loop, also while ArduinoOTA blocks it.
class UpdateListener {
 public:
  virtual ~UpdateListener() = default;
  // Must stop motors and BLE scans; both disturb the update or are disturbed by it.
  virtual void onUpdateStart() = 0;
  virtual void onUpdateProgress(int percent) = 0;
  // After a success the device restarts within two seconds.
  virtual void onUpdateEnd(bool success) = 0;
};

class Updater {
 public:
  explicit Updater(KeyValueStore& store) : store_(store), guard_(store) {}

  // First thing at start: from here on a firmware on probation is taken back even if the
  // app loop hangs.
  void begin(uint32_t nowMs);

  // Once the network is up.
  void beginArduinoOta(const char* password);

  void setListener(UpdateListener& listener) { listener_ = &listener; }

  // App loop.
  void update(uint32_t nowMs, WifiMode mode);

  // 0 to 100 while an update is being received or installed, otherwise -1.
  int progress() const;
  UpdateGuard::Outcome lastUpdate() const { return guard_.outcome(); }
  static const char* runningPartition();

  // For the web server, called in its task. One upload at a time; `write` collects the
  // first bytes to recognize the kind of image. They return false after an error.
  bool webBegin(size_t expectedSize);
  bool webWrite(uint8_t* data, size_t length);
  // `testRollback`: the new firmware fails on purpose at its first start.
  bool webEnd(bool testRollback);
  void webAbort();
  // The app loop has ended the upload; the rest of the request is of no use.
  bool webCancelled() const { return cancelled_; }
  const char* webError() const { return error_; }

 private:
  enum class Phase : uint8_t {
    Idle,
    ArduinoOta,  // ArduinoOTA.handle() is running, usually only for a moment
    Receiving,   // upload to the web server
    Failed,
    Installed,
  };

  void pollArduinoOta();
  void checkUpload();
  void begun(const char* way, size_t size);
  void logProgress(int percent);
  bool openImage();
  bool waitForAppLoop();
  void setProgress(size_t done, size_t total);
  void failWeb(const char* error);
  void prepareRestart(uint32_t nowMs, WifiMode mode);

  KeyValueStore& store_;
  UpdateGuard guard_;
  UpdateListener* listener_ = nullptr;

  // Shared between the web server task and the app loop. Whoever takes phase_ out of Idle
  // owns the Update library and the fields below.
  std::atomic<Phase> phase_{Phase::Idle};
  std::atomic<int> percent_{0};
  std::atomic<uint32_t> lastDataMs_{0};
  std::atomic<uint32_t> receivedBytes_{0};
  std::atomic<bool> cancelled_{false};
  std::atomic<bool> otaRunning_{false};
  std::atomic<bool> prepared_{false};  // the listener knows about the update

  // State of an upload. Held by the web server task while it works on one; the app loop
  // only tries to take it, to end an upload that has stalled.
  std::mutex uploadMutex_;
  uint8_t header_[kImageHeaderSize] = {};
  size_t headerLength_ = 0;
  size_t written_ = 0;
  size_t expectedSize_ = 0;
  bool opened_ = false;
  const char* error_ = "";

  // Written before phase_ becomes Installed, read afterwards.
  bool firmware_ = false;
  bool testRollback_ = false;

  // App loop only.
  Phase reported_ = Phase::Idle;
  int reportedPercent_ = -1;
  int loggedPercent_ = 0;
  uint32_t startMs_ = 0;
  uint32_t restartMs_ = 0;
};

}  // namespace lpu

#endif  // ESP_PLATFORM
