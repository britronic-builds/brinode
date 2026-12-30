// Parents set up the devices on the tablet: messages "x.brinode.…", against simulated LEGO
// devices.
#include <unity.h>

#include <ArduinoJson.h>

#include <cstring>
#include <memory>
#include <string>

#include "../test_devices/fake_device.h"
#include "../test_lego/simulated_lego.h"
#include "../test_storage/memory_programs.h"
#include "../test_storage/memory_store.h"
#include "lego/lego_devices.h"
#include "play/play_api.h"
#include "setup/setup_api.h"

using namespace lpu;

namespace {

uint32_t nowMs = 0;
constexpr char kHub[] = "lego-001122334400";
constexpr char kMotor[] = "lego-001122334400-p1";
constexpr char kRemote[] = "lego-001122334401";

class FakeChannel : public MessageChannel {
 public:
  void send(uint32_t, const char* text, size_t length) override {
    sent += std::string(text, length) + "\n";
  }
  std::string sent;
};

class FakeVolume : public VolumeControl {
 public:
  int volume() const override { return value; }
  void setVolume(int volume) override { value = volume; }
  int value = 1;
};

class FakeSpeaker : public Device, private SoundCapability {
 public:
  FakeSpeaker() : Device("speaker", "speaker", "sound") {
    addCapability(static_cast<SoundCapability&>(*this));
  }
  std::string played;

 private:
  bool play(const char* name, const Device* train) override {
    played = std::string(name) + " " + (train ? train->id() : "");
    return true;
  }
  void stop() override {}
};

struct Setup {
  SimulatedLego radio;
  MemoryStore store;
  MemoryPrograms programs;
  DeviceRegistry registry;
  Engine engine{registry};
  RemoteBridge bridge{registry, engine};
  Pairings pairings{store, registry, bridge};
  LegoDevices lego{radio, [] { return nowMs; }};
  FakeChannel channel;
  PlayApi play{engine, registry, pairings, store, programs, channel};
  SetupApi api{engine, registry, lego, pairings, channel, play};

  Setup() {
    nowMs = 1000;
    bridge.begin();
    pairings.begin();
    TEST_ASSERT_TRUE(lego.begin(registry));
    api.onClientJoined(5);
  }
  void run(uint32_t durationMs) {
    for (uint32_t elapsed = 0; elapsed < durationMs; elapsed += 10) {
      nowMs += 10;
      lego.update(nowMs);
      registry.update(nowMs);
      bridge.update();
      pairings.update();
      engine.tick(nowMs);
      play.update(nowMs);
      radio.answer();
    }
  }
  std::string say(const std::string& text) {
    channel.sent.clear();
    api.onClientMessage(5, text.data(), text.size());
    return channel.sent;
  }
  // `content`: what follows the type, e.g. ",\"on\":true".
  std::string change(const char* type, const std::string& content) {
    return say(std::string("{\"t\":\"x.brinode.") + type + "\",\"id\":1" + content + "}");
  }
  std::string state() { return change("get", ""); }
  void connectBoth() {
    lego.startScan();
    run(100);
    lego.connect(0);
    lego.connect(1);
    run(1000);
    lego.stopScan();
    run(100);
    TEST_ASSERT_EQUAL(2, pairings.connectedCount());
  }
  int speed() { return registry.find(kMotor)->as<MotorCapability>()->speed(); }
};

constexpr char kOk[] = "{\"t\":\"ok\",\"id\":1}\n";

void expect(const char* wanted, const std::string& text) {
  TEST_ASSERT_EQUAL_STRING(wanted, text.c_str());
}
void expectIn(const std::string& wanted, const std::string& text) {
  TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text.c_str(), wanted.c_str()), text.c_str());
}
void expectError(const char* code, const std::string& text) {
  expectIn(std::string("{\"t\":\"error\",\"id\":1,\"code\":\"") + code + "\"", text);
}

