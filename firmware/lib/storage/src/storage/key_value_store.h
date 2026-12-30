// Persistent small values (settings, pairings). Implementation: NvsStore.
#pragma once

#include <cstddef>

namespace lpu {

class KeyValueStore {
 public:
  virtual ~KeyValueStore() = default;

  // Keys have at most 15 characters (limit of the ESP32 NVS).
  //
  // Copies the value including terminator. Returns false and leaves `out` untouched
  // if the key is missing or the value does not fit.
  virtual bool getString(const char* key, char* out, size_t outSize) = 0;
  virtual bool putString(const char* key, const char* value) = 0;
  virtual bool remove(const char* key) = 0;
};

}  // namespace lpu
