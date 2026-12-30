#include "core/log.h"

#include <cstdio>
#include <cstring>

namespace lpu {

namespace {
void copyString(char* out, size_t size, const char* in) { snprintf(out, size, "%s", in ? in : ""); }
}  // namespace

char logLevelChar(LogLevel level) {
  switch (level) {
    case LogLevel::Error:
      return 'E';
    case LogLevel::Warn:
      return 'W';
    case LogLevel::Info:
      return 'I';
    case LogLevel::Debug:
      return 'D';
  }
  return '?';
}

size_t formatLogLine(const LogRecord& record, char* out, size_t outSize) {
  if (outSize == 0) return 0;
  const int length = snprintf(
      out, outSize, "[%5u.%03u] %c %s: %s", static_cast<unsigned>(record.ms / 1000),
      static_cast<unsigned>(record.ms % 1000), logLevelChar(record.level), record.tag, record.text);
  if (length < 0) {
    out[0] = '\0';
    return 0;
  }
  return static_cast<size_t>(length) < outSize ? static_cast<size_t>(length) : outSize - 1;
}

Logger& Logger::instance() {
  static Logger logger;
  return logger;
}

void Logger::begin(LogRecord* storage, size_t capacity, Clock clock) {
  std::lock_guard<std::mutex> lock(mutex_);
  storage_ = storage;
  capacity_ = storage ? capacity : 0;
  firstSeq_ = nextSeq_;
  clock_ = clock;
}

bool Logger::addSink(LogSink& sink) {
  std::lock_guard<std::mutex> lock(mutex_);
  for (LogSink* existing : sinks_) {
    if (existing == &sink) return true;
  }
  for (LogSink*& slot : sinks_) {
    if (!slot) {
      slot = &sink;
      return true;
    }
  }
  return false;
}

void Logger::removeSink(LogSink& sink) {
  std::lock_guard<std::mutex> lock(mutex_);
  for (LogSink*& slot : sinks_) {
    if (slot == &sink) slot = nullptr;
  }
}

void Logger::log(LogLevel level, const char* tag, const char* format, ...) {
  if (level > this->level()) return;

  LogRecord record;
  record.level = level;
  record.ms = clock_ ? clock_() : 0;
  copyString(record.tag, sizeof(record.tag), tag);
  va_list args;
  va_start(args, format);
  if (vsnprintf(record.text, sizeof(record.text), format, args) < 0) record.text[0] = '\0';
  va_end(args);

  std::lock_guard<std::mutex> lock(mutex_);
  record.seq = nextSeq_++;
  if (capacity_ > 0) storage_[record.seq % capacity_] = record;
  for (LogSink* sink : sinks_) {
    if (sink) sink->write(record);
  }
}

uint32_t Logger::oldestSeqLocked() const {
  const uint32_t stored = nextSeq_ - firstSeq_;
  return stored > capacity_ ? nextSeq_ - static_cast<uint32_t>(capacity_) : firstSeq_;
}

uint32_t Logger::oldestSeq() {
  std::lock_guard<std::mutex> lock(mutex_);
  return oldestSeqLocked();
}

uint32_t Logger::nextSeq() {
  std::lock_guard<std::mutex> lock(mutex_);
  return nextSeq_;
}

bool Logger::read(uint32_t seq, LogRecord& out) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (capacity_ == 0 || seq < oldestSeqLocked() || seq >= nextSeq_) return false;
  out = storage_[seq % capacity_];
  return true;
}

}  // namespace lpu
