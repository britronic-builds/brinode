// KeyValueStore in the NVS partition of the ESP32. It survives firmware and file system
// updates.
#pragma once

#if defined(ESP_PLATFORM)

#include <nvs.h>

#include "storage/key_value_store.h"

namespace lpu {

class NvsStore : public KeyValueStore {
 public:
  bool begin();

  bool getString(const char* key, char* out, size_t outSize) override;
  bool putString(const char* key, const char* value) override;
  bool remove(const char* key) override;

 private:
  nvs_handle_t handle_ = 0;
};

}  // namespace lpu

#endif  // ESP_PLATFORM
