// Remote controls that operate motors and lights, and what is remembered about devices.
#include <unity.h>

#include <cstring>
#include <string>

#include "../test_devices/fake_device.h"
#include "../test_storage/memory_store.h"
#include "bridge/remote_bridge.h"
#include "pairing/pairings.h"

using namespace lpu;

namespace {

class FakeLight : public LightCapability {
 public:
  void setBrightness(int percent) override { value = percent; }
  int brightness() const override { return value; }
  int value = 0;
};
class FakeRgb : public RgbCapability {
 public:
  void setColor(Color color) override {
    value = color;
    ++changes;
  }
  Color value = Color::Off;
  int changes = 0;
};

class FakeHub : public Device {
 public:
  FakeHub(const char* id, const char* type, const char* name) : Device(id, type, type) {
    snprintf(name_, sizeof(name_), "%s", name);
    addCapability(rgb);
  }
  const char* name() const override { return name_; }
  bool connected() const override { return isConnected; }
  FakeRgb rgb;
  bool isConnected = true;

 private:
  char name_[32];
};

class FakePort : public Device {
 public:
  FakePort(const char* id, FakeHub& hub, bool isMotor)
      : Device(id, isMotor ? "motor" : "light", "port", &hub), hub_(hub) {
    if (isMotor) {
      addCapability(motor);
    } else {
      addCapability(light);
    }
  }
  bool connected() const override { return hub_.isConnected; }
  FakeMotor motor;
  FakeLight light;

 private:
  FakeHub& hub_;
};

class FakeDiscovery : public DeviceDiscovery {
 public:
  bool startScan() override { return false; }
  void stopScan() override {}
  bool scanning() const override { return false; }
  size_t foundCount() const override { return 0; }
  const FoundDevice& found(size_t) const override { return none_; }
  bool connect(size_t) override { return false; }
  bool remember(const char* id, FoundDevice::Kind kind, const char* name) override {
    remembered += std::string(kind == FoundDevice::Kind::Remote ? "remote " : "hub ") + id + " " +
                  name + "; ";
    return true;
  }
  bool disconnect(Device& device) override {
    disconnected += std::string(device.id()) + "; ";
    return true;
  }
  std::string remembered;
  std::string disconnected;

 private:
  FoundDevice none_;
};

// --- Bridge -----------------------------------------------------------------------------

struct Setup {
  DeviceRegistry registry;
  Engine engine{registry};
  RemoteBridge bridge{registry, engine};
  FakeHub train{"lego-1", kHubType, "zug"};
  FakePort motor{"lego-1-p1", train, true};
  FakePort light{"lego-1-p0", train, false};
  FakeHub crane{"lego-2", kHubType, "kran"};
  FakePort craneMotor{"lego-2-p0", crane, true};
  FakeHub remote{"lego-3", kRemoteType, "Handset"};
  FakeHub otherRemote{"lego-4", kRemoteType, "Handset"};

  void addAll() {
    for (Device* device : std::initializer_list<Device*>{&train, &light, &motor, &crane,
                                                         &craneMotor, &remote, &otherRemote}) {
      TEST_ASSERT_TRUE(registry.add(*device));
    }
  }
  void press(RemoteKey key, Device* from = nullptr) {
    Device* device = from ? from : &remote;
    const auto value = static_cast<int32_t>(key);
    registry.notify({DeviceEvent::Type::ButtonPressed, device, CapabilityType::Buttons, value});
    registry.notify({DeviceEvent::Type::ButtonReleased, device, CapabilityType::Buttons, value});
  }
  void report(DeviceEvent::Type type, Device& device) {
    registry.notify({type, &device, CapabilityType::Motor, 0});
  }
};

struct BridgeSetup : Setup {
  RemoteAssignment assignment;

