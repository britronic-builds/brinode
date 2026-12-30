// Settings for parents on the tablet: finding and connecting LEGO devices, and what the screens of
// the touch display can change about them. Messages "x.brinode.…", see docs/device-api.md.
//
// Sits between the network and the runtime API of BriCode: every other message goes on to the
// next listener unchanged. App loop only.
#pragma once

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>

#include "core/message_channel.h"
#include "core/volume.h"
#include "devices/device_discovery.h"
#include "devices/device_registry.h"
#include "engine/engine.h"
#include "pairing/pairings.h"

namespace lpu {

class SetupApi : public MessageListener {
 public:
  // The state with everything that there is room for, see the tests.
  static constexpr size_t kMaxState = 8192;

  SetupApi(const Engine& engine, DeviceRegistry& registry, DeviceDiscovery& discovery,
           Pairings& pairings, MessageChannel& channel, MessageListener& next)
      : engine_(engine),
        registry_(registry),
        discovery_(discovery),
        pairings_(pairings),
        channel_(channel),
        next_(next) {}

  // Optional: without it the state says nothing about a volume.
  void attachVolume(VolumeControl& volume) { volume_ = &volume; }

  // During an update or a self-test every change is answered with "busy".
  void setEnabled(bool enabled) { enabled_ = enabled; }

  // From all tablets since the start: changes while somebody uses one.
  uint32_t messages() const { return messages_; }

  // MessageListener
  void onClientJoined(uint32_t client) override { next_.onClientJoined(client); }
  void onClientMessage(uint32_t client, const char* text, size_t length) override;
  void onClientLeft(uint32_t client) override { next_.onClientLeft(client); }
  void onMessageLost() override { next_.onMessageLost(); }

 private:
  // Error code of the runtime API, nullptr if it worked.
  struct Result {
    const char* code = nullptr;
    const char* text = "";
  };

  Result change(const char* type, JsonObjectConst message);
  Result search(JsonObjectConst message);
  Result connect(JsonObjectConst message);
  Result changeDevice(JsonObjectConst message);
  Result changeMotor(JsonObjectConst message);
  Result changeVolume(JsonObjectConst message);
  Result forget(JsonObjectConst message);

  bool somethingRuns() const;

  void sendState(uint32_t client, JsonVariantConst id);
  void addDevice(JsonObject out, const PairedDevice& paired) const;
  void addSide(JsonObject out, const SideTarget& side) const;
  void answer(uint32_t client, JsonVariantConst id, const Result& result);
  void send(uint32_t client, const JsonDocument& message);
  SoundCapability* speaker() const;

  uint32_t messages_ = 0;
  const Engine& engine_;
  DeviceRegistry& registry_;
  DeviceDiscovery& discovery_;
  Pairings& pairings_;
  MessageChannel& channel_;
  MessageListener& next_;
  VolumeControl* volume_ = nullptr;
  bool enabled_ = true;
  char out_[kMaxState] = "";
};

}  // namespace lpu
