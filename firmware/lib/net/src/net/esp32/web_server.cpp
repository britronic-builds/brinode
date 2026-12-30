#include "net/esp32/web_server.h"

#if defined(ESP_PLATFORM)

#include "core/log.h"
#include "net/esp32/pages.h"
#include "net/same_origin.h"

namespace lpu {

namespace {
constexpr char kTag[] = "web";
constexpr uint32_t kKeepAliveMs = 5000;
constexpr uint8_t kKeepAliveProbes = 4;
}  // namespace

void WebServer::begin(AppEventQueue& queue, const char* updatePassword) {
  updatePassword_ = updatePassword;
  addLogStream(queue);
  if (messageListener_) apiSocket_.begin(server_, *messageListener_);
  addUpdate();
  addPages();
  server_.begin();
}

void WebServer::addPages() {
  server_.on("/diag", HTTP_GET, [](AsyncWebServerRequest* request) {
    request->send(200, "text/html; charset=utf-8", kDiagPage);
  });
  server_.on("/api/info", HTTP_GET, [this](AsyncWebServerRequest* request) {
    String copy;
    info_.read([&](const char* text, size_t length) { copy = String(text, length); });
    request->send(200, "application/json", copy);
  });
  server_.on("/api/selftest", HTTP_GET, [this](AsyncWebServerRequest* request) {
    String copy;
    selfTestReport_.read([&](const char* text, size_t length) { copy = String(text, length); });
    request->send(200, "text/plain; charset=utf-8", copy);
  });
  // Last, because it accepts every path.
  webFiles_.load();
  server_.addHandler(&webFiles_);
  server_.onNotFound([](AsyncWebServerRequest* request) {
    if (request->url() == "/") {
      request->redirect("/diag");  // no web interface installed
    } else {
      request->send(404, "text/plain", "not found");
    }
  });
}

bool WebServer::isAuthorized(AsyncWebServerRequest* request) const {
  return request->authenticate(kUpdateUser, updatePassword_);
}

void WebServer::addUpdate() {
  server_.on("/update", HTTP_GET, [this](AsyncWebServerRequest* request) {
    if (!isAuthorized(request)) return request->requestAuthentication();
    request->send(200, "text/html; charset=utf-8", kUpdatePage);
  });
  server_.on(
      "/update", HTTP_POST, [this](AsyncWebServerRequest* request) { onUploadDone(request); },
      [this](AsyncWebServerRequest* request, const String&, size_t index, uint8_t* data,
             size_t length, bool) { onUpload(request, index, data, length); });
}

// Parts of the uploaded file. The server reads a request to its end before it can answer,
// so parts of a rejected upload keep coming and are ignored here.
void WebServer::onUpload(AsyncWebServerRequest* request, size_t index, uint8_t* data,
                         size_t length) {
  if (index == 0 && uploader_ != request) {
    if (!isAuthorized(request) ||
        !isSameOrigin(request->header("Origin").c_str(), request->host().c_str())) {
      return;
    }
    if (!updater_.webBegin(request->contentLength())) return;
    uploader_ = request;
    // AsyncTCP 3.6.1 compares two clock readings of different tasks for its receive timeout.
    // Under load the difference can wrap around and close a healthy connection. Updater
    // watches for missing data instead, and keep-alive finds a sender that has vanished.
    request->client()->setRxTimeout(0);
    request->client()->setKeepAlive(kKeepAliveMs, kKeepAliveProbes);
    request->onDisconnect([this, request] {
      if (uploader_ != request) return;
      uploader_ = nullptr;
      updater_.webAbort();
    });
  }
  if (uploader_ != request || length == 0) return;
  // Otherwise a slow sender would keep the radio busy with data that nobody wants.
  if (!updater_.webWrite(data, length) && updater_.webCancelled()) request->abort();
}

void WebServer::onUploadDone(AsyncWebServerRequest* request) {
  if (!isAuthorized(request)) {
    LOG_W(kTag, "upload rejected: wrong password");
    return request->requestAuthentication();
  }
  if (!isSameOrigin(request->header("Origin").c_str(), request->host().c_str())) {
    return request->send(403, "text/plain", "request from another web site");
  }
  if (uploader_ != request) {
    return request->send(409, "text/plain", "no file, or another update is running");
  }
  uploader_ = nullptr;
  const bool testRollback =
      request->hasParam("test") && request->getParam("test")->value() == "rollback";
  if (updater_.webEnd(testRollback)) {
    request->send(200, "text/plain", "installed, restarting");
  } else {
    request->send(400, "text/plain", updater_.webError());
  }
}

void WebServer::addLogStream(AppEventQueue& queue) {
  logSocket_.handleHandshake(
      [this](AsyncWebServerRequest*) { return logSocket_.count() < kMaxLogViewers; });
  logSocket_.onEvent([&queue](AsyncWebSocket*, AsyncWebSocketClient* client, AwsEventType type,
                              void*, uint8_t*, size_t) {
    if (type != WS_EVT_CONNECT) return;  // update() notices who has left
    AppEvent event;
    event.target = AppEvent::Target::Net;
    event.code = kLogViewerJoined;
    event.value = client->id();
    // Without the event the viewer would never see a line. /diag connects again.
    if (!queue.push(event)) client->close();
  });
  server_.addHandler(&logSocket_);
}

void WebServer::onEvent(const AppEvent& event) {
  if (event.code != kLogViewerJoined) return;
  releaseViewers();
  for (LogViewer& viewer : viewers_) {
    if (viewer.id != 0) continue;
    viewer.id = event.value;
    viewer.cursor.rewind();
    return;
  }
}

void WebServer::releaseViewers() {
  for (LogViewer& viewer : viewers_) {
    if (viewer.id != 0 && !logSocket_.hasClient(viewer.id)) viewer.id = 0;
  }
}

void WebServer::update() {
  apiSocket_.update();
  releaseViewers();
  char line[kLogLineSize];
  for (LogViewer& viewer : viewers_) {
    for (int i = 0; i < kLinesPerUpdate && viewer.id != 0; ++i) {
      if (!logSocket_.availableForWrite(viewer.id)) break;
      const size_t length = viewer.cursor.next(line, sizeof(line));
      if (length == 0) break;
      logSocket_.text(viewer.id, line, length);
    }
  }
  logSocket_.cleanupClients(kMaxLogViewers);
}

}  // namespace lpu

#endif  // ESP_PLATFORM