void test_search_and_connect() {
  Setup s;
  expect(
      "{\"t\":\"x.brinode.state\",\"id\":1,\"busy\":false,\"searching\":false,\"found\":[],"
      "\"devices\":[],\"targets\":[]}\n",
      s.state());
  expect(kOk, s.change("search", ",\"on\":true"));
  s.run(100);
  expectIn(
      "\"searching\":true,\"found\":[{\"name\":\"zug\",\"kind\":\"hub\",\"state\":\"found\"},"
      "{\"name\":\"Handset\",\"kind\":\"remote\",\"state\":\"found\"}]",
      s.state());
  expect(kOk, s.change("connect", ",\"index\":0,\"name\":\"zug\""));
  expectIn("\"kind\":\"hub\",\"state\":\"connecting\"", s.state());
  s.run(1000);
  expect(kOk, s.change("connect", ",\"index\":1,\"name\":\"Handset\""));
  s.run(1000);
  expect(kOk, s.change("search", ",\"on\":false"));
  s.run(100);
  const std::string state = s.state();
  expectIn("\"searching\":false", state);
  expectIn(
      "\"devices\":[{\"id\":\"lego-001122334400\",\"kind\":\"hub\",\"role\":\"train1\","
      "\"name\":\"zug\",\"symbol\":\"train\",\"online\":true,\"battery\":80,"
      "\"motors\":[{\"id\":\"lego-001122334400-p1\",\"port\":\"B\",\"max\":100}]},"
      "{\"id\":\"lego-001122334401\",\"kind\":\"remote\",\"role\":\"remote1\","
      "\"name\":\"Handset\",\"symbol\":\"remote\",\"online\":true,\"battery\":80,\"step\":10,"
      "\"greenStops\":true,\"sides\":[{\"target\":\"lego-001122334400-p1\","
      "\"owner\":\"lego-001122334400\"},{}]}]",
      state);
  expectIn(
      "\"targets\":[{\"id\":\"lego-001122334400-p1\",\"kind\":\"motor\",\"port\":\"B\","
      "\"owner\":\"lego-001122334400\"}]",
      state);
}

void test_connect_checks_the_list() {
  Setup s;
  s.change("search", ",\"on\":true");
  s.run(100);
  expectError("not-found", s.change("connect", ",\"index\":0,\"name\":\"Handset\""));
  expectError("not-found", s.change("connect", ",\"index\":7,\"name\":\"zug\""));
  expectError("bad-field", s.change("connect", ",\"name\":\"zug\""));
  expectError("bad-field", s.change("search", ""));
}

void test_no_search_while_something_runs() {
  Setup s;
  s.connectBoth();
  expect(kOk, s.say("{\"t\":\"do\",\"id\":1,\"op\":\"motor.run\",\"speed\":\"slow\"}"));
  expectError("x.running", s.change("search", ",\"on\":true"));
  expectError("x.running", s.change("connect", ",\"index\":0,\"name\":\"zug\""));
  expect(kOk, s.change("search", ",\"on\":false"));
  s.say("{\"t\":\"stop\"}");
  expect(kOk, s.change("search", ",\"on\":true"));
  s.change("search", ",\"on\":false");
  // A program that only waits.
  expect(kOk, s.say("{\"t\":\"program.run\",\"id\":1,\"data\":{\"v\":1,\"rules\":[{\"when\":"
                    "{\"type\":\"start\"},\"do\":[{\"op\":\"wait\",\"time\":\"long\"}]}]}}"));
  s.run(100);
  expectError("x.running", s.change("search", ",\"on\":true"));
}

void test_change_device() {
  Setup s;
  s.connectBoth();
  const std::string hub = std::string(",\"device\":\"") + kHub + "\"";
  expect(kOk, s.change("device", hub + ",\"name\":\"Müllers Zug\",\"symbol\":\"rocket\""));
  const PairedDevice& paired = *s.pairings.config().find(kHub);
  TEST_ASSERT_EQUAL_STRING("Müllers Zug", paired.name);
  TEST_ASSERT_TRUE(paired.symbol == DeviceSymbol::Rocket);
  // All or nothing.
  expectError("unknown-value", s.change("device", hub + ",\"name\":\"x\",\"symbol\":\"cow\""));
  expectError("bad-field", s.change("device", hub + ",\"name\":\"  \""));
  expectError("bad-field", s.change("device", hub + ",\"name\":5"));
  expectError("bad-field", s.change("device", hub + ",\"step\":20"));  // a train has no buttons
  expectError("not-found", s.change("device", ",\"device\":\"lego-x\",\"name\":\"x\""));
  TEST_ASSERT_EQUAL_STRING("Müllers Zug", paired.name);
}

