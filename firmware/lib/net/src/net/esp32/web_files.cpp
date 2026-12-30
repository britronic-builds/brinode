#include "net/esp32/web_files.h"

#if defined(ESP_PLATFORM)

#include <LittleFS.h>
#include <esp_heap_caps.h>

#include <memory>
#include <new>

#include "core/log.h"

namespace lpu {

namespace {

constexpr char kTag[] = "web";
constexpr char kFolder[] = "/www";
constexpr int kMaxDepth = 4;  // folders in folders

// One file on its way from the file system to a browser. Lives as long as its response, so whatever
// ends the connection also closes the file and lets the next one through.
struct Transfer {
  Transfer(WebFileTurn& turn, const WebFile& source) : turn(turn), source(source) {}
  ~Transfer() {
    if (file) file.close();
    turn.release(this);
  }
  Transfer(const Transfer&) = delete;
  Transfer& operator=(const Transfer&) = delete;

  size_t fill(uint8_t* out, size_t size) {
    if (!turn.take(this)) return RESPONSE_TRY_AGAIN;  // asks again twice a second
    if (!file)
      file = LittleFS.open(String(kFolder) + source.path + (source.gzip ? ".gz" : ""), "r");
    return file ? file.read(out, size) : 0;
  }

  WebFileTurn& turn;
  const WebFile& source;
  File file;
};

// Changes with the content: the checksum at the end of a gzip file, otherwise size and time.
uint32_t tagOf(File& file) {
  uint32_t value = static_cast<uint32_t>(file.getLastWrite()) ^ file.size();
  if (String(file.name()).endsWith(".gz") && file.size() >= 8 && file.seek(file.size() - 8)) {
    file.read(reinterpret_cast<uint8_t*>(&value), sizeof(value));
    file.seek(0);
  }
  return value;
}

// nullptr without PSRAM, or if the file cannot be read.
const uint8_t* contentOf(File& file) {
  const size_t size = file.size();
  auto* data = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (data && file.read(data, size) != size) {
    LOG_W(kTag, "%s not read", file.path());
    heap_caps_free(data);
    return nullptr;
  }
  return data;
}

}  // namespace

void WebFiles::load() {
  const uint32_t start = millis();
  if (LittleFS.exists(kFolder)) loadFolder(kFolder, 0);
  LOG_I(kTag, "web files loaded in %u ms", static_cast<unsigned>(millis() - start));
}

void WebFiles::loadFolder(const char* folder, int depth) {
  File entries = LittleFS.open(folder);
  if (!entries || !entries.isDirectory()) return;
  for (File file = entries.openNextFile(); file; file = entries.openNextFile()) {
    if (file.isDirectory()) {
      if (depth < kMaxDepth) loadFolder(file.path(), depth + 1);
      continue;
    }
    if (file.size() == 0) continue;
    const uint32_t tag = tagOf(file);
    if (!files_.add(file.path() + strlen(kFolder), contentOf(file), file.size(), tag)) {
      LOG_E(kTag, "no memory for %s", file.path());
    }
  }
}

bool WebFiles::canHandle(AsyncWebServerRequest* request) const {
  return request->isHTTP() && request->method() == AsyncWebRequestMethod::HTTP_GET &&
         files_.find(request->url().c_str());
}

void WebFiles::handleRequest(AsyncWebServerRequest* request) {
  const WebFile* file = files_.find(request->url().c_str());
  if (!file) return request->send(404, "text/plain", "not found");

  char tag[11];
  snprintf(tag, sizeof(tag), "\"%08x\"", static_cast<unsigned>(file->tag));
  AsyncWebServerResponse* response = nullptr;
  if (request->header("If-None-Match") == tag) {
    response = request->beginResponse(304);
  } else {
    if (file->data) {
      response = request->beginResponse(200, webFileType(file->path), file->data, file->size);
    } else {
      auto transfer = std::shared_ptr<Transfer>(new (std::nothrow) Transfer(turn_, *file));
      if (!transfer) return request->abort();
      response = request->beginResponse(
          webFileType(file->path), file->size,
          [transfer](uint8_t* out, size_t size, size_t) { return transfer->fill(out, size); });
    }
    if (response && file->gzip) response->addHeader("Content-Encoding", "gzip");
  }
  if (!response) return request->abort();
  response->addHeader("ETag", tag);
  response->addHeader("Cache-Control", "no-cache");  // ask every time whether it is still valid
  request->send(response);
}

}  // namespace lpu

#endif  // ESP_PLATFORM