  BridgeSetup() {
    addAll();
    TEST_ASSERT_TRUE(bridge.begin());
    strcpy(assignment.remote, "lego-3");
    strcpy(assignment.targets[0], "lego-1-p1");
    strcpy(assignment.targets[1], "lego-1-p0");
    bridge.setAssignments(&assignment, 1);
  }
};

void test_next_step() {
  TEST_ASSERT_EQUAL(10, nextStep(0, 10, true, -100, 100));
  TEST_ASSERT_EQUAL(-10, nextStep(0, 10, false, -100, 100));
  TEST_ASSERT_EQUAL(0, nextStep(-10, 10, true, -100, 100));
  TEST_ASSERT_EQUAL(0, nextStep(10, 10, false, -100, 100));
  // Between two steps, e.g. set with the slider of the display.
  TEST_ASSERT_EQUAL(50, nextStep(47, 10, true, -100, 100));
  TEST_ASSERT_EQUAL(40, nextStep(47, 10, false, -100, 100));
  TEST_ASSERT_EQUAL(-40, nextStep(-47, 10, true, -100, 100));
  TEST_ASSERT_EQUAL(-50, nextStep(-47, 10, false, -100, 100));
  // Limits that are not a multiple of the step.
  TEST_ASSERT_EQUAL(55, nextStep(50, 10, true, -55, 55));
  TEST_ASSERT_EQUAL(50, nextStep(55, 10, false, -55, 55));
  TEST_ASSERT_EQUAL(-55, nextStep(-55, 10, false, -55, 55));
  TEST_ASSERT_EQUAL(0, nextStep(0, 10, false, 0, 100));
  TEST_ASSERT_EQUAL(5, nextStep(5, 0, true, 0, 100));
}

void test_plus_and_minus() {
  BridgeSetup s;
  for (int speed = 10; speed <= 100; speed += 10) {
    s.press(RemoteKey::APlus);
    TEST_ASSERT_EQUAL(speed, s.motor.motor.speed());
  }
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(100, s.motor.motor.speed());
  for (int speed = 90; speed >= -100; speed -= 10) {
    s.press(RemoteKey::AMinus);
    TEST_ASSERT_EQUAL(speed, s.motor.motor.speed());
  }
  s.press(RemoteKey::AMinus);
  TEST_ASSERT_EQUAL(-100, s.motor.motor.speed());
  TEST_ASSERT_EQUAL(0, s.craneMotor.motor.speed());

  s.assignment.stepPercent = 25;
  s.bridge.setAssignments(&s.assignment, 1);
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(-75, s.motor.motor.speed());
}

void test_red_stops_only_its_side() {
  BridgeSetup s;
  strcpy(s.assignment.targets[1], "lego-2-p0");  // a second hub
  s.bridge.setAssignments(&s.assignment, 1);
  s.press(RemoteKey::APlus);
  s.press(RemoteKey::BMinus);
  TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
  TEST_ASSERT_EQUAL(-10, s.craneMotor.motor.speed());
  s.press(RemoteKey::AStop);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  TEST_ASSERT_EQUAL(-10, s.craneMotor.motor.speed());
  s.press(RemoteKey::BStop);
  TEST_ASSERT_EQUAL(0, s.craneMotor.motor.speed());
  // A stop is always sent, also if the motor seems to stand still.
  const int stops = s.motor.motor.stops;
  s.press(RemoteKey::AStop);
  TEST_ASSERT_EQUAL(stops + 1, s.motor.motor.stops);
}

void test_light() {
  BridgeSetup s;
  s.press(RemoteKey::BMinus);
  TEST_ASSERT_EQUAL(0, s.light.light.value);
  for (int i = 0; i < 12; ++i) s.press(RemoteKey::BPlus);
  TEST_ASSERT_EQUAL(100, s.light.light.value);
  s.press(RemoteKey::BMinus);
  TEST_ASSERT_EQUAL(90, s.light.light.value);
  s.press(RemoteKey::BStop);
  TEST_ASSERT_EQUAL(0, s.light.light.value);
}

void test_green_is_the_emergency_stop() {
  BridgeSetup s;
  s.press(RemoteKey::APlus);
  s.craneMotor.motor.setSpeed(70);  // not operated by this remote control
  s.press(RemoteKey::Green);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  TEST_ASSERT_EQUAL(0, s.craneMotor.motor.speed());
  s.assignment.greenStops = false;
  s.bridge.setAssignments(&s.assignment, 1);
  s.press(RemoteKey::APlus);
  s.press(RemoteKey::Green);
  TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
}

void test_speed_limit() {
  BridgeSetup s;
  s.motor.motor.setMaxSpeed(35);
  for (int i = 0; i < 6; ++i) s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(35, s.motor.motor.speed());
  s.press(RemoteKey::AMinus);
  TEST_ASSERT_EQUAL(30, s.motor.motor.speed());
  for (int i = 0; i < 9; ++i) s.press(RemoteKey::AMinus);
  TEST_ASSERT_EQUAL(-35, s.motor.motor.speed());
  // Everyone keeps to it, and a motor that is faster slows down.
  s.motor.motor.setSpeed(100);
  TEST_ASSERT_EQUAL(35, s.motor.motor.speed());
  s.motor.motor.setMaxSpeed(20);
  TEST_ASSERT_EQUAL(20, s.motor.motor.speed());
}

void test_only_assigned_remotes() {
  BridgeSetup s;
  s.press(RemoteKey::APlus, &s.otherRemote);
  s.press(RemoteKey::Green, &s.train);  // the button of a hub
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  s.train.isConnected = false;
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  s.registry.remove(s.train);  // together with motor and light
  s.press(RemoteKey::APlus);
  s.press(RemoteKey::BPlus);
}

void test_lost_remote_stops_what_it_drives() {
  BridgeSetup s;
  s.press(RemoteKey::APlus);
  s.report(DeviceEvent::Type::Disconnected, s.otherRemote);
  TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
  s.report(DeviceEvent::Type::Disconnected, s.remote);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  // Somebody has taken over at the display.
  s.press(RemoteKey::APlus);
  s.motor.motor.setSpeed(60);
  s.report(DeviceEvent::Type::Disconnected, s.remote);
  TEST_ASSERT_EQUAL(60, s.motor.motor.speed());
  for (int i = 0; i < 3; ++i) s.press(RemoteKey::APlus);
  s.motor.motor.setSpeed(20);  // slower, but still somebody else
  s.report(DeviceEvent::Type::Disconnected, s.remote);
  TEST_ASSERT_EQUAL(20, s.motor.motor.speed());
}

void test_lost_remote_after_the_limit_was_lowered() {
  for (RemoteKey key : {RemoteKey::APlus, RemoteKey::AMinus}) {
    BridgeSetup s;
    for (int i = 0; i < 8; ++i) s.press(key);
    s.motor.motor.setMaxSpeed(50);
    TEST_ASSERT_NOT_EQUAL(0, s.motor.motor.speed());
    s.report(DeviceEvent::Type::Disconnected, s.remote);
    TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  }
}

void test_changing_the_assignment_stops_the_former_motor() {
  BridgeSetup s;
  s.press(RemoteKey::APlus);
  s.assignment.greenStops = false;  // something else changes: keeps going
  s.bridge.setAssignments(&s.assignment, 1);
  TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
  strcpy(s.assignment.targets[0], "lego-2-p0");
  s.bridge.setAssignments(&s.assignment, 1);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
}

void test_not_in_use() {
  BridgeSetup s;
  s.press(RemoteKey::APlus);
  s.bridge.setEnabled(false);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  s.press(RemoteKey::APlus);
  s.press(RemoteKey::Green);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  s.bridge.setEnabled(true);
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
}

void test_same_color_on_remote_and_hub() {
  BridgeSetup s;
  strcpy(s.assignment.targets[1], "lego-2-p0");
  s.assignment.color = Color::Purple;
  s.bridge.setAssignments(&s.assignment, 1);
  s.bridge.update();
  TEST_ASSERT_TRUE(s.remote.rgb.value == Color::Purple);
  TEST_ASSERT_TRUE(s.train.rgb.value == Color::Purple);
  TEST_ASSERT_TRUE(s.crane.rgb.value == Color::Purple);
  TEST_ASSERT_EQUAL(0, s.otherRemote.rgb.changes);
  const int changes = s.train.rgb.changes;
  s.bridge.update();
  TEST_ASSERT_EQUAL(changes, s.train.rgb.changes);  // only when something happens
  s.report(DeviceEvent::Type::Connected, s.train);
  s.bridge.update();
  TEST_ASSERT_EQUAL(changes + 1, s.train.rgb.changes);

  s.assignment.targets[1][0] = '\0';
  s.bridge.setAssignments(&s.assignment, 1);
  s.bridge.update();
  TEST_ASSERT_TRUE(s.crane.rgb.value == Color::Off);
  TEST_ASSERT_TRUE(s.train.rgb.value == Color::Purple);

  s.train.rgb.value = Color::Green;  // by a self-test
  s.bridge.setEnabled(false);
  s.bridge.update();
  TEST_ASSERT_TRUE(s.train.rgb.value == Color::Green);
  s.bridge.setEnabled(true);
  s.bridge.update();
  TEST_ASSERT_TRUE(s.train.rgb.value == Color::Purple);
}

// --- Pairings ---------------------------------------------------------------------------

struct PairingSetup : Setup {
  MemoryStore& store;
  Pairings pairings;
  FakeDiscovery discovery;

