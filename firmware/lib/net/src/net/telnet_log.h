// Log stream over plain TCP, for Telnet and `pio device monitor --port socket://...`.
// Output only: whatever the client sends is discarded.
//
// Uses non-blocking BSD sockets, which lwIP and the host both have. App loop only.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/log.h"
#include "net/log_cursor.h"

namespace lpu {

class TelnetLog {
 public:
  static constexpr size_t kMaxClients = 2;

  TelnetLog() = default;
  ~TelnetLog() { end(); }
  TelnetLog(const TelnetLog&) = delete;
  TelnetLog& operator=(const TelnetLog&) = delete;

  bool begin(uint16_t port);
  void end();
  void update();
  size_t clientCount() const;

 private:
  static constexpr int kLinesPerUpdate = 8;

  struct Client {
    int socket = -1;
    LogCursor cursor;
    char line[kLogLineSize + 2];  // being sent
    size_t length = 0;
    size_t sent = 0;
  };

  void accept();
  static void serve(Client& client);
  static bool flush(Client& client);  // false: connection cannot take more
  static void close(Client& client);

  int listener_ = -1;
  Client clients_[kMaxClients];
};

}  // namespace lpu
