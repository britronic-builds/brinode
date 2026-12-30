// Reading position of one log viewer in the logger's ring buffer.
//
// Viewers pull lines when their connection can take them, so a slow one never holds up
// the logger; it misses lines instead and is told how many.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/log.h"

namespace lpu {

class LogCursor {
 public:
  // Starts with the oldest stored line, so a viewer sees what happened before.
  void rewind() { next_ = Logger::instance().oldestSeq(); }

  // Formats the next line without line break. Returns its length, 0 if there is none.
  size_t next(char* out, size_t outSize);

 private:
  uint32_t next_ = 0;
};

}  // namespace lpu
