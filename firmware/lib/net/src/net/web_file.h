// The files of the web interface: which there are, their types, and which may be sent at the same
// time.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

#include "core/large_buffer.h"

namespace lpu {

struct WebFile {
  const char* path;     // below the folder, without ".gz": "/index.html"
  const uint8_t* data;  // nullptr: too little memory, read it from the file system
  size_t size;
  uint32_t tag;  // changes with the content
  bool gzip;
  const WebFile* next;
};

// Knows all files. Looking for one in the file system takes so long that two browsers at once
// would keep a CPU core busy until the watchdog restarts the device.
class WebFileList {
 public:
  // The file stays for ever. False if there is no memory.
  bool add(const char* name, const uint8_t* data, size_t size, uint32_t tag) {
    size_t length = strlen(name);
    const bool gzip = length > 3 && strcmp(name + length - 3, ".gz") == 0;
    if (gzip) length -= 3;
    auto* path = static_cast<char*>(allocateLarge(length + 1));
    auto* memory = path ? allocateLarge(sizeof(WebFile)) : nullptr;
    if (!memory) return false;
    memcpy(path, name, length);  // the memory is zeroed
    first_ = new (memory) WebFile{path, data, size, tag, gzip, first_};
    return true;
  }

  // nullptr if there is no such file. Prefers a compressed one.
  const WebFile* find(const char* url) const {
    if (strcmp(url, "/") == 0) url = "/index.html";
    const WebFile* found = nullptr;
    for (const WebFile* file = first_; file; file = file->next) {
      if (strcmp(file->path, url) != 0) continue;
      if (file->gzip) return file;
      found = file;
    }
    return found;
  }

 private:
  const WebFile* first_ = nullptr;
};

// Lets one file through at a time. For boards without PSRAM: a file that is being sent takes up to
// 15 kB of RAM for buffers, and a browser asks for six at once. Web server task only.
class WebFileTurn {
 public:
  // True if it is the turn of `file`, or becomes so. Ask again later otherwise.
  bool take(const void* file) {
    if (!owner_) owner_ = file;
    return owner_ == file;
  }
  // Does nothing if it is not the turn of `file`.
  void release(const void* file) {
    if (owner_ == file) owner_ = nullptr;
  }

 private:
  const void* owner_ = nullptr;
};

// By the name without ".gz".
inline const char* webFileType(const char* path) {
  static constexpr struct {
    const char* ending;
    const char* type;
  } kTypes[] = {
      {".html", "text/html; charset=utf-8"},
      {".js", "text/javascript; charset=utf-8"},
      {".css", "text/css; charset=utf-8"},
      {".json", "application/json"},
      {".svg", "image/svg+xml"},
      {".png", "image/png"},
      {".ico", "image/x-icon"},
      {".txt", "text/plain; charset=utf-8"},
      {".webp", "image/webp"},
      {".woff2", "font/woff2"},
      {".mp3", "audio/mpeg"},
  };
  const char* dot = strrchr(path, '.');
  for (const auto& entry : kTypes) {
    if (dot && strcmp(dot, entry.ending) == 0) return entry.type;
  }
  return "application/octet-stream";
}

}  // namespace lpu