  explicit PairingSetup(MemoryStore& memory) : store(memory), pairings(memory, registry, bridge) {
    TEST_ASSERT_TRUE(bridge.begin());
    pairings.begin();
    pairings.searchKnown(discovery);
  }
  void connect(Device& device) {
    registry.add(device);
    report(DeviceEvent::Type::Connected, device);
    pairings.update();
  }
};

void test_new_devices_work_and_are_remembered() {
  MemoryStore store;
  {
    PairingSetup s(store);
    TEST_ASSERT_EQUAL(0, store.writes);
    s.connect(s.remote);
    s.connect(s.train);
    s.connect(s.light);
    s.connect(s.motor);
    TEST_ASSERT_EQUAL(2, s.pairings.config().count());
    TEST_ASSERT_EQUAL(2, s.pairings.connectedCount());
    s.press(RemoteKey::APlus);
    TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
    s.press(RemoteKey::BPlus);
    TEST_ASSERT_EQUAL(10, s.light.light.value);
    s.bridge.update();
    TEST_ASSERT_TRUE(s.train.rgb.value == Color::Blue && s.remote.rgb.value == Color::Blue);
    const int writes = store.writes;
    s.report(DeviceEvent::Type::Disconnected, s.train);
    s.connect(s.train);
    TEST_ASSERT_EQUAL(writes, store.writes);  // nothing new: spare the flash
  }
  // After a restart: both are searched, and the motor is on side A whatever comes first.
  PairingSetup s(store);
  TEST_ASSERT_EQUAL_STRING("remote lego-3 Handset; hub lego-1 zug; ",
                           s.discovery.remembered.c_str());
  TEST_ASSERT_EQUAL(0, s.pairings.connectedCount());
  s.connect(s.crane);
  s.connect(s.craneMotor);
  s.connect(s.train);
  s.connect(s.motor);
  s.connect(s.remote);
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
  TEST_ASSERT_EQUAL(0, s.craneMotor.motor.speed());
}

void test_second_hub_gets_side_b() {
  MemoryStore store;
  PairingSetup s(store);
  s.connect(s.train);
  s.connect(s.motor);
  s.connect(s.remote);
  s.connect(s.crane);
  s.connect(s.craneMotor);
  s.press(RemoteKey::BMinus);
  TEST_ASSERT_EQUAL(-10, s.craneMotor.motor.speed());
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
  // Another remote control finds nothing that is free.
  s.connect(s.otherRemote);
  TEST_ASSERT_TRUE(s.pairings.find(s.otherRemote)->sides[0].mode == SideTarget::Mode::Automatic);
  TEST_ASSERT_EQUAL_STRING("remote2", s.pairings.find(s.otherRemote)->role);
  s.bridge.update();
  TEST_ASSERT_TRUE(s.otherRemote.rgb.value == Color::Yellow);
}

void test_device_that_is_only_searched_is_not_paired() {
  MemoryStore store;
  PairingSetup s(store);
  s.train.isConnected = false;
  s.registry.add(s.train);
  s.pairings.update();
  TEST_ASSERT_EQUAL(0, s.pairings.config().count());
}

void test_settings_are_stored_and_applied() {
  MemoryStore store;
  {
    PairingSetup s(store);
    s.connect(s.train);
    s.connect(s.motor);
    s.connect(s.remote);
    TEST_ASSERT_TRUE(s.pairings.rename("lego-1", "Eisexpress"));
    TEST_ASSERT_FALSE(s.pairings.rename("lego-1", "  "));
    TEST_ASSERT_FALSE(s.pairings.rename("lego-9", "x"));
    TEST_ASSERT_EQUAL_STRING("Eisexpress", s.pairings.nameOf(s.train));
    s.pairings.setSymbol("lego-1", DeviceSymbol::Rocket);
    s.motor.motor.setSpeed(80);
    s.pairings.setMotorLimit("lego-1-p1", 40);
    TEST_ASSERT_EQUAL(40, s.motor.motor.speed());
    s.pairings.setTarget("lego-3", 1, "lego-1-p1");
    s.pairings.setTarget("lego-3", 0, "");
    s.pairings.setTarget("lego-3", 2, "");
    s.pairings.setStep("lego-3", 20);
    s.pairings.setGreenStops("lego-3", false);
    s.pairings.update();
  }
  PairingSetup s(store);
  s.connect(s.train);
  s.connect(s.motor);
  s.connect(s.remote);
  TEST_ASSERT_EQUAL_STRING("Eisexpress", s.pairings.nameOf(s.train));
  TEST_ASSERT_TRUE(s.pairings.find(s.train)->symbol == DeviceSymbol::Rocket);
  s.motor.motor.setSpeed(100);
  TEST_ASSERT_EQUAL(40, s.motor.motor.speed());
  s.motor.motor.stop();
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  s.press(RemoteKey::BPlus);
  s.press(RemoteKey::Green);
  TEST_ASSERT_EQUAL(20, s.motor.motor.speed());
}

void test_removed_motor_does_not_come_back_on_the_other_side() {
  MemoryStore store;
  PairingSetup s(store);
  s.connect(s.train);
  s.connect(s.motor);
  s.connect(s.remote);
  s.pairings.setTarget("lego-3", 0, "");
  s.connect(s.train);
  for (int side : {0, 1}) {
    TEST_ASSERT_TRUE(s.pairings.find(s.remote)->sides[side].mode == SideTarget::Mode::None);
  }
}

void test_forget() {
  MemoryStore store;
  PairingSetup s(store);
  s.connect(s.train);
  s.connect(s.motor);
  s.connect(s.remote);
  s.pairings.setMotorLimit("lego-1-p1", 40);
  s.press(RemoteKey::APlus);
  s.pairings.forget("lego-1", s.discovery);
  TEST_ASSERT_EQUAL(0, s.motor.motor.speed());
  TEST_ASSERT_EQUAL_STRING("lego-1; ", s.discovery.disconnected.c_str());
  s.report(DeviceEvent::Type::Connected, s.remote);  // before the hub is gone
  TEST_ASSERT_TRUE(s.pairings.find(s.remote)->sides[0].mode == SideTarget::Mode::Automatic);
  s.registry.remove(s.train);
  s.pairings.update();
  TEST_ASSERT_NULL(strstr(store.values["devices"].c_str(), "lego-1"));
  // A new hub takes over its place.
  s.connect(s.crane);
  s.connect(s.craneMotor);
  TEST_ASSERT_EQUAL_STRING("train1", s.pairings.find(s.crane)->role);
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(10, s.craneMotor.motor.speed());
}

void test_store_that_does_not_work() {
  MemoryStore store;
  store.values["devices"] = "\x01\x02";
  store.works = false;
  PairingSetup s(store);
  s.connect(s.train);
  s.connect(s.motor);
  s.connect(s.remote);
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(10, s.motor.motor.speed());
  const int writes = store.writes;
  s.pairings.update();
  TEST_ASSERT_EQUAL(writes, store.writes);  // not again and again
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_next_step);
  RUN_TEST(test_plus_and_minus);
  RUN_TEST(test_red_stops_only_its_side);
  RUN_TEST(test_light);
  RUN_TEST(test_green_is_the_emergency_stop);
  RUN_TEST(test_speed_limit);
  RUN_TEST(test_only_assigned_remotes);
  RUN_TEST(test_lost_remote_stops_what_it_drives);
  RUN_TEST(test_lost_remote_after_the_limit_was_lowered);
  RUN_TEST(test_changing_the_assignment_stops_the_former_motor);
  RUN_TEST(test_not_in_use);
  RUN_TEST(test_same_color_on_remote_and_hub);
  RUN_TEST(test_new_devices_work_and_are_remembered);
  RUN_TEST(test_second_hub_gets_side_b);
  RUN_TEST(test_device_that_is_only_searched_is_not_paired);
  RUN_TEST(test_settings_are_stored_and_applied);
  RUN_TEST(test_removed_motor_does_not_come_back_on_the_other_side);
  RUN_TEST(test_forget);
  RUN_TEST(test_store_that_does_not_work);
  return UNITY_END();
}
