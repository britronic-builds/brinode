// HTTP server: /diag, /update, /api/info, /api/selftest, log stream on /ws/log, messages of the
// editors on /ws, and the web interface from the file system.
#pragma once

#if defined(ESP_PLATFORM)

#include <ESPAsyncWebServer.h>

#include "core/app_event.h"
#include "net/device_info.h"
#include "net/esp32/api_socket.h"
#include "net/esp32/updater.h"
#include "net/esp32/web_files.h"
#include "net/log_cursor.h"
#include "net/shared_text.h"

namespace lpu {

class WebServer {
 public:
  static constexpr uint16_t kPort = 80;

  explicit WebServer(Updater& updater) : updater_(updater) {}

  // Who answers on /ws; before begin().
  void setMessageListener(MessageListener& listener) { messageListener_ = &listener; }
  MessageChannel& messageChannel() { return apiSocket_; }

  // `updatePassword` must stay valid.
  void begin(AppEventQueue& queue, const char* updatePassword);

  // App loop.
  void onEvent(const AppEvent& event);
  void update();
  void setInfo(const DeviceInfo& info) {
    info_.write([&](char* out, size_t size) { return formatDeviceInfo(info, out, size); });
  }
  // `write` fills the report, see SharedText::write().
  template <typename Write>
  void setSelfTestReport(Write write) {
    selfTestReport_.write(write);
  }

 private:
  static constexpr size_t kMaxLogViewers = 3;
  static constexpr int kLinesPerUpdate = 8;
  static constexpr uint16_t kLogViewerJoined = 1;  // event code; value: WebSocket client ID

  // Web server task.
  void addPages();
  void addUpdate();
  void addLogStream(AppEventQueue& queue);
  bool isAuthorized(AsyncWebServerRequest* request) const;
  void onUpload(AsyncWebServerRequest* request, size_t index, uint8_t* data, size_t length);
  void onUploadDone(AsyncWebServerRequest* request);

  // App loop.
  void releaseViewers();

  Updater& updater_;
  const char* updatePassword_ = "";
  AsyncWebServer server_{kPort};
  AsyncWebSocket logSocket_{"/ws/log"};
  ApiSocket apiSocket_;
  WebFiles webFiles_;
  MessageListener* messageListener_ = nullptr;
  SharedText<kDeviceInfoJsonSize> info_;
  SharedText<4096> selfTestReport_;

  // Request that owns the running upload; web server task only.
  AsyncWebServerRequest* uploader_ = nullptr;

  // App loop only.
  struct LogViewer {
    uint32_t id = 0;  // 0: free
    LogCursor cursor;
  };
  LogViewer viewers_[kMaxLogViewers];
};

}  // namespace lpu

#endif  // ESP_PLATFORM
