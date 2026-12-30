// Sends a request to a server on this device and waits for an expected text in the
// answer. For the self-test: checks HTTP, WebSocket and Telnet without another device.
//
// Non-blocking, so the servers that run in the app loop get to answer.
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {

class SocketProbe {
 public:
  enum class State : uint8_t { Idle, Connecting, Waiting, Found, Failed };

  SocketProbe() = default;
  ~SocketProbe() { close(); }
  SocketProbe(const SocketProbe&) = delete;
  SocketProbe& operator=(const SocketProbe&) = delete;

  // The strings must stay valid until close(). `request` may be empty.
  bool begin(uint16_t port, const char* request, const char* expected);
  State update();
  void close();

  // Start of the answer, e.g. "HTTP/1.1 200 OK", up to the first line break.
  const char* firstLine() const { return firstLine_; }

 private:
  void send();
  void receive();
  void fail();

  int socket_ = -1;
  State state_ = State::Idle;
  const char* request_ = nullptr;
  const char* expected_ = nullptr;
  size_t sent_ = 0;
  char window_[256] = "";  // tail of the answer, longer than any expected text
  size_t windowLength_ = 0;
  char firstLine_[40] = "";
  size_t firstLineLength_ = 0;
  bool firstLineDone_ = false;
};

}  // namespace lpu
