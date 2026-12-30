#include "net/esp32/api_socket.h"

#if defined(ESP_PLATFORM)

#include <cstring>

#include "core/large_buffer.h"
#include "core/log.h"
#include "core/slow_call.h"
#include "net/same_origin.h"

namespace lpu {

namespace {
constexpr char kTag[] = "ws";
}

void ApiSocket::begin(AsyncWebServer& server, MessageListener& listener) {
  listener_ = &listener;
  auto* longText = static_cast<uint8_t*>(allocateLarge(kMaxMessage));
  if (longText) assembler_.setLongBuffer(longText, kMaxMessage);
  // Pages of other web sites must not drive the train.
  socket_.handleHandshake([this](AsyncWebServerRequest* request) {
    return socket_.count() < kMaxClients &&
           isSameOrigin(request->header("Origin").c_str(), request->host().c_str());
  });
  socket_.onEvent([this](AsyncWebSocket*, AsyncWebSocketClient* client, AwsEventType type,
                         void* argument, uint8_t* data,
                         size_t length) { onEvent(client, type, argument, data, length); });
  server.addHandler(&socket_);
}

void ApiSocket::onEvent(AsyncWebSocketClient* client, AwsEventType type, void* argument,
                        const uint8_t* data, size_t length) {
  if (type == WS_EVT_CONNECT) {
    // Finds out when a tablet is gone without a word: TCP gives up if nobody confirms the ping.
    client->keepAlivePeriod(kPingSeconds);
    push(client, nullptr, 0, Frame::Kind::Joined);
  } else if (type == WS_EVT_DATA) {
    onData(client, *static_cast<const AwsFrameInfo*>(argument), data, length);
  }
}

void ApiSocket::onData(AsyncWebSocketClient* client, const AwsFrameInfo& info, const uint8_t* data,
                       size_t length) {
  if (client->status() != WS_CONNECTED) return;  // rest of a rejected message
  using Result = decltype(assembler_)::Result;
  // A message may consist of several frames, and a frame may arrive in several pieces. Only the
  // first frame has the opcode of the message. info.num is not reliable: the library sets it back
  // to 0 within a message.
  const bool starts = info.opcode != WS_CONTINUATION && info.index == 0;
  const bool ends = info.final && info.index + length == info.len;
  Result result = Result::Rejected;
  if (info.message_opcode == WS_TEXT) {
    result = assembler_.add(client->id(), starts, ends, data, length,
                            [this](uint32_t id) { return socket_.hasClient(id); });
  }
  if (result == Result::Incomplete) return;
  if (result == Result::Complete) {
    push(client, assembler_.text(), assembler_.length(),
         assembler_.isLong() ? Frame::Kind::Long : Frame::Kind::Short);
    return;
  }
  LOG_W(kTag, "message too long or not text, connection closed");
  lose(client);
}

void ApiSocket::lose(AsyncWebSocketClient* client) {
  lost_.store(true, std::memory_order_release);
  client->close();
}

void ApiSocket::push(AsyncWebSocketClient* client, const uint8_t* data, size_t length,
                     Frame::Kind kind) {
  Frame frame;
  frame.client = client->id();
  frame.length = static_cast<uint16_t>(length);
  frame.kind = kind;
  if (kind == Frame::Kind::Short) memcpy(frame.text, data, length);
  if (frames_.push(frame)) return;
  if (kind == Frame::Kind::Long) assembler_.releaseLong();
  if (kind == Frame::Kind::Joined) {
    client->close();
  } else {
    lose(client);
  }
}

void ApiSocket::update() {
  if (!listener_) return;
  // Read before the queue is emptied, reported after it: messages from before the lost one, which
  // may start a motor, must not run after the stop.
  const bool lost = lost_.exchange(false, std::memory_order_acquire);
  Frame frame;
  while (frames_.pop(frame)) {
    switch (frame.kind) {
      case Frame::Kind::Joined:
        join(frame.client);
        break;
      case Frame::Kind::Short:
        listener_->onClientMessage(frame.client, frame.text, frame.length);
        break;
      case Frame::Kind::Long:
        listener_->onClientMessage(
            frame.client, reinterpret_cast<const char*>(assembler_.longText()), frame.length);
        assembler_.releaseLong();
        break;
    }
  }
  if (lost) listener_->onMessageLost();
  removeLeft();
  socket_.cleanupClients(kMaxClients);
}

void ApiSocket::join(uint32_t joined) {
  // Twice: the new one may have taken the place of a client that left since the last update. Only
  // then look for those that left, because messages of others may still wait in the queue.
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (attempt > 0) removeLeft();
    for (uint32_t& client : clients_) {
      if (client != 0) continue;
      client = joined;
      listener_->onClientJoined(client);
      return;
    }
  }
  socket_.close(joined);  // it tries again
}

void ApiSocket::removeLeft() {
  // Polled instead of an event, which could get lost in a full queue.
  for (uint32_t& client : clients_) {
    if (client == 0 || socket_.hasClient(client)) continue;
    listener_->onClientLeft(client);
    client = 0;
  }
}

void ApiSocket::send(uint32_t client, const char* text, size_t length) {
  // Waits without a limit for the locks of the web server and for the TCP/IP task.
  SlowCall watch("web send");
  if (!socket_.text(client, text, length)) socket_.close(client);
}

}  // namespace lpu

#endif  // ESP_PLATFORM
