// Serves the web interface. Replaces serveStatic() of the web server, which looks for every file in
// the file system and needs so much memory for six files at once that hardly any is left.
#pragma once

#if defined(ESP_PLATFORM)

#include <ESPAsyncWebServer.h>

#include "net/web_file.h"

namespace lpu {

class WebFiles : public AsyncWebHandler {
 public:
  // Reads all files into PSRAM. Before the server starts. A new file system restarts the device.
  void load();

  // Web server task.
  bool canHandle(AsyncWebServerRequest* request) const override;
  void handleRequest(AsyncWebServerRequest* request) override;

 private:
  void loadFolder(const char* folder, int depth);

  WebFileList files_;
  WebFileTurn turn_;
};

}  // namespace lpu

#endif  // ESP_PLATFORM
