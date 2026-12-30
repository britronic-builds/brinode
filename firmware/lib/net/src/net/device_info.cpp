#include "net/device_info.h"

#include <cstdarg>
#include <cstdio>

namespace lpu {

namespace {

// Appends to a buffer and remembers if it was too small.
class JsonObject {
 public:
  JsonObject(char* out, size_t size) : out_(out), size_(size) { put('{'); }

  void add(const char* key, const char* value) {
    addKey(key);
    put('"');
    for (const char* c = value; *c; ++c) {
      const uint8_t byte = static_cast<uint8_t>(*c);
      if (byte < 0x20) {
        print("\\u%04x", byte);
        continue;
      }
      if (*c == '"' || *c == '\\') put('\\');
      put(*c);
    }
    put('"');
  }
  void add(const char* key, uint32_t value) {
    addKey(key);
    print("%lu", static_cast<unsigned long>(value));
  }
  void add(const char* key, int value) {
    addKey(key);
    print("%d", value);
  }
  void add(const char* key, bool value) {
    addKey(key);
    print("%s", value ? "true" : "false");
  }

  size_t finish() {
    put('}');
    if (length_ >= size_) return 0;
    out_[length_] = '\0';
    return length_;
  }

 private:
  void addKey(const char* key) {
    if (length_ > 1) put(',');
    print("\"%s\":", key);
  }
  void put(char c) {
    if (length_ < size_) out_[length_] = c;
    ++length_;
  }
  void print(const char* format, ...) __attribute__((format(printf, 2, 3))) {
    char text[48];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    for (const char* c = text; *c; ++c) put(*c);
  }

  char* out_;
  size_t size_;
  size_t length_ = 0;
};

}  // namespace

const char* wifiModeName(WifiMode mode) {
  switch (mode) {
    case WifiMode::Off:
      return "off";
    case WifiMode::Connecting:
      return "connecting";
    case WifiMode::Online:
      return "client";
    case WifiMode::AccessPoint:
      return "accessPoint";
  }
  return "?";
}

size_t formatDeviceInfo(const DeviceInfo& info, char* out, size_t outSize) {
  JsonObject json(out, outSize);
  json.add("version", info.version.semver);
  json.add("commit", info.version.commit);
  json.add("env", info.version.env);
  json.add("board", info.board);
  json.add("name", info.name);
  json.add("bootId", info.bootId);
  json.add("uptimeMs", info.uptimeMs);
  json.add("resetReason", info.resetReason);
  json.add("partition", info.partition);
  json.add("lastUpdate", info.lastUpdate);
  json.add("updateProgress", info.updateProgress);
  json.add("heapFree", info.heapFree);
  json.add("heapMinimum", info.heapMinimum);
  json.add("heapLargestBlock", info.heapLargestBlock);
  json.add("psramFree", info.psramFree);
  json.add("webFiles", info.webFiles);
  json.add("wifiMode", wifiModeName(info.wifiMode));
  json.add("ssid", info.ssid);
  json.add("ip", info.ip);
  json.add("rssi", info.rssi);
  json.add("bssid", info.accessPoint);
  json.add("channel", info.channel);
  return json.finish();
}

}  // namespace lpu
