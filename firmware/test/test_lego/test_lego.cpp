// The adapter against the fake radio of the library, with simulated LEGO devices.
#include <unity.h>

#include <memory>
#include <string>

#include "devices/remote_key.h"
#include "lego/lego_devices.h"
#include "lego/lego_self_test.h"
#include "simulated_lego.h"

using namespace lpu;

namespace {

uint32_t nowMs = 0;

class Recorder : public DeviceListener {
 public:
  void onDeviceEvent(const DeviceEvent& event) override {
    static const char* const kNames[] = {"add",   "remove", "connect", "disconnect",
                                         "value", "press",  "release", "finish"};
    log += kNames[static_cast<int>(event.type)];
    log += ' ';
    log += event.device->name();
    if (event.type >= DeviceEvent::Type::ValueChanged) log += ' ' + std::to_string(event.value);
    log += "; ";
  }
  std::string take() {
    std::string result;
    result.swap(log);
    return result;
  }
  std::string log;
};

// A fresh radio, adapter and registry for every test.
struct Setup {
  SimulatedLego radio;
  DeviceRegistry registry;
  Recorder recorder;
  LegoDevices lego{radio, [] { return nowMs; }};

  Setup() {
    nowMs = 0xFFFFF000;  // the clock overflows during the tests
    registry.addListener(recorder);
    TEST_ASSERT_TRUE(lego.begin(registry));
  }

  void run(uint32_t durationMs) {
    for (uint32_t elapsed = 0; elapsed < durationMs; elapsed += 10) {
      nowMs += 10;
      lego.update(nowMs);
      registry.update(nowMs);
      radio.answer();
    }
  }

  void connectBoth() {
    TEST_ASSERT_TRUE(lego.startScan());
    run(100);
    TEST_ASSERT_EQUAL(2, lego.foundCount());
    TEST_ASSERT_TRUE(lego.connect(0));
    TEST_ASSERT_TRUE(lego.connect(1));
    run(1000);
    radio.expireScan();  // the fake radio does not count the time
    run(20);
    TEST_ASSERT_NOT_NULL(train());
    TEST_ASSERT_NOT_NULL(remote());
    recorder.take();
  }