void test_change_remote() {
  Setup s;
  s.connectBoth();
  const std::string remote = std::string(",\"device\":\"") + kRemote + "\"";
  const PairedDevice& paired = *s.pairings.config().find(kRemote);
  expect(kOk, s.change("device", remote + ",\"step\":25,\"greenStops\":false"));
  TEST_ASSERT_EQUAL(25, paired.stepPercent);
  TEST_ASSERT_FALSE(paired.greenStops);
  expect(kOk, s.change("device", remote + ",\"side\":0,\"target\":null"));
  TEST_ASSERT_TRUE(paired.sides[0].mode == SideTarget::Mode::None);
  expect(kOk, s.change("device", remote + ",\"side\":1,\"target\":\"" + kMotor + "\""));
  TEST_ASSERT_EQUAL_STRING(kMotor, paired.sides[1].device);
  expectError("not-found", s.change("device", remote + ",\"side\":1,\"target\":\"lego-x\""));
  expectError("not-found", s.change("device", remote + ",\"side\":1,\"target\":\"" + kHub + "\""));
  expectError("out-of-range", s.change("device", remote + ",\"side\":2,\"target\":null"));
  expectError("out-of-range", s.change("device", remote + ",\"step\":0"));
  expectError("bad-field", s.change("device", remote + ",\"greenStops\":1"));
  TEST_ASSERT_EQUAL_STRING(kMotor, paired.sides[1].device);
}

void test_top_speed_applies_at_once() {
  Setup s;
  s.connectBoth();
  s.say("{\"t\":\"do\",\"id\":1,\"op\":\"motor.run\",\"speed\":90}");
  TEST_ASSERT_EQUAL(90, s.speed());
  const std::string motor = std::string(",\"motor\":\"") + kMotor + "\"";
  expect(kOk, s.change("motor", motor + ",\"max\":45"));
  TEST_ASSERT_EQUAL(45, s.speed());
  TEST_ASSERT_EQUAL(45, s.pairings.config().motorLimit(kMotor));
  expectError("out-of-range", s.change("motor", motor + ",\"max\":5"));
  expectError("out-of-range", s.change("motor", motor + ",\"max\":101"));
  expectError("bad-field", s.change("motor", motor));
  expectError("not-found", s.change("motor", ",\"motor\":\"lego-x\",\"max\":50"));
}

void test_forget() {
  Setup s;
  s.connectBoth();
  expect(kOk, s.change("forget", std::string(",\"device\":\"") + kHub + "\""));
  s.run(200);
  TEST_ASSERT_NULL(s.pairings.config().find(kHub));
  TEST_ASSERT_NULL(s.registry.find(kHub));
  expectError("not-found", s.change("forget", std::string(",\"device\":\"") + kHub + "\""));
}

void test_volume_is_optional() {
  Setup s;
  TEST_ASSERT_NULL(strstr(s.state().c_str(), "volume"));
  expectError("bad-message", s.change("volume", ",\"volume\":2"));
  FakeVolume volume;
  s.api.attachVolume(volume);
  expectIn("\"volume\":1", s.state());
  expect(kOk, s.change("volume", ",\"volume\":2"));
  TEST_ASSERT_EQUAL(2, volume.value);
  expectError("out-of-range", s.change("volume", ",\"volume\":3"));
  expectError("bad-field", s.change("volume", ""));
}

void test_locomotive_of_every_train() {
  Setup s;
  s.connectBoth();
  const std::string steam = std::string(",\"device\":\"") + kHub + "\",\"locomotive\":\"steam\"";
  TEST_ASSERT_NULL(strstr(s.state().c_str(), "locomotive"));
  expectError("bad-field", s.change("device", steam));  // no speaker

  FakeSpeaker speaker;
  TEST_ASSERT_TRUE(s.registry.add(speaker));
  expectIn("\"locomotive\":\"diesel\"", s.state());
  expect(kOk, s.change("device", steam));
  expectIn("\"locomotive\":\"steam\"", s.state());
  TEST_ASSERT_TRUE(s.pairings.locomotiveOf(kHub) == Locomotive::Steam);
  TEST_ASSERT_TRUE(s.pairings.locomotiveOf(kMotor) == Locomotive::Steam);
  TEST_ASSERT_TRUE(s.pairings.locomotiveOf("lego-other-p1") == Locomotive::Diesel);
  const std::string sample = std::string("horn ") + kHub;
  TEST_ASSERT_EQUAL_STRING(sample.c_str(), speaker.played.c_str());
  speaker.played.clear();
  expect(kOk, s.change("device", steam));  // to hear it once more
  TEST_ASSERT_EQUAL_STRING(sample.c_str(), speaker.played.c_str());

  speaker.played.clear();
  const std::string hub = std::string(",\"device\":\"") + kHub + "\"";
  expectError("unknown-value", s.change("device", hub + ",\"locomotive\":\"rocket\""));
  expectError("unknown-value", s.change("device", hub + ",\"locomotive\":1"));
  expectError("bad-field", s.change("device", std::string(",\"device\":\"") + kRemote +
                                                  "\",\"locomotive\":\"steam\""));
  TEST_ASSERT_EQUAL_STRING("", speaker.played.c_str());

  s.run(100);  // stored
  DeviceRegistry registry;
  Engine engine{registry};
  RemoteBridge bridge{registry, engine};
  Pairings restarted{s.store, registry, bridge};
  restarted.begin();
  TEST_ASSERT_TRUE(restarted.locomotiveOf(kMotor) == Locomotive::Steam);
}

