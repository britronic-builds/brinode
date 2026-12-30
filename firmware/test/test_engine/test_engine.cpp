// Placeholder until WP-21: the interface to the app loop.
#include <unity.h>

#include "../test_devices/fake_device.h"
#include "engine/engine.h"

using namespace lpu;

void setUp() {}
void tearDown() {}

static void test_stop_all_stops_motors() {
  DeviceRegistry registry;
  FakeDevice train("train1", FakeDevice::kMotor);
  registry.add(train);
  Engine engine(registry);
  engine.tick(10);
  train.motor.setSpeed(50);
  engine.stopAll();
  TEST_ASSERT_EQUAL(0, train.motor.speed());
  TEST_ASSERT_EQUAL_UINT32(10, engine.lastTickMs());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_stop_all_stops_motors);
  return UNITY_END();
}
