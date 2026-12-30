// Contract of the store, shown with an in-memory version (NvsStore is checked by the self-test
// on the device), and the text form of the remembered devices.
#include <unity.h>

#include <cstring>
#include <string>

#include "memory_store.h"
#include "storage/device_config.h"

using namespace lpu;

void setUp() {}
void tearDown() {}

namespace {
void test_store_contract() {
  MemoryStore store;
  char value[8] = "default";
  TEST_ASSERT_FALSE(store.getString("name", value, sizeof(value)));
  TEST_ASSERT_EQUAL_STRING("default", value);
  store.putString("name", "too long for it");
  TEST_ASSERT_FALSE(store.getString("name", value, sizeof(value)));
  TEST_ASSERT_EQUAL_STRING("default", value);
  store.putString("name", "train");
  TEST_ASSERT_TRUE(store.getString("name", value, sizeof(value)));
  TEST_ASSERT_EQUAL_STRING("train", value);
  TEST_ASSERT_TRUE(store.remove("name"));
  TEST_ASSERT_FALSE(store.remove("name"));
}

constexpr char kTrain[] = "lego-001122334400";
constexpr char kTrainMotor[] = "lego-001122334400-p1";
constexpr char kRemote[] = "lego-001122334401";

std::string textOf(const DeviceConfig& config) {
  char text[DeviceConfig::kTextSize];
  const size_t length = config.format(text, sizeof(text));
  TEST_ASSERT_EQUAL(strlen(text), length);
  return text;
}

DeviceConfig example() {
  DeviceConfig config;
  config.add(kTrain, DeviceKind::Hub, "zug")->symbol = DeviceSymbol::Rocket;
  config.find(kTrain)->speeds = {{15, 40, 80}};
  config.find(kTrain)->locomotive = Locomotive::Steam;
  PairedDevice* remote = config.add(kRemote, DeviceKind::Remote, "Omas Fernbedienung für uns");
  remote->sides[0].mode = SideTarget::Mode::Device;
  strcpy(remote->sides[0].device, kTrainMotor);
  remote->sides[1].mode = SideTarget::Mode::None;
  remote->stepPercent = 20;
  remote->greenStops = false;
  TEST_ASSERT_TRUE(config.setMotorLimit(kTrainMotor, 60));
  return config;
}

void test_config_round_trip() {
  const std::string text = textOf(example());
  DeviceConfig config;
  size_t damaged = 9;
  TEST_ASSERT_TRUE(config.parse(text.c_str(), damaged));
  TEST_ASSERT_EQUAL(0, damaged);
  TEST_ASSERT_EQUAL(2, config.count());
  const PairedDevice& train = *config.find(kTrain);
  TEST_ASSERT_EQUAL_STRING("train1", train.role);
  TEST_ASSERT_EQUAL_STRING("zug", train.name);
  TEST_ASSERT_TRUE(train.symbol == DeviceSymbol::Rocket && train.kind == DeviceKind::Hub);
  TEST_ASSERT_EQUAL(15, train.speeds.percent[0]);
  TEST_ASSERT_EQUAL(80, train.speeds.percent[2]);
  TEST_ASSERT_TRUE(train.locomotive == Locomotive::Steam);
  const PairedDevice& remote = *config.find(kRemote);
  TEST_ASSERT_EQUAL_STRING("remote1", remote.role);
  TEST_ASSERT_EQUAL_STRING("Omas Fernbedienung für uns", remote.name);
  TEST_ASSERT_EQUAL_STRING(kTrainMotor, remote.sides[0].device);
  TEST_ASSERT_TRUE(remote.sides[1].mode == SideTarget::Mode::None);
  TEST_ASSERT_EQUAL(20, remote.stepPercent);
  TEST_ASSERT_FALSE(remote.greenStops);
  TEST_ASSERT_EQUAL(60, config.motorLimit(kTrainMotor));
  TEST_ASSERT_EQUAL(100, config.motorLimit("lego-001122334400-p0"));
  TEST_ASSERT_EQUAL_STRING(text.c_str(), textOf(config).c_str());
}

void test_config_keeps_what_is_not_damaged() {
  DeviceConfig config;
  size_t damaged = 0;
  TEST_ASSERT_TRUE(
      config.parse("devices 1\n"
                   "device lego-01 train train1 0 zug\n"
                   "device lego-01 train train9 0 same ID\n"
                   "device lego-02 train train1 0 same role\n"
                   "device lego-03 boat boat1 0 other kind\n"
                   "device lego-04 train train4 77 unknown symbol\n"
                   "device lego/05 train train5 0 bad ID\n"
                   "device lego-a-very-long-identifier-06 train train6 0 x\n"
                   "remote lego-01 10 1 * *\n"
                   "remote lego-07 10 1 * *\n"
                   "speeds lego-01 0 40 80\n"
                   "speeds lego-01 15 40\n"
                   "speeds lego-07 15 40 80\n"
                   "sound lego-01 9\n"
                   "sound lego-07 1\n"
                   "sound lego-08 1\n"
                   "limit lego-01-p1 0\n"
                   "limit lego-01-p1 101\n"
                   "limit lego-01-p1 4294967336\n"
                   "\xff\x01\x02 garbage\n"
                   "\n"
                   "device lego-08 remote remote1 1 Handset\n"
                   "remote lego-08 0 1 * *\n"
                   "remote lego-08 10 1 * lego-01-p1\n"
                   "limit lego-01-p1 50\n"
                   "limit lego-01-p0 4",  // cut off
                   damaged));
  TEST_ASSERT_EQUAL(2, config.count());
  TEST_ASSERT_EQUAL(21, damaged);
  TEST_ASSERT_EQUAL_STRING("zug", config.find("lego-01")->name);
  TEST_ASSERT_TRUE(config.find("lego-08")->sides[0].mode == SideTarget::Mode::Automatic);
  TEST_ASSERT_EQUAL_STRING("lego-01-p1", config.find("lego-08")->sides[1].device);
  TEST_ASSERT_EQUAL(50, config.motorLimit("lego-01-p1"));
  TEST_ASSERT_EQUAL(100, config.motorLimit("lego-01-p0"));
}

void test_config_of_another_format() {
  for (const char* text : {"", "devices 2\ndevice lego-01 train train1 0 zug\n", "devices 1",
                           "\x80\x81", "{\"v\":1}\n"}) {
    DeviceConfig config = example();
    size_t damaged = 0;
    TEST_ASSERT_FALSE(config.parse(text, damaged));
    TEST_ASSERT_EQUAL(0, config.count());
  }
}

// Whatever is cut off or changed: no crash, and what is read can be written again.
void test_config_survives_any_damage() {
  const std::string text = textOf(example());
  for (size_t i = 0; i < text.size(); ++i) {
    for (int change = 0; change < 4; ++change) {
      std::string broken = text;
      if (change == 0) {
        broken.resize(i);
      } else {
        broken[i] = change == 1 ? ' ' : change == 2 ? '\n' : '\xC3';
      }
      DeviceConfig config;
      size_t damaged = 0;
      config.parse(broken.c_str(), damaged);
      TEST_ASSERT_LESS_OR_EQUAL(2, config.count());
      const std::string again = textOf(config);
      DeviceConfig second;
      TEST_ASSERT_TRUE(second.parse(again.c_str(), damaged));
      TEST_ASSERT_EQUAL(0, damaged);
      TEST_ASSERT_EQUAL(config.count(), second.count());
    }
  }
}

void test_config_full() {
  DeviceConfig config;
  char id[kStoredIdSize];
  const std::string longName(31, 'W');
  for (unsigned i = 0; i < DeviceConfig::kMaxDevices; ++i) {
    snprintf(id, sizeof(id), "lego-%018u", i);
    PairedDevice* remote = config.add(id, DeviceKind::Remote, longName.c_str());
    TEST_ASSERT_NOT_NULL(remote);
    remote->stepPercent = 100;
    for (SideTarget& side : remote->sides) {
      side.mode = SideTarget::Mode::Device;
      strcpy(side.device, id);
    }
  }
  TEST_ASSERT_NULL(config.add("lego-more", DeviceKind::Hub, "x"));
  for (unsigned i = 0; i < DeviceConfig::kMaxLimits; ++i) {
    snprintf(id, sizeof(id), "lego-%018u", i);
    TEST_ASSERT_TRUE(config.setMotorLimit(id, 100));
  }
  TEST_ASSERT_FALSE(config.setMotorLimit("lego-more", 50));
  const std::string text = textOf(config);
  TEST_ASSERT_LESS_THAN(DeviceConfig::kTextSize - 1, text.size());
  DeviceConfig again;
  size_t damaged = 0;
  TEST_ASSERT_TRUE(again.parse(text.c_str(), damaged));
  TEST_ASSERT_EQUAL(0, damaged);
  TEST_ASSERT_EQUAL(DeviceConfig::kMaxDevices, again.count());
}

void test_config_remove() {
  DeviceConfig config = example();
  config.add("lego-02", DeviceKind::Hub, "second");
  TEST_ASSERT_EQUAL_STRING("train2", config.find("lego-02")->role);
  TEST_ASSERT_FALSE(config.remove("lego-0011223344"));
  TEST_ASSERT_TRUE(config.remove(kTrain));
  TEST_ASSERT_EQUAL(100, config.motorLimit(kTrainMotor));
  TEST_ASSERT_TRUE(config.find(kRemote)->sides[0].mode == SideTarget::Mode::Automatic);
  TEST_ASSERT_TRUE(config.find(kRemote)->sides[1].mode == SideTarget::Mode::None);
  // The replacement gets the role, so programs stay valid.
  TEST_ASSERT_EQUAL_STRING("train1", config.add("lego-03", DeviceKind::Hub, "new")->role);
  TEST_ASSERT_EQUAL_STRING("train2", config.find("lego-02")->role);
}

void test_display_names() {
  char name[kDisplayNameSize];
  copyDisplayName(name, "a\nb\tc");
  TEST_ASSERT_EQUAL_STRING("a b c", name);
  copyDisplayName(name, "123456789012345678901234567890ä");  // 30 + 2 bytes
  TEST_ASSERT_EQUAL_STRING("123456789012345678901234567890", name);
  copyDisplayName(name, "12345678901234567890123456789äx");
  TEST_ASSERT_EQUAL_STRING("12345678901234567890123456789ä", name);
}
}  // namespace

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_store_contract);
  RUN_TEST(test_config_round_trip);
  RUN_TEST(test_config_keeps_what_is_not_damaged);
  RUN_TEST(test_config_of_another_format);
  RUN_TEST(test_config_survives_any_damage);
  RUN_TEST(test_config_full);
  RUN_TEST(test_config_remove);
  RUN_TEST(test_display_names);
  return UNITY_END();
}
