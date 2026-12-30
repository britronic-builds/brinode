// Hardware checklists of WP-10 to WP-14, WP-24, WP-26, WP-27 and WP-44 as an automatic self-test.
// The parts that need a second device in the network are in scripts/hw_check.py.
//
// Suites: "device", "lego", and for scripts/hw_check.py "lego-connect", "lego-update", "remote",
// "remote-restart", "touch-quality", "touch-battery", "play", "sound", "leds" and "power".
#pragma once

#include "bridge/remote_bridge.h"
#include "core/app_event.h"
#include "core/loop_monitor.h"
#include "devices/device_registry.h"
#include "leds/led_bar.h"
#include "lego/lego_adapter.h"
#include "net/esp32/esp_network.h"
#include "pairing/pairings.h"
#include "play/play_api.h"
#include "power/power_manager.h"
#include "selftest/self_test.h"
#include "sound/train_speaker.h"
#include "storage/key_value_store.h"

namespace lpu {

// `speaker` and `leds` may be nullptr.
selftest::Runner& hardwareTestRunner(selftest::Prompt& prompt, AppEventQueue& queue,
                                     EspNetwork& network, KeyValueStore& store, LegoAdapter& lego,
                                     DeviceRegistry& registry, RemoteBridge& bridge,
                                     Pairings& pairings, PlayApi& play, TrainSpeaker* speaker,
                                     LedBar* leds, LoopMonitor& loopMonitor, PowerManager& power);

// Events with AppEvent::Target::SelfTest.
void hardwareTestOnEvent(const AppEvent& event);

// Called once per app tick, for the tick rate measurement.
void hardwareTestOnTick();

}  // namespace lpu