  Device* train() { return registry.find("lego-001122334400"); }
  Device* remote() { return registry.find("lego-001122334401"); }
  Device* motorDevice() { return registry.find("lego-001122334400-p1"); }
  MotorCapability& motor() { return *motorDevice()->as<MotorCapability>(); }
};

#define ASSERT_LOG(expected, setup) \
  TEST_ASSERT_EQUAL_STRING(expected, (setup).recorder.take().c_str())

void test_scan_lists_devices() {
  Setup s;
  TEST_ASSERT_TRUE(s.lego.startScan());
  TEST_ASSERT_TRUE(s.lego.scanning());
  s.run(100);
  TEST_ASSERT_EQUAL(2, s.lego.foundCount());
  TEST_ASSERT_EQUAL_STRING("zug", s.lego.found(0).name);
  TEST_ASSERT_TRUE(s.lego.found(0).kind == FoundDevice::Kind::Hub);
  TEST_ASSERT_TRUE(s.lego.found(1).kind == FoundDevice::Kind::Remote);
  TEST_ASSERT_EQUAL(-60, s.lego.found(1).rssi);
  TEST_ASSERT_EQUAL(DeviceDiscovery::kScanMs, s.radio.scanDuration());
  s.radio.expireScan();
  s.run(50);
  TEST_ASSERT_FALSE(s.lego.scanning());
  TEST_ASSERT_EQUAL(2, s.lego.foundCount());  // the list stays
}

void test_hub_becomes_composite_device() {
  Setup s;
  s.connectBoth();
  TEST_ASSERT_EQUAL(3, s.registry.count());
  TEST_ASSERT_TRUE(s.lego.found(0).state == FoundDevice::State::Connected);

  Device& train = *s.train();
  TEST_ASSERT_EQUAL_STRING(kHubType, train.typeName());
  TEST_ASSERT_EQUAL_STRING("zug", train.name());
  TEST_ASSERT_TRUE(train.connected());
  TEST_ASSERT_TRUE(train.has(CapabilityType::Rgb));
  TEST_ASSERT_TRUE(train.has(CapabilityType::Buttons));
  TEST_ASSERT_EQUAL(80, train.as<BatteryCapability>()->level());

  Device& motor = *s.motorDevice();
  TEST_ASSERT_EQUAL_PTR(&train, motor.parent());
  TEST_ASSERT_EQUAL_STRING("motor", motor.typeName());
  TEST_ASSERT_EQUAL_STRING("B", motor.name());
  TEST_ASSERT_TRUE(motor.connected());
  TEST_ASSERT_TRUE(motor.has(CapabilityType::Motor));

  Device& remote = *s.remote();
  TEST_ASSERT_EQUAL_STRING(kRemoteType, remote.typeName());
  TEST_ASSERT_TRUE(remote.has(CapabilityType::Rgb));
  TEST_ASSERT_TRUE(remote.has(CapabilityType::Buttons));
}

void test_motor_commands() {
  Setup s;
  s.connectBoth();
  s.motor().setSpeed(60);
  TEST_ASSERT_EQUAL(60, s.motor().speed());
  TEST_ASSERT_FALSE(s.lego.motorsStopped());
  s.run(50);
  TEST_ASSERT_EQUAL(60, s.radio.power);
  s.motor().setSpeed(-250);
  s.run(50);
  TEST_ASSERT_EQUAL(0x9C, s.radio.power);  // -100

  s.registry.stopAll();
  TEST_ASSERT_EQUAL(0, s.motor().speed());
  TEST_ASSERT_FALSE(s.lego.motorsStopped());  // not confirmed yet
  s.run(50);
  TEST_ASSERT_EQUAL(127, s.radio.power);
  TEST_ASSERT_TRUE(s.lego.motorsStopped());
}

// Hub busy with a full queue: the last speed and above all the stop must still arrive.
void test_nothing_is_lost_when_the_queue_is_full() {
  Setup s;
  s.connectBoth();
  auto* led = s.train()->as<RgbCapability>();
  for (int i = 0; i < 40; ++i) {
    led->setColor(i % 2 ? Color::Red : Color::Green);
    s.motor().setSpeed(i + 1);
    s.motor().stop();
  }
  s.motor().setSpeed(70);
  s.run(1000);
  TEST_ASSERT_EQUAL(70, s.radio.power);
  TEST_ASSERT_EQUAL(9, s.radio.led);
  for (int i = 0; i < 40; ++i) {
    s.motor().setSpeed(i + 1);
    s.motor().stop();
  }
  s.run(1000);
  TEST_ASSERT_EQUAL(127, s.radio.power);
  TEST_ASSERT_TRUE(s.lego.motorsStopped());
}

void test_unconfirmed_stop_is_repeated() {
  Setup s;
  s.connectBoth();
  s.motor().setSpeed(50);
  s.run(50);
  s.radio.answersStop = false;
  s.motor().stop();
  s.run(2500);
  TEST_ASSERT_GREATER_OR_EQUAL(2, s.radio.stops);
  TEST_ASSERT_FALSE(s.lego.motorsStopped());
  s.run(30000);  // never taken for stopped, never given up
  TEST_ASSERT_GREATER_OR_EQUAL(12, s.radio.stops);
  TEST_ASSERT_FALSE(s.lego.motorsStopped());
  s.radio.answersStop = true;
  s.run(4000);
  TEST_ASSERT_TRUE(s.lego.motorsStopped());
}

void test_led_colors() {
  Setup s;
  s.connectBoth();
  auto* led = s.train()->as<RgbCapability>();
  led->setColor(Color::Green);
  s.run(100);
  TEST_ASSERT_EQUAL(6, s.radio.led);  // 3.32.21.
  led->setColor(Color::Off);
  s.run(100);
  TEST_ASSERT_EQUAL(0, s.radio.led);
}

// The real train hub answers after about 100 ms (BriSignal, test/fixtures), and the library
// sends a command only after the answer to the one before.
struct SlowRadio : Setup {
  static constexpr uint32_t kAnswerMs = 100;

  SlowRadio() {
    connectBoth();
    seen_ = radio.writes().size();
  }

  // Like the app loop: the commands of a program come after the updates.
  void tick() {
    nowMs += 10;
    lego.update(nowMs);
    registry.update(nowMs);
    const auto& writes = radio.writes();
    if (seen_ < writes.size()) {
      TEST_ASSERT_EQUAL(seen_ + 1, writes.size());
      const auto& data = writes[seen_++].data;
      sentMs_ = nowMs;
      if (data[2] == 0x81 && data[3] == SimulatedLego::kMotorPort) motorMs = nowMs;
      if (data[2] == 0x81 && data[3] == SimulatedLego::kLedPort) ++colorsSent;
    }
    if (nowMs - sentMs_ >= kAnswerMs) radio.answer();
  }
  void wait(uint32_t durationMs) {
    for (uint32_t elapsed = 0; elapsed < durationMs; elapsed += 10) tick();
  }

  uint32_t motorMs = 0;  // when the last command for the motor left
  int colorsSent = 0;

