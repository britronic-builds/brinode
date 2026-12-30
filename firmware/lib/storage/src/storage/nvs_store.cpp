#include "storage/nvs_store.h"

#if defined(ESP_PLATFORM)

#include "core/slow_call.h"

namespace lpu {

// The Arduino core has initialized the NVS partition before setup().
bool NvsStore::begin() { return handle_ || nvs_open("lpu", NVS_READWRITE, &handle_) == ESP_OK; }

bool NvsStore::getString(const char* key, char* out, size_t outSize) {
  size_t length = 0;  // includes the terminator
  if (!handle_ || nvs_get_str(handle_, key, nullptr, &length) != ESP_OK || length > outSize) {
    return false;
  }
  return nvs_get_str(handle_, key, out, &length) == ESP_OK;
}

bool NvsStore::putString(const char* key, const char* value) {
  SlowCall watch("storing a setting");
  return handle_ && nvs_set_str(handle_, key, value) == ESP_OK && nvs_commit(handle_) == ESP_OK;
}

bool NvsStore::remove(const char* key) {
  SlowCall watch("removing a setting");
  return handle_ && nvs_erase_key(handle_, key) == ESP_OK && nvs_commit(handle_) == ESP_OK;
}

}  // namespace lpu

#endif  // ESP_PLATFORM
