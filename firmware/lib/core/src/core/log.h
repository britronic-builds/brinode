// Logger with levels, module tags, a ring buffer and pluggable sinks.
//
// Usage:  LOG_I("ui", "tile %d tapped", index);
//
// Safe to call from any task, but not from an ISR. Formatting uses the caller's
// stack; nothing is allocated. Sinks run in the caller's context while the logger
// is locked: they must return quickly and must not log themselves.
#pragma once

#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace lpu {

enum class LogLevel : uint8_t { Error, Warn, Info, Debug };

char logLevelChar(LogLevel level);

struct LogRecord {
  static constexpr size_t kTagSize = 12;
  static constexpr size_t kTextSize = 160;

  uint32_t seq;  // increases by one per record, never reused
  uint32_t ms;   // uptime
  LogLevel level;
  char tag[kTagSize];
  char text[kTextSize];
};

// Longest line formatLogLine() can produce, including the terminator.
constexpr size_t kLogLineSize = LogRecord::kTagSize + LogRecord::kTextSize + 24;

// Formats "[   12.345] I ui: text" (no line break). Returns the length.
size_t formatLogLine(const LogRecord& record, char* out, size_t outSize);

class LogSink {
 public:
  virtual ~LogSink() = default;
  virtual void write(const LogRecord& record) = 0;
};

class Logger {
 public:
  using Clock = uint32_t (*)();
  static constexpr size_t kMaxSinks = 4;

  static Logger& instance();

  // `storage` holds the ring buffer and must outlive the logger. Records logged
  // before begin() only reach the sinks.
  void begin(LogRecord* storage, size_t capacity, Clock clock);

  // Time of the clock given to begin(), 0 before that.
  uint32_t now() const { return clock_ ? clock_() : 0; }

  bool addSink(LogSink& sink);
  void removeSink(LogSink& sink);

  void setLevel(LogLevel level) { level_.store(level, std::memory_order_relaxed); }
  LogLevel level() const { return level_.load(std::memory_order_relaxed); }

  void log(LogLevel level, const char* tag, const char* format, ...)
      __attribute__((format(printf, 4, 5)));

  // Ring buffer access. Valid sequence numbers are [oldestSeq(), nextSeq()).
  // Readers keep the next number they want and continue at oldestSeq() if they
  // fell behind; the difference is the number of lines they missed.
  uint32_t oldestSeq();
  uint32_t nextSeq();
  bool read(uint32_t seq, LogRecord& out);

 private:
  uint32_t oldestSeqLocked() const;

  std::mutex mutex_;
  LogRecord* storage_ = nullptr;
  size_t capacity_ = 0;
  uint32_t firstSeq_ = 0;  // first record that went into the current storage
  uint32_t nextSeq_ = 0;
  Clock clock_ = nullptr;
  LogSink* sinks_[kMaxSinks] = {};
  std::atomic<LogLevel> level_{LogLevel::Info};
};

}  // namespace lpu

#define LOG_E(tag, ...) ::lpu::Logger::instance().log(::lpu::LogLevel::Error, tag, __VA_ARGS__)
#define LOG_W(tag, ...) ::lpu::Logger::instance().log(::lpu::LogLevel::Warn, tag, __VA_ARGS__)
#define LOG_I(tag, ...) ::lpu::Logger::instance().log(::lpu::LogLevel::Info, tag, __VA_ARGS__)
#define LOG_D(tag, ...) ::lpu::Logger::instance().log(::lpu::LogLevel::Debug, tag, __VA_ARGS__)