 private:
  size_t seen_ = 0;
  uint32_t sentMs_ = nowMs;
};

void test_color_does_not_shorten_the_drive() {
  SlowRadio s;
  auto* led = s.train()->as<RgbCapability>();
  for (const Color color : {Color::Green, Color::Red}) {  // the first one also selects the mode
    led->setColor(color);
    s.motor().setSpeed(50);
    s.wait(1000);
    const uint32_t startedMs = s.motorMs;
    s.motor().stop();
    s.wait(1000);
    TEST_ASSERT_EQUAL(1000, s.motorMs - startedMs);
  }
  TEST_ASSERT_EQUAL(2, s.colorsSent);
  TEST_ASSERT_EQUAL(9, s.radio.led);
}

void test_color_does_not_delay_the_stop() {
  SlowRadio s;
  auto* led = s.train()->as<RgbCapability>();
  s.motor().setSpeed(50);
  s.wait(1000);
  const uint32_t startedMs = s.motorMs;
  led->setColor(Color::Green);
  s.motor().stop();
  s.wait(1000);
  TEST_ASSERT_EQUAL(1000, s.motorMs - startedMs);
  TEST_ASSERT_EQUAL(6, s.radio.led);
}

void test_remote_buttons() {
  Setup s;
  s.connectBoth();
  s.radio.press(0, 0x01);
  s.run(30);
  s.radio.press(0, 0x00);
  s.run(30);
  ASSERT_LOG("press Handset 1; release Handset 1; ", s);
  s.radio.press(1, 0x7F);
  s.run(30);
  s.radio.press(1, 0xFF);  // without a release in between
  s.run(30);
  s.radio.press(1, 0x00);
  s.run(30);
  ASSERT_LOG("press Handset 5; release Handset 5; press Handset 6; release Handset 6; ", s);
  s.radio.pressGreen(true);
  s.run(30);
  s.radio.pressGreen(false);
  s.run(30);
  ASSERT_LOG("press Handset 0; release Handset 0; ", s);
  TEST_ASSERT_EQUAL_STRING("b-", remoteKeyName(RemoteKey::BMinus));
}

void test_battery_changes() {
  Setup s;
  s.connectBoth();
  s.radio.send(SimulatedLego::kTrain, {0x01, 0x06, 0x06, 55});
  s.run(30);
  ASSERT_LOG("value zug 55; ", s);
  TEST_ASSERT_EQUAL(55, s.train()->as<BatteryCapability>()->level());
}

void test_plug_and_unplug() {
  Setup s;
  s.connectBoth();
  s.radio.plug(0, 0x25);
  s.run(200);
  ASSERT_LOG("add A; ", s);
  Device* sensor = s.registry.find("lego-001122334400-p0");
  TEST_ASSERT_NOT_NULL(sensor);
  s.recorder.take();
  s.radio.send(SimulatedLego::kTrain, {0x45, 0, 9, 2, 0x10, 0});
  s.run(30);
  TEST_ASSERT_TRUE(sensor->as<ColorSensorCapability>()->color() == Color::Red);
  TEST_ASSERT_EQUAL(30, sensor->as<DistanceSensorCapability>()->distance());

  s.radio.unplug(0);
  s.run(30);
  TEST_ASSERT_NULL(s.registry.find("lego-001122334400-p0"));
  s.radio.plug(0, 0x08);
  s.run(30);
  auto* light = s.registry.find("lego-001122334400-p0")->as<LightCapability>();
  TEST_ASSERT_NOT_NULL(light);
  light->setBrightness(130);
  s.run(30);
  TEST_ASSERT_EQUAL(100, light->brightness());
  TEST_ASSERT_EQUAL(100, s.radio.light);
  s.radio.unplug(0);
  s.run(30);
  s.radio.plug(0, 0x2E);  // a motor the library has no class for
  s.run(30);
  TEST_ASSERT_EQUAL_STRING("unknown", s.registry.find("lego-001122334400-p0")->typeName());
}

void test_lost_hub_stays_and_returns() {
  Setup s;
  s.connectBoth();
  Device* motor = s.motorDevice();
  s.motor().setSpeed(40);
  s.radio.press(0, 0x01);
  s.run(50);
  s.recorder.take();

  s.radio.setSwitchedOn(SimulatedLego::kTrain, false);
  s.radio.dropConnection(s.radio.link(SimulatedLego::kTrain));
  s.run(50);
  ASSERT_LOG("disconnect B; disconnect zug; ", s);
  TEST_ASSERT_FALSE(s.train()->connected());
  TEST_ASSERT_FALSE(motor->connected());
  TEST_ASSERT_EQUAL(0, s.motor().speed());
  TEST_ASSERT_TRUE(s.lego.motorsStopped());
  s.motor().setSpeed(30);  // ignored
  TEST_ASSERT_EQUAL(0, s.motor().speed());

  s.radio.setSwitchedOn(SimulatedLego::kTrain, true);
  s.run(20000);
  TEST_ASSERT_TRUE(s.train()->connected());
  TEST_ASSERT_EQUAL_PTR(motor, s.motorDevice());
  TEST_ASSERT_TRUE(motor->connected());
  s.motor().setSpeed(30);
  s.run(50);
  TEST_ASSERT_EQUAL(30, s.radio.power);

  // A button that was held is released when the remote control is gone.
  s.recorder.take();
  s.radio.setSwitchedOn(SimulatedLego::kRemote, false);
  s.radio.dropConnection(s.radio.link(SimulatedLego::kRemote));
  s.run(50);
  ASSERT_LOG("release Handset 1; disconnect Handset; ", s);
}

void test_motor_unplugged_while_off() {
  Setup s;
  s.connectBoth();
  s.radio.hasMotor = false;
  s.radio.dropConnection(s.radio.link(SimulatedLego::kTrain));
  s.run(10000);
  TEST_ASSERT_TRUE(s.train()->connected());
  TEST_ASSERT_NULL(s.motorDevice());
}

// Before the device goes off: nobody is left that could connect to the other.
void test_switch_off_all() {
  Setup s;
  TEST_ASSERT_TRUE(s.lego.allSwitchedOff());
  s.connectBoth();
  s.motor().setSpeed(40);
  s.run(50);
  s.motor().stop();
  s.lego.setUpdateRunning(true);  // as App::stopMotors() does
  s.run(50);
  TEST_ASSERT_FALSE(s.lego.allSwitchedOff());
  s.lego.switchOffAll();
  s.run(100);
  TEST_ASSERT_TRUE(s.lego.allSwitchedOff());
  TEST_ASSERT_EQUAL(127, s.radio.power);
  TEST_ASSERT_EQUAL(3, s.registry.count());  // still known
  TEST_ASSERT_FALSE(s.radio.isScanning());
}

void test_disconnect_on_request() {
  Setup s;
  s.connectBoth();
  TEST_ASSERT_TRUE(s.lego.disconnect(*s.train()));
  s.run(50);
  TEST_ASSERT_NULL(s.train());
  TEST_ASSERT_NULL(s.motorDevice());
  TEST_ASSERT_TRUE(s.lego.found(0).state == FoundDevice::State::Found);

  // Also while it is lost: the search ends.
  s.radio.dropConnection(s.radio.link(SimulatedLego::kRemote));
  s.radio.setSwitchedOn(SimulatedLego::kRemote, false);
  s.run(50);
  TEST_ASSERT_TRUE(s.lego.disconnect(*s.remote()));
  TEST_ASSERT_EQUAL(0, s.registry.count());
  s.radio.setSwitchedOn(SimulatedLego::kRemote, true);
  s.run(30000);
  TEST_ASSERT_EQUAL(0, s.registry.count());

  // And back again.
  s.connectBoth();
  TEST_ASSERT_EQUAL(3, s.registry.count());
}

void test_failed_connection() {
  Setup s;
  s.lego.startScan();
  s.run(100);
  s.radio.setSwitchedOn(SimulatedLego::kTrain, false);
  TEST_ASSERT_TRUE(s.lego.connect(0));
  TEST_ASSERT_TRUE(s.lego.found(0).state == FoundDevice::State::Connecting);
  s.run(100);
  TEST_ASSERT_TRUE(s.lego.found(0).state == FoundDevice::State::Failed);
  TEST_ASSERT_EQUAL(0, s.registry.count());
  TEST_ASSERT_FALSE(s.lego.connect(7));
}

void test_update_blocks_scan_and_motors() {
  Setup s;
  s.connectBoth();
  s.motor().setSpeed(50);
  s.run(50);
  s.radio.setSwitchedOn(SimulatedLego::kRemote, false);
  s.radio.dropConnection(s.radio.link(SimulatedLego::kRemote));
  s.run(1000);
  TEST_ASSERT_TRUE(s.radio.isScanning());  // for the lost remote control

  s.registry.stopAll();
  s.lego.setUpdateRunning(true);
  s.run(200);
  TEST_ASSERT_FALSE(s.radio.isScanning());
  TEST_ASSERT_TRUE(s.lego.motorsStopped());
  TEST_ASSERT_TRUE(s.train()->connected());
  TEST_ASSERT_FALSE(s.lego.startScan());
  TEST_ASSERT_FALSE(s.lego.scanning());
  s.motor().setSpeed(50);
  s.run(60000);
  TEST_ASSERT_EQUAL(0, s.motor().speed());
  TEST_ASSERT_EQUAL(127, s.radio.power);
  TEST_ASSERT_FALSE(s.radio.isScanning());

  // The update failed: everything works again, the lost device is searched as before.
  s.lego.setUpdateRunning(false);
  s.radio.setSwitchedOn(SimulatedLego::kRemote, true);
  s.run(15000);
  TEST_ASSERT_TRUE(s.remote()->connected());
  s.motor().setSpeed(50);
  s.run(50);
  TEST_ASSERT_EQUAL(50, s.radio.power);
}

void test_motor_current() {
  Setup s;
  s.connectBoth();
  TEST_ASSERT_EQUAL(-1, s.lego.current(*s.train()));
  TEST_ASSERT_TRUE(s.lego.monitorCurrent(*s.train(), true));
  s.run(300);
  TEST_ASSERT_EQUAL(35, s.lego.current(*s.train()));  // raw 0x3A, as recorded
  s.radio.send(SimulatedLego::kTrain, {0x45, 59, 0xD5, 0x00});
  s.run(30);
  TEST_ASSERT_EQUAL(127, s.lego.current(*s.train()));
  TEST_ASSERT_TRUE(s.lego.monitorCurrent(*s.train(), false));
  TEST_ASSERT_EQUAL(-1, s.lego.current(*s.train()));
  TEST_ASSERT_FALSE(s.lego.monitorCurrent(*s.remote(), true));
}

// After a restart nothing is connected; the devices are known by ID and name.
void test_known_devices_connect_by_themselves() {
  Setup s;
  s.radio.setSwitchedOn(SimulatedLego::kTrain, false);
  s.radio.setSwitchedOn(SimulatedLego::kRemote, false);
  TEST_ASSERT_TRUE(s.lego.remember("lego-001122334400", FoundDevice::Kind::Hub, "Eisexpress"));
  TEST_ASSERT_TRUE(s.lego.remember("lego-001122334401", FoundDevice::Kind::Remote, "Handset"));
  ASSERT_LOG("add Eisexpress; add Handset; ", s);
  TEST_ASSERT_FALSE(s.train()->connected());
  TEST_ASSERT_EQUAL_STRING(kRemoteType, s.remote()->typeName());
  TEST_ASSERT_FALSE(s.lego.remember("lego-001122334400", FoundDevice::Kind::Hub, "twice"));
  for (const char* id : {"", "servo-1", "lego-0011223344", "lego-00112233440g",
                         "lego-001122334400-p1", "lego-9C9AC04B4B07"}) {
    TEST_ASSERT_FALSE(s.lego.remember(id, FoundDevice::Kind::Hub, "x"));
  }

  s.run(100);
  TEST_ASSERT_TRUE(s.radio.isScanning());
  TEST_ASSERT_FALSE(s.lego.scanning());  // not what the user asked for
  for (int i = 0; i < 20; ++i) {         // for a long time nobody switches them on
    s.radio.expireScan();
    s.run(16000);
  }
  TEST_ASSERT_TRUE(s.radio.isScanning());
  s.radio.setSwitchedOn(SimulatedLego::kRemote, true);
  s.run(1000);
  TEST_ASSERT_TRUE(s.remote()->connected());
  TEST_ASSERT_FALSE(s.train()->connected());
  s.radio.setSwitchedOn(SimulatedLego::kTrain, true);
  s.radio.expireScan();
  s.run(17000);
  TEST_ASSERT_TRUE(s.train()->connected());
  TEST_ASSERT_EQUAL_STRING("zug", s.train()->name());
  TEST_ASSERT_EQUAL(0, s.lego.foundCount());
  s.motor().setSpeed(30);
  s.run(50);
  TEST_ASSERT_EQUAL(30, s.radio.power);
  TEST_ASSERT_FALSE(s.radio.isScanning());

  // Lost later: as always.
  s.radio.dropConnection(s.radio.link(SimulatedLego::kTrain));
  s.run(10000);
  TEST_ASSERT_TRUE(s.train()->connected());
}

void test_pauses_between_the_searches_become_longer() {
  Setup s;
  s.radio.setSwitchedOn(SimulatedLego::kTrain, false);
  s.lego.remember("lego-001122334400", FoundDevice::Kind::Hub, "zug");
  s.run(50);
  for (uint32_t pause : {500, 1000, 2000, 5000, 10000, 15000, 15000}) {
    TEST_ASSERT_TRUE(s.radio.isScanning());
    TEST_ASSERT_EQUAL(5000, s.radio.scanDuration());
    s.radio.expireScan();
    s.run(pause - 50);
    TEST_ASSERT_FALSE(s.radio.isScanning());
    s.run(150);
  }
}

void test_known_devices_and_the_search_of_the_user() {
  Setup s;
  s.lego.remember("lego-001122334400", FoundDevice::Kind::Hub, "zug");
  s.radio.setSwitchedOn(SimulatedLego::kTrain, false);
  s.run(100);
  TEST_ASSERT_TRUE(s.lego.startScan());
  TEST_ASSERT_TRUE(s.lego.scanning());
  s.run(100);
  TEST_ASSERT_EQUAL(1, s.lego.foundCount());  // only the remote control
  TEST_ASSERT_FALSE(s.remote());              // new: not without being asked
  s.radio.setSwitchedOn(SimulatedLego::kTrain, true);
  s.run(30);
  TEST_ASSERT_EQUAL(2, s.lego.foundCount());
  TEST_ASSERT_TRUE(s.lego.found(1).state != FoundDevice::State::Found);
  s.run(1000);
  TEST_ASSERT_TRUE(s.lego.found(1).state == FoundDevice::State::Connected);
  TEST_ASSERT_TRUE(s.train()->connected());
  s.lego.stopScan();
  s.run(100);
  TEST_ASSERT_FALSE(s.radio.isScanning());
}

void test_forgotten_while_it_is_being_connected() {
  Setup s;
  s.lego.remember("lego-001122334400", FoundDevice::Kind::Hub, "zug");
  s.radio.setConnectHangs(true);
  s.run(200);
  TEST_ASSERT_FALSE(s.train()->connected());
  TEST_ASSERT_TRUE(s.lego.disconnect(*s.train()));
  TEST_ASSERT_EQUAL(0, s.registry.count());
  s.radio.setConnectHangs(false);
  s.run(30000);
  TEST_ASSERT_EQUAL(0, s.registry.count());
  TEST_ASSERT_FALSE(s.radio.isScanning());
}

void test_known_devices_need_the_places() {
  Setup s;
  for (const char* id :
       {"lego-000000000001", "lego-000000000002", "lego-000000000003", "lego-000000000004"}) {
    TEST_ASSERT_TRUE(s.lego.remember(id, FoundDevice::Kind::Hub, "x"));
  }
  TEST_ASSERT_FALSE(s.lego.remember("lego-000000000005", FoundDevice::Kind::Hub, "x"));
  s.lego.startScan();
  s.run(100);
  TEST_ASSERT_FALSE(s.lego.connect(0));
  TEST_ASSERT_TRUE(s.lego.disconnect(*s.registry.at(0)));
  TEST_ASSERT_TRUE(s.lego.connect(0));
  s.run(1000);
  TEST_ASSERT_TRUE(s.train()->connected());
}

// Set right after the connection, before the hub has announced its light.
void test_color_waits_for_the_light() {
  Setup s;
  class Painter : public DeviceListener {
   public:
    void onDeviceEvent(const DeviceEvent& event) override {
      auto* light = event.device->as<RgbCapability>();
      if (event.type == DeviceEvent::Type::Connected && light) light->setColor(Color::Purple);
    }
  } painter;
  s.registry.addListener(painter);
  s.connectBoth();
  TEST_ASSERT_EQUAL(2, s.radio.led);
}

// --- Self-test --------------------------------------------------------------------------

// A person who does what the display asks for.
class Person : public selftest::Prompt {
 public:
  explicit Person(SimulatedLego& radio) : radio_(radio) {}
  bool hasTouch() const override { return true; }
  void showTarget(const selftest::Rect&) override {}
  void showQuestion(selftest::Question question) override {
    if (question == selftest::Question::HoldTrain && !holdsTrain) {
      answer_ = selftest::Answer::No;
    } else {
      answer_ = selftest::Answer::Yes;
    }
    fresh_ = true;
  }
  void showInstruction(selftest::Instruction instruction, int detail) override {
    if (!present) return;
    if (instruction == selftest::Instruction::SwitchOnDevices) {
      radio_.setSwitchedOn(SimulatedLego::kTrain, true);
      radio_.setSwitchedOn(SimulatedLego::kRemote, true);
    } else if (instruction == selftest::Instruction::SwitchOnHub) {
      radio_.setSwitchedOn(SimulatedLego::kTrain, true);
    } else if (instruction == selftest::Instruction::PressKey) {
      press(swapsSides && detail > 0 ? (detail + 2) % 6 + 1 : detail);
    }
  }
  void clear() override {}
  bool takeTouch(selftest::Point&) override { return false; }
  selftest::Answer takeAnswer() override {
    const bool stale = !fresh_;
    fresh_ = false;
    return stale || !present ? selftest::Answer::None : answer_;
  }

