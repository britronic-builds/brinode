// Placeholder until WP-40: a driver registers its devices.
#include <unity.h>

#include "../test_devices/fake_device.h"
#include "modules/module_driver.h"

using namespace lpu;

void setUp() {}
void tearDown() {}

namespace {
class FakeDriver : public ModuleDriver {
 public:
  const char* name() const override { return "fake"; }
  bool begin(DeviceRegistry& registry) override { return registry.add(device_); }
  void update(uint32_t) override {}

 private:
  FakeDevice device_{"fake1", FakeDevice::kStepper};
};

void test_driver_registers_devices() {
  DeviceRegistry registry;
  FakeDriver driver;
  TEST_ASSERT_TRUE(driver.begin(registry));
  TEST_ASSERT_NOT_NULL(registry.find("fake1"));
}
}  // namespace

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_driver_registers_devices);
  return UNITY_END();
}
