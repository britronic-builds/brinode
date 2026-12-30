// Programs that editors have saved, as JSON text. Implementation: LittleFsPrograms.
#pragma once

#include <cstddef>

namespace lpu {

struct ProgramId {
  static constexpr size_t kSize = 33;  // 1 to 32 characters and the terminator
  char text[kSize] = "";
};

class ProgramStore {
 public:
  virtual ~ProgramStore() = default;

  // IDs of the stored programs, at most `max`; returns how many.
  virtual size_t list(ProgramId* out, size_t max) = 0;
  // Returns the length, 0 if the program is missing, unreadable or longer than `size`.
  virtual size_t read(const char* id, char* out, size_t size) = 0;
  // Replaces the program. If it fails, the former one stays.
  virtual bool write(const char* id, const char* text, size_t length) = 0;
  virtual bool remove(const char* id) = 0;
};

}  // namespace lpu