  bool present = true;
  bool holdsTrain = true;
  bool swapsSides = false;

 private:
  void press(int key) {
    if (key == 0) {
      radio_.pressGreen(true);
      radio_.pressGreen(false);
      return;
    }
    constexpr int kValues[] = {0x01, 0x7F, 0xFF};
    radio_.press((key - 1) / 3, kValues[(key - 1) % 3]);
    radio_.press((key - 1) / 3, 0x00);
  }
  SimulatedLego& radio_;
  selftest::Answer answer_ = selftest::Answer::None;
  bool fresh_ = false;
};

struct TestRun : Setup {
  LegoTestBench bench{lego, registry};
  Person person{radio};
  ConnectStep connect{"connect-devices", bench, 60000};
  MotorFoundStep motorFound{"connect-motor", bench};
  HoldTrainStep hold{"motor-hold", bench, 60000};
  MotorStep forward{"motor-forward", bench, MotorStep::Kind::Stop, 50};
  MotorStep backward{"motor-backward", bench, MotorStep::Kind::Stop, -50};
  MotorStep tempo{"motor-tempo", bench, MotorStep::Kind::Tempo, 0};
  MotorStep emergency{"motor-emergency", bench, MotorStep::Kind::EmergencyStop, 50};
  LightsStep lights{"light-colors", bench, 60000};
  KeyStep green{"keys-green", bench, RemoteKey::Green, 60000};
  KeyStep plus{"keys-a-plus", bench, RemoteKey::APlus, 60000};
  KeyStep stop{"keys-b-stop", bench, RemoteKey::BStop, 60000};
  SwitchOffStep off{"off-hub", bench};
  ReconnectStep back{"off-back", bench, 90000};
  selftest::Step* steps[13] = {&connect, &motorFound, &hold,   &forward, &backward,
                               &tempo,   &emergency,  &lights, &green,   &plus,
                               &stop,    &off,        &back};
  selftest::Suite suite = {"lego", steps, 13};
  selftest::Runner runner{&suite, 1, person};

