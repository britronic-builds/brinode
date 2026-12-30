// ProgramStore in the file system of the ESP32: /programs/<id>.json. Installing a file system
// image deletes them. The file system must have been mounted; without it nothing is stored.
#pragma once

#if defined(ESP_PLATFORM)

#include "storage/program_store.h"

namespace lpu {

class LittleFsPrograms : public ProgramStore {
 public:
  size_t list(ProgramId* out, size_t max) override;
  size_t read(const char* id, char* out, size_t size) override;
  bool write(const char* id, const char* text, size_t length) override;
  bool remove(const char* id) override;
};

}  // namespace lpu

#endif  // ESP_PLATFORM