void test_busy() {
  Setup s;
  s.connectBoth();
  s.api.setEnabled(false);
  expectError("busy", s.change("forget", std::string(",\"device\":\"") + kHub + "\""));
  expectIn("\"busy\":true", s.state());
  s.api.setEnabled(true);
  expect(kOk, s.change("search", ",\"on\":true"));
}

// Everything else belongs to BriCode, also what only mentions this project.
void test_other_messages_pass() {
  Setup s;
  expectIn("\"t\":\"settings\"", s.say("{\"t\":\"settings.get\",\"id\":1}"));
  expect("", s.say("x.brinode."));  // no JSON, without an ID there is no answer
  expectIn("\"bad-message\"", s.say("{\"t\":\"y\",\"id\":1,\"a\":\"x.brinode.get\"}"));
  expectError("bad-message", s.change("dance", ""));
  expect("", s.say("{\"t\":\"x.brinode.get\"}"));  // nobody waits for the answer
  expect("", s.say("{\"t\":\"x.brinode.search\",\"on\":true}"));
  TEST_ASSERT_TRUE(s.lego.scanning());
}

// As many devices as can be remembered, with as many motors as there is room for and the longest
// names. Every letter of a name takes six when it has to be escaped.
void test_longest_state_fits() {
  auto s = std::make_unique<Setup>();
  s->change("search", ",\"on\":true");
  s->run(100);
  FakeSpeaker speaker;
  TEST_ASSERT_TRUE(s->registry.add(speaker));
  std::vector<std::unique_ptr<FakeDevice>> motors;
  for (int hub = 0; hub < 8; ++hub) {
    char id[Device::kIdSize];
    snprintf(id, sizeof(id), "lego-0000000000%02d", hub);
    auto& config = const_cast<DeviceConfig&>(s->pairings.config());
    const auto kind = hub < 4 ? DeviceKind::Hub : DeviceKind::Remote;
    PairedDevice* paired =
        config.add(id, kind, "\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"");
    TEST_ASSERT_NOT_NULL(paired);
    for (SideTarget& side : paired->sides) {
      side.mode = SideTarget::Mode::Device;
      snprintf(side.device, sizeof(side.device), "lego-000000000000-p0");
    }
    if (hub >= 4) continue;
    motors.push_back(std::make_unique<FakeDevice>(id));
    Device* parent = motors.back().get();
    TEST_ASSERT_TRUE(s->registry.add(*parent));
    for (int port = 0; port < 6; ++port) {
      char motor[2 * Device::kIdSize];
      snprintf(motor, sizeof(motor), "%s-p%d", id, port);
      motors.push_back(std::make_unique<FakeDevice>(motor, FakeDevice::kMotor, parent));
      TEST_ASSERT_TRUE(s->registry.add(*motors.back()));
    }
  }
  const std::string state = s->state();
  expectIn("\"targets\":[", state);
  // 700 bytes in reserve for six more devices in the list of those found.
  TEST_ASSERT_LESS_THAN(SetupApi::kMaxState - 700, state.size());
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_search_and_connect);
  RUN_TEST(test_connect_checks_the_list);
  RUN_TEST(test_no_search_while_something_runs);
  RUN_TEST(test_change_device);
  RUN_TEST(test_change_remote);
  RUN_TEST(test_top_speed_applies_at_once);
  RUN_TEST(test_forget);
  RUN_TEST(test_volume_is_optional);
  RUN_TEST(test_locomotive_of_every_train);
  RUN_TEST(test_busy);
  RUN_TEST(test_other_messages_pass);
  RUN_TEST(test_longest_state_fits);
  return UNITY_END();
}