  void runTest(uint32_t durationMs, const selftest::RunOptions& options = selftest::RunOptions()) {
    runner.start(nowMs, options);
    continueTest(durationMs);
  }
  void continueTest(uint32_t durationMs) {
    for (uint32_t elapsed = 0; elapsed < durationMs && !runner.finished(); elapsed += 10) {
      run(10);
      runner.tick(nowMs);
    }
  }
  const char* report() {
    static char text[2048];
    runner.report(text, sizeof(text));
    return text;
  }
};

void test_self_test_passes_with_working_devices() {
  TestRun s;
  s.radio.setSwitchedOn(SimulatedLego::kTrain, false);  // until the display asks for them
  s.radio.setSwitchedOn(SimulatedLego::kRemote, false);
  s.runTest(120000);
  TEST_ASSERT_TRUE_MESSAGE(s.runner.passed(), s.report());
  TEST_ASSERT_EQUAL(13, s.runner.passCount());
  TEST_ASSERT_NOT_NULL(strstr(s.forward.detail(), "off 35, on 100 mA, stopped in "));
  TEST_ASSERT_NOT_NULL(strstr(s.tempo.detail(), "off 35, 30 % 74 mA, 80 % 140 mA"));
  TEST_ASSERT_TRUE(s.lego.motorsStopped());
}

void test_self_test_ignores_the_top_speed_of_the_settings() {
  TestRun s;
  s.connectBoth();
  s.motor().setMaxSpeed(20);
  selftest::RunOptions options;
  strcpy(options.skipGroups, "light,keys,off");
  s.runTest(120000, options);
  TEST_ASSERT_TRUE_MESSAGE(s.runner.passed(), s.report());
  TEST_ASSERT_NOT_NULL(strstr(s.tempo.detail(), "30 % 74 mA, 80 % 140 mA"));
  TEST_ASSERT_EQUAL(20, s.motor().maxSpeed());
}

void test_self_test_finds_a_motor_that_does_not_run() {
  TestRun s;
  s.radio.motorBlocked = true;
  s.runTest(120000);
  TEST_ASSERT_EQUAL_MESSAGE(4, s.runner.failCount(), s.report());
  TEST_ASSERT_EQUAL_STRING("current off 35, on 35 mA: motor does not run", s.forward.detail());
  TEST_ASSERT_EQUAL(127, s.radio.power);  // stopped nevertheless
}

void test_self_test_without_current_values() {
  TestRun s;
  s.radio.reportsCurrent = false;
  s.runTest(120000);
  TEST_ASSERT_EQUAL_STRING("no values of the current", s.forward.detail());
}

void test_self_test_motor_needs_someone_who_holds_the_train() {
  TestRun s;
  s.person.holdsTrain = false;
  s.runTest(120000);
  TEST_ASSERT_EQUAL_STRING("nobody holds the train", s.forward.detail());
  TEST_ASSERT_FALSE(s.radio.everRan);

  // The same if the group was not left out completely.
  s.person.holdsTrain = true;
  selftest::RunOptions options;
  strcpy(options.skipGroups, "motor,light,off");
  s.runTest(120000, options);
  TEST_ASSERT_TRUE_MESSAGE(s.runner.passed(), s.report());
  TEST_ASSERT_EQUAL(5, s.runner.passCount());
  TEST_ASSERT_FALSE(s.radio.everRan);
}

void test_self_test_wrong_keys() {
  TestRun s;
  s.person.swapsSides = true;
  s.runTest(300000);
  TEST_ASSERT_EQUAL_STRING("b+ reported instead of a+", s.plus.detail());
  TEST_ASSERT_TRUE(s.runner.status(8) == selftest::Status::Pass);  // the green one
  TEST_ASSERT_FALSE(s.runner.passed());
}

class OtherRemote : public Device {
 public:
  OtherRemote() : Device("lego-other", kRemoteType, kRemoteType) {}
};

void test_self_test_ignores_other_remote_controls() {
  TestRun s;
  s.connectBoth();
  OtherRemote other;
  s.registry.add(other);
  s.registry.notify({DeviceEvent::Type::ButtonPressed, &other, CapabilityType::Buttons, 1});
  TEST_ASSERT_EQUAL(-1, s.bench.pressedKey);
  s.registry.notify({DeviceEvent::Type::ButtonPressed, s.remote(), CapabilityType::Buttons, 1});
  TEST_ASSERT_EQUAL(1, s.bench.pressedKey);
}

void test_self_test_with_nobody_there_ends_soon() {
  TestRun s;
  s.person.present = false;
  s.radio.setSwitchedOn(SimulatedLego::kRemote, false);
  s.runTest(70000);
  TEST_ASSERT_TRUE(s.runner.finished());
  TEST_ASSERT_FALSE(s.runner.passed());
  TEST_ASSERT_EQUAL_STRING("remote control missing", s.connect.detail());
  TEST_ASSERT_FALSE(s.radio.everRan);
}

void test_self_test_motor_stopped_by_an_update() {
  TestRun s;
  MotorStep update("update-stop", s.bench, MotorStep::Kind::Update, 50);
  selftest::Step* steps[] = {&s.connect, &s.hold, &update};
  selftest::Suite suite = {"lego-update", steps, 3};
  selftest::Runner runner(&suite, 1, s.person);
  runner.start(nowMs);
  for (int i = 0; i < 1000; ++i) {
    s.run(10);
    runner.tick(nowMs);
  }
  TEST_ASSERT_TRUE(runner.running());
  TEST_ASSERT_EQUAL(50, s.radio.power);
  s.registry.stopAll();  // as App::stopMotorsForUpdate()
  s.lego.setUpdateRunning(true);
  for (int i = 0; i < 100 && !runner.finished(); ++i) {
    s.run(10);
    runner.tick(nowMs);
  }
  TEST_ASSERT_TRUE_MESSAGE(runner.passed(), update.detail());

  // A run that is started again in the middle leaves no motor running.
  s.lego.setUpdateRunning(false);
  runner.start(nowMs);
  for (int i = 0; i < 1000; ++i) {
    s.run(10);
    runner.tick(nowMs);
  }
  TEST_ASSERT_EQUAL(50, s.radio.power);
  runner.start(nowMs);
  s.run(100);
  TEST_ASSERT_EQUAL(127, s.radio.power);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_scan_lists_devices);
  RUN_TEST(test_hub_becomes_composite_device);
  RUN_TEST(test_motor_commands);
  RUN_TEST(test_nothing_is_lost_when_the_queue_is_full);
  RUN_TEST(test_unconfirmed_stop_is_repeated);
  RUN_TEST(test_led_colors);
  RUN_TEST(test_color_does_not_shorten_the_drive);
  RUN_TEST(test_color_does_not_delay_the_stop);
  RUN_TEST(test_remote_buttons);
  RUN_TEST(test_battery_changes);
  RUN_TEST(test_plug_and_unplug);
  RUN_TEST(test_lost_hub_stays_and_returns);
  RUN_TEST(test_motor_unplugged_while_off);
  RUN_TEST(test_switch_off_all);
  RUN_TEST(test_disconnect_on_request);
  RUN_TEST(test_failed_connection);
  RUN_TEST(test_update_blocks_scan_and_motors);
  RUN_TEST(test_motor_current);
  RUN_TEST(test_known_devices_connect_by_themselves);
  RUN_TEST(test_pauses_between_the_searches_become_longer);
  RUN_TEST(test_known_devices_and_the_search_of_the_user);
  RUN_TEST(test_forgotten_while_it_is_being_connected);
  RUN_TEST(test_known_devices_need_the_places);
  RUN_TEST(test_color_waits_for_the_light);
  RUN_TEST(test_self_test_passes_with_working_devices);
  RUN_TEST(test_self_test_ignores_the_top_speed_of_the_settings);
  RUN_TEST(test_self_test_finds_a_motor_that_does_not_run);
  RUN_TEST(test_self_test_without_current_values);
  RUN_TEST(test_self_test_motor_needs_someone_who_holds_the_train);
  RUN_TEST(test_self_test_wrong_keys);
  RUN_TEST(test_self_test_ignores_other_remote_controls);
  RUN_TEST(test_self_test_with_nobody_there_ends_soon);
  RUN_TEST(test_self_test_motor_stopped_by_an_update);
  return UNITY_END();
}
