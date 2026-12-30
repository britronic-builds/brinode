#include <unity.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "fake_device.h"

using namespace lpu;

namespace {

class RecordingListener : public DeviceListener {
 public:
  void onDeviceEvent(const DeviceEvent& event) override {
    events.push_back({event.type, event.device->id(), event.value});
  }
  struct Entry {
    DeviceEvent::Type type;
    std::string id;
    int32_t value;
  };
  std::vector<Entry> events;
};

void test_capability_lookup() {
  FakeDevice device("train1", FakeDevice::kMotor | FakeDevice::kColorSensor);
  TEST_ASSERT_EQUAL(2, device.capabilityCount());
  TEST_ASSERT_TRUE(device.has(CapabilityType::Motor));
  TEST_ASSERT_FALSE(device.has(CapabilityType::Servo));
  TEST_ASSERT_NULL(device.as<ServoCapability>());
  TEST_ASSERT_NULL(device.capabilityAt(2));

  device.as<MotorCapability>()->setSpeed(-40);
  TEST_ASSERT_EQUAL(-40, device.motor.speed());
  device.sensor.value = Color::Red;
  TEST_ASSERT_TRUE(device.as<ColorSensorCapability>()->color() == Color::Red);
}

void test_capability_once_per_type() {
  FakeDevice device("d", FakeDevice::kMotor);
  FakeMotor second;
  TEST_ASSERT_FALSE(device.addCapability(second));
  TEST_ASSERT_EQUAL(1, device.capabilityCount());
}

void test_names_match_documentation() {
  TEST_ASSERT_EQUAL_STRING("motor", capabilityName(CapabilityType::Motor));
  TEST_ASSERT_EQUAL_STRING("colorSensor", capabilityName(CapabilityType::ColorSensor));
  TEST_ASSERT_EQUAL_STRING("sound", capabilityName(CapabilityType::Sound));
  TEST_ASSERT_EQUAL_STRING("lightblue", colorName(Color::LightBlue));
  TEST_ASSERT_EQUAL_STRING("off", colorName(Color::Off));
}

void test_registry_rejects_invalid_devices() {
  DeviceRegistry registry;
  FakeDevice a("a");
  FakeDevice duplicate("a");
  FakeDevice unnamed("");
  FakeDevice orphan("orphan", 0, &duplicate);
  TEST_ASSERT_TRUE(registry.add(a));
  TEST_ASSERT_FALSE(registry.add(a));
  TEST_ASSERT_FALSE(registry.add(duplicate));
  TEST_ASSERT_FALSE(registry.add(unnamed));
  TEST_ASSERT_FALSE(registry.add(orphan));
  TEST_ASSERT_FALSE(registry.remove(duplicate));
  TEST_ASSERT_EQUAL(1, registry.count());
  TEST_ASSERT_EQUAL_PTR(&a, registry.find("a"));
  TEST_ASSERT_NULL(registry.find("b"));
  TEST_ASSERT_NULL(registry.find(nullptr));
}

void test_registry_is_bounded() {
  DeviceRegistry registry;
  std::vector<std::unique_ptr<FakeDevice>> devices;
  for (size_t i = 0; i <= DeviceRegistry::kMaxDevices; ++i) {
    devices.push_back(std::make_unique<FakeDevice>(("d" + std::to_string(i)).c_str()));
    TEST_ASSERT_EQUAL(i < DeviceRegistry::kMaxDevices, registry.add(*devices.back()));
  }
  TEST_ASSERT_EQUAL(DeviceRegistry::kMaxDevices, registry.count());
}

void test_removing_a_hub_removes_its_ports_first() {
  DeviceRegistry registry;
  FakeDevice hub("hub");
  FakeDevice portA("hub.a", 0, &hub);
  FakeDevice other("other");
  FakeDevice portB("hub.b", 0, &hub);
  FakeDevice nested("hub.b.x", 0, &portB);
  FakeDevice* all[] = {&hub, &portA, &other, &portB, &nested};
  for (FakeDevice* device : all) TEST_ASSERT_TRUE(registry.add(*device));

  RecordingListener listener;
  registry.addListener(listener);
  TEST_ASSERT_TRUE(registry.remove(hub));
  TEST_ASSERT_EQUAL(1, registry.count());
  TEST_ASSERT_EQUAL_PTR(&other, registry.at(0));

  const char* order[] = {"hub.a", "hub.b.x", "hub.b", "hub"};
  TEST_ASSERT_EQUAL(4, listener.events.size());
  for (size_t i = 0; i < 4; ++i) {
    TEST_ASSERT_TRUE(listener.events[i].type == DeviceEvent::Type::Removed);
    TEST_ASSERT_EQUAL_STRING(order[i], listener.events[i].id.c_str());
  }
}

void test_find_only() {
  DeviceRegistry registry;
  FakeDevice sensor("sensor1", FakeDevice::kColorSensor);
  FakeDevice train1("train1", FakeDevice::kMotor);
  FakeDevice train2("train2", FakeDevice::kMotor);
  registry.add(sensor);
  TEST_ASSERT_NULL(registry.findOnly(CapabilityType::Motor));
  registry.add(train1);
  TEST_ASSERT_EQUAL_PTR(&train1, registry.findOnly(CapabilityType::Motor));
  registry.add(train2);
  TEST_ASSERT_NULL(registry.findOnly(CapabilityType::Motor));
}

void test_events_reach_listeners() {
  DeviceRegistry registry;
  RecordingListener listener;
  TEST_ASSERT_TRUE(registry.addListener(listener));
  TEST_ASSERT_TRUE(registry.addListener(listener));  // registered once only
  FakeDevice remote("remote1");
  registry.add(remote);
  registry.notify({DeviceEvent::Type::ButtonPressed, &remote, CapabilityType::Buttons, 3});
  registry.removeListener(listener);
  registry.notify({DeviceEvent::Type::ButtonReleased, &remote, CapabilityType::Buttons, 3});

  TEST_ASSERT_EQUAL(2, listener.events.size());
  TEST_ASSERT_TRUE(listener.events[0].type == DeviceEvent::Type::Added);
  TEST_ASSERT_TRUE(listener.events[1].type == DeviceEvent::Type::ButtonPressed);
  TEST_ASSERT_EQUAL(3, listener.events[1].value);
}

void test_stop_all_halts_everything_that_moves() {
  DeviceRegistry registry;
  FakeDevice train("train1", FakeDevice::kMotor);
  FakeDevice crane("crane1", FakeDevice::kStepper);
  registry.add(train);
  registry.add(crane);
  train.motor.setSpeed(80);
  crane.stepper.moveSteps(200);
  registry.stopAll();
  TEST_ASSERT_EQUAL(0, train.motor.speed());
  TEST_ASSERT_EQUAL(1, train.motor.stops);
  TEST_ASSERT_EQUAL(0, crane.stepper.pending);
}

void test_update_reaches_devices() {
  DeviceRegistry registry;
  FakeDevice device("d");
  registry.add(device);
  registry.update(1230);
  TEST_ASSERT_EQUAL_UINT32(1230, device.lastUpdateMs);
}

void test_update_names_each_device_first() {
  DeviceRegistry registry;
  FakeDevice first("a");
  FakeDevice second("b");
  registry.add(first);
  registry.add(second);
  std::vector<const Device*> seen;
  registry.update(40, [&](const Device& device) {
    TEST_ASSERT_EQUAL_UINT32(0, static_cast<const FakeDevice&>(device).lastUpdateMs);
    seen.push_back(&device);
  });
  TEST_ASSERT_EQUAL(2, seen.size());
  TEST_ASSERT_TRUE(seen[0] == &first && seen[1] == &second);
  TEST_ASSERT_EQUAL_UINT32(40, first.lastUpdateMs);
  TEST_ASSERT_EQUAL_UINT32(40, second.lastUpdateMs);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_capability_lookup);
  RUN_TEST(test_capability_once_per_type);
  RUN_TEST(test_names_match_documentation);
  RUN_TEST(test_registry_rejects_invalid_devices);
  RUN_TEST(test_registry_is_bounded);
  RUN_TEST(test_removing_a_hub_removes_its_ports_first);
  RUN_TEST(test_find_only);
  RUN_TEST(test_events_reach_listeners);
  RUN_TEST(test_stop_all_halts_everything_that_moves);
  RUN_TEST(test_update_reaches_devices);
  RUN_TEST(test_update_names_each_device_first);
  return UNITY_END();
}
