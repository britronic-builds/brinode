// Text messages between this device and its editors, whatever carries them. Implemented by
// lib/net (WebSocket /ws), used by lib/play. App loop only.
#pragma once

#include <cstddef>
#include <cstdint>

namespace lpu {

class MessageListener {
 public:
  virtual ~MessageListener() = default;
  // `client` is never 0 and not used again after onClientLeft().
  virtual void onClientJoined(uint32_t client) = 0;
  // `text` is not terminated and only valid during the call.
  virtual void onClientMessage(uint32_t client, const char* text, size_t length) = 0;
  virtual void onClientLeft(uint32_t client) = 0;
  // Something that a client sent did not arrive. It could have been "stop".
  virtual void onMessageLost() = 0;
};

class MessageChannel {
 public:
  static constexpr size_t kMaxClients = 4;

  virtual ~MessageChannel() = default;
  // A client that cannot take the message is disconnected: it connects again and gets everything
  // anew, instead of missing something.
  virtual void send(uint32_t client, const char* text, size_t length) = 0;
};

}  // namespace lpu
