// WebSocket /ws: carries the messages between editors and the app loop (docs/device-api.md).
#pragma once

#if defined(ESP_PLATFORM)

#include <ESPAsyncWebServer.h>

#include <atomic>

#include "core/bounded_queue.h"
#include "core/message_channel.h"
#include "net/message_assembler.h"

namespace lpu {

// Must live in internal RAM, see BoundedQueue.
class ApiSocket : public MessageChannel {
 public:
  // Every client may send short messages at any time, but only one at a time a long one, which
  // is a program.
  static constexpr size_t kMaxShort = 256;
  static constexpr size_t kMaxMessage = 4224;  // 4096 bytes of program and what is around it

  // Before the server starts. `listener` must stay valid.
  void begin(AsyncWebServer& server, MessageListener& listener);

  // App loop.
  void update();
  void send(uint32_t client, const char* text, size_t length) override;

 private:
  static constexpr uint16_t kPingSeconds = 3;

  struct Frame {
    uint32_t client;
    uint16_t length;
    enum class Kind : uint8_t { Joined, Short, Long } kind;  // Long: text lies in assembler_
    char text[kMaxShort];
  };

  // Web server task.
  void onEvent(AsyncWebSocketClient* client, AwsEventType type, void* argument, const uint8_t* data,
               size_t length);
  void onData(AsyncWebSocketClient* client, const AwsFrameInfo& info, const uint8_t* data,
              size_t length);
  void push(AsyncWebSocketClient* client, const uint8_t* data, size_t length, Frame::Kind kind);

  // The message could have been "stop": update() reports it, however full the queue is.
  void lose(AsyncWebSocketClient* client);

  // App loop.
  void join(uint32_t client);
  void removeLeft();

  AsyncWebSocket socket_{"/ws"};
  MessageAssembler<kMaxClients, kMaxShort> assembler_;  // web server task
  BoundedQueue<Frame, 8> frames_;
  std::atomic<bool> lost_{false};
  MessageListener* listener_ = nullptr;
  uint32_t clients_[kMaxClients] = {};  // app loop only, 0 = free
};

}  // namespace lpu

#endif  // ESP_PLATFORM
