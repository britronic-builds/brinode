#include "net/socket_probe.h"

#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace lpu {

bool SocketProbe::begin(uint16_t port, const char* request, const char* expected) {
  close();
  request_ = request;
  expected_ = expected;
  sent_ = windowLength_ = firstLineLength_ = 0;
  window_[0] = firstLine_[0] = '\0';
  firstLineDone_ = false;

  state_ = State::Failed;
  if (expected[0] == '\0' || strlen(expected) >= sizeof(window_) / 2) return false;
  socket_ = ::socket(AF_INET, SOCK_STREAM, 0);
  if (socket_ < 0) return false;
  fcntl(socket_, F_SETFL, O_NONBLOCK);
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(port);
  if (::connect(socket_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 &&
      errno != EINPROGRESS) {
    fail();
    return false;
  }
  state_ = State::Connecting;
  return true;
}

void SocketProbe::close() {
  if (socket_ >= 0) ::close(socket_);
  socket_ = -1;
  state_ = State::Idle;
}

void SocketProbe::fail() {
  close();
  state_ = State::Failed;
}

SocketProbe::State SocketProbe::update() {
  if (state_ == State::Connecting) {
    fd_set writable;
    FD_ZERO(&writable);
    FD_SET(socket_, &writable);
    timeval noWait = {0, 0};
    if (::select(socket_ + 1, nullptr, &writable, nullptr, &noWait) <= 0) return state_;
    int error = 0;
    socklen_t length = sizeof(error);
    getsockopt(socket_, SOL_SOCKET, SO_ERROR, &error, &length);
    if (error != 0) {
      fail();
      return state_;
    }
    state_ = State::Waiting;
  }
  if (state_ == State::Waiting) send();
  if (state_ == State::Waiting) receive();
  return state_;
}

void SocketProbe::send() {
  const size_t length = strlen(request_);
  while (sent_ < length) {
    const auto sent =
        ::send(socket_, request_ + sent_, length - sent_, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK) fail();
      return;
    }
    sent_ += static_cast<size_t>(sent);
  }
}

void SocketProbe::receive() {
  for (;;) {
    if (windowLength_ >= sizeof(window_) / 2) {
      // Keep just enough to find a text that is split between two reads.
      const size_t keep = strlen(expected_) - 1;
      memmove(window_, window_ + windowLength_ - keep, keep);
      windowLength_ = keep;
    }
    const auto received =
        ::recv(socket_, window_ + windowLength_, sizeof(window_) - 1 - windowLength_, MSG_DONTWAIT);
    if (received <= 0) {
      if (received == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) fail();
      return;
    }
    for (int i = 0; i < received; ++i) {
      char& c = window_[windowLength_++];
      if (c == '\r' || c == '\n') firstLineDone_ = firstLineDone_ || firstLineLength_ > 0;
      if (!firstLineDone_ && c >= ' ' && firstLineLength_ < sizeof(firstLine_) - 1) {
        firstLine_[firstLineLength_++] = c;
        firstLine_[firstLineLength_] = '\0';
      }
      if (c == '\0') c = ' ';  // WebSocket frames are binary; keep the window a string
    }
    window_[windowLength_] = '\0';
    if (strstr(window_, expected_)) {
      close();
      state_ = State::Found;
      return;
    }
  }
}

}  // namespace lpu
