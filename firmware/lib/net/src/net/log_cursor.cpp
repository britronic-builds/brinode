#include "net/log_cursor.h"

#include <cstdio>

namespace lpu {

size_t LogCursor::next(char* out, size_t outSize) {
  Logger& logger = Logger::instance();
  LogRecord record;
  if (logger.read(next_, record)) {
    ++next_;
    return formatLogLine(record, out, outSize);
  }
  const uint32_t oldest = logger.oldestSeq();
  if (static_cast<int32_t>(oldest - next_) <= 0) return 0;  // up to date
  const int length =
      snprintf(out, outSize, "... %u lines missed ...", static_cast<unsigned>(oldest - next_));
  next_ = oldest;
  if (length < 0) return 0;
  return static_cast<size_t>(length) < outSize ? static_cast<size_t>(length) : outSize - 1;
}

}  // namespace lpu
