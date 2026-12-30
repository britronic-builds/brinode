#include "net/telnet_log.h"

#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>

namespace lpu {

bool TelnetLog::begin(uint16_t port) {
  if (listener_ >= 0) return true;
  listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
  if (listener_ < 0) return false;
  const int on = 1;
  setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  address.sin_port = htons(port);
  if (::bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
      ::listen(listener_, kMaxClients) != 0 || fcntl(listener_, F_SETFL, O_NONBLOCK) != 0) {
    ::close(listener_);
    listener_ = -1;
    return false;
  }
  return true;
}

void TelnetLog::end() {
  for (Client& client : clients_) close(client);
  if (listener_ >= 0) ::close(listener_);
  listener_ = -1;
}

size_t TelnetLog::clientCount() const {
  size_t count = 0;
  for (const Client& client : clients_) count += client.socket >= 0 ? 1 : 0;
  return count;
}

void TelnetLog::close(Client& client) {
  if (client.socket >= 0) ::close(client.socket);
  client.socket = -1;
}

void TelnetLog::update() {
  if (listener_ < 0) return;
  accept();
  for (Client& client : clients_) {
    if (client.socket >= 0) serve(client);
  }
}

void TelnetLog::accept() {
  const int socket = ::accept(listener_, nullptr, nullptr);
  if (socket < 0) return;
  fcntl(socket, F_SETFL, O_NONBLOCK);
  const int on = 1;  // notice clients that have vanished without closing
  setsockopt(socket, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
  for (Client& client : clients_) {
    if (client.socket >= 0) continue;
    client.socket = socket;
    client.length = client.sent = 0;
    client.cursor.rewind();
    return;
  }
  ::close(socket);  // all places taken
}

bool TelnetLog::flush(Client& client) {
  while (client.sent < client.length) {
    const auto sent = ::send(client.socket, client.line + client.sent, client.length - client.sent,
                             MSG_DONTWAIT | MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK) close(client);
      return false;
    }
    client.sent += static_cast<size_t>(sent);
  }
  return true;
}

void TelnetLog::serve(Client& client) {
  char ignored[32];
  const auto received = ::recv(client.socket, ignored, sizeof(ignored), MSG_DONTWAIT);
  if (received == 0 || (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
    close(client);
    return;
  }
  for (int i = 0; i < kLinesPerUpdate; ++i) {
    if (!flush(client)) return;
    client.length = client.cursor.next(client.line, kLogLineSize);
    client.sent = 0;
    if (client.length == 0) return;
    client.line[client.length++] = '\r';
    client.line[client.length++] = '\n';
  }
}

}  // namespace lpu
