// Remote control drives the train, with everything between the radio and the motor: adapter,
// bridge, pairings and the self-test that judges them, against simulated LEGO devices.
#include <unity.h>

#include <cstring>
#include <memory>

#include "../test_lego/simulated_lego.h"
#include "../test_storage/memory_store.h"
#include "bridge_test/remote_self_test.h"
#include "lego/lego_devices.h"

using namespace lpu;

namespace {

uint32_t nowMs = 0;
constexpr char kMotor[] = "lego-001122334400-p1";
constexpr char kRemote[] = "lego-001122334401";

// Everything that is lost when the device restarts.
struct Device0 {
  SimulatedLego& radio;
  DeviceRegistry registry;
  Engine engine{registry};
  RemoteBridge bridge{registry, engine};
  Pairings pairings;
  LegoDevices lego{radio, [] { return nowMs; }};

  Device0(SimulatedLego& simulated, MemoryStore& store)
      : radio(simulated), pairings(store, registry, bridge) {
    bridge.begin();
    pairings.begin();
    TEST_ASSERT_TRUE(lego.begin(registry));
    pairings.searchKnown(lego);
  }
  virtual ~Device0() = default;

  virtual void tick() {
    nowMs += 10;
    lego.update(nowMs);
    registry.update(nowMs);
    bridge.update();
    pairings.update();
    radio.answer();
  }
  void run(uint32_t durationMs) {
    for (uint32_t elapsed = 0; elapsed < durationMs; elapsed += 10) tick();
  }
  bool connected() {
    const Device* motor = registry.find(kMotor);
    const Device* remote = registry.find(kRemote);
    return motor && motor->connected() && remote && remote->connected();
  }
  MotorCapability& motor() { return *registry.find(kMotor)->as<MotorCapability>(); }

  void connectNew() {
    TEST_ASSERT_TRUE(lego.startScan());
    run(100);
    TEST_ASSERT_TRUE(lego.connect(0) && lego.connect(1));
    run(1000);
    lego.stopScan();
    run(100);
    TEST_ASSERT_TRUE(connected());
  }
};

void press(SimulatedLego& radio, RemoteKey key) {
  constexpr int kValues[] = {0x01, 0x7F, 0xFF};  // 3.x of the remote control: plus, red, minus
  const int number = static_cast<int>(key);
  if (key == RemoteKey::Green) {
    radio.pressGreen(true);
    radio.pressGreen(false);
    return;
  }
  radio.press((number - 1) / 3, kValues[(number - 1) % 3]);
  radio.press((number - 1) / 3, 0x00);
}

void test_new_devices_need_no_settings() {
  nowMs = 1000;
  SimulatedLego radio;
  MemoryStore store;
  Device0 s(radio, store);
  s.connectNew();
  for (int i = 0; i < 3; ++i) press(radio, RemoteKey::APlus);
  s.run(100);
  TEST_ASSERT_EQUAL(30, radio.power);
  for (int i = 0; i < 5; ++i) press(radio, RemoteKey::AMinus);
  s.run(100);
  TEST_ASSERT_EQUAL(256 - 20, radio.power);
  press(radio, RemoteKey::AStop);
  s.run(100);
  TEST_ASSERT_EQUAL(127, radio.power);
  press(radio, RemoteKey::APlus);
  press(radio, RemoteKey::Green);
  s.run(100);
  TEST_ASSERT_EQUAL(127, radio.power);
  TEST_ASSERT_EQUAL(3, radio.led);  // blue, 3.32.21.
}

void test_restart() {
  nowMs = 1000;
  SimulatedLego radio;
  MemoryStore store;
  auto s = std::make_unique<Device0>(radio, store);
  s->connectNew();
  s->pairings.setMotorLimit(kMotor, 40);
  s->pairings.rename("lego-001122334400", "Eisexpress");
  s->run(20);
  for (size_t device : {SimulatedLego::kTrain, SimulatedLego::kRemote}) {
    radio.dropConnection(radio.link(device));
  }
  s->run(20);
  s.reset();

  s = std::make_unique<Device0>(radio, store);
  s->run(3000);
  TEST_ASSERT_TRUE(s->connected());
  for (int i = 0; i < 6; ++i) press(radio, RemoteKey::APlus);
  s->run(100);
  TEST_ASSERT_EQUAL(40, radio.power);
  TEST_ASSERT_EQUAL_STRING("Eisexpress", s->pairings.nameOf(*s->registry.at(0)));

  // The remote control switches itself off: the train stops, and goes on only when asked to.
  radio.switchOff(SimulatedLego::kRemote);
  s->run(100);
  TEST_ASSERT_EQUAL(127, radio.power);
  radio.setSwitchedOn(SimulatedLego::kRemote, true);
  s->run(20000);
  TEST_ASSERT_TRUE(s->connected());
  TEST_ASSERT_EQUAL(127, radio.power);
  press(radio, RemoteKey::APlus);
  s->run(100);
  TEST_ASSERT_EQUAL(10, radio.power);
}

// --- Self-test --------------------------------------------------------------------------

// Does what the display asks for, unless told to make a mistake.
class Person : public selftest::Prompt {
 public:
  explicit Person(SimulatedLego& radio) : radio_(radio) {}
  bool hasTouch() const override { return true; }
  void showTarget(const selftest::Rect&) override {}
  void showQuestion(selftest::Question) override { asked_ = true; }
  void showInstruction(selftest::Instruction instruction, int detail) override {
    if (instruction == selftest::Instruction::SwitchOnDevices) {
      ++switchedOn;
      radio_.setSwitchedOn(SimulatedLego::kTrain, true);
      radio_.setSwitchedOn(SimulatedLego::kRemote, true);
    }
    if (instruction != selftest::Instruction::PressKeyTimes || !presses) return;
    if (wrongKeys > 0) {
      --wrongKeys;
      return press(radio_, RemoteKey::BPlus);
    }
    if (tooOften > 0 && selftest::timesOf(detail) == 1) {
      --tooOften;
      press(radio_, static_cast<RemoteKey>(selftest::keyOf(detail)));
    }
    press(radio_, static_cast<RemoteKey>(selftest::keyOf(detail)));
  }
  void clear() override {}
  bool takeTouch(selftest::Point&) override { return false; }
  selftest::Answer takeAnswer() override {
    const bool asked = asked_;
    asked_ = false;
    return asked ? selftest::Answer::Yes : selftest::Answer::None;
  }

  bool presses = true;
  int wrongKeys = 0;
  int tooOften = 0;
  int switchedOn = 0;

 private:
  SimulatedLego& radio_;
  bool asked_ = false;
};

using Kind = RemoteDriveStep::Kind;

struct TestRun : Device0 {
  MemoryStore& memory;
  LegoTestBench bench{lego, registry};
  Person person{radio};
  ConnectStep connect{"connect-devices", bench, 60000};
  MotorFoundStep motorFound{"connect-motor", bench};
  HoldTrainStep hold{"hold-train", bench, 60000};
  RemoteDriveStep faster{"plus-faster", bench, bridge, Kind::Faster, 60000};
  RemoteDriveStep slower{"minus-slower", bench, bridge, Kind::Slower, 60000};
  RemoteDriveStep reverse{"minus-reverse", bench, bridge, Kind::Reverse, 60000};
  RemoteDriveStep stop{"red-stop", bench, bridge, Kind::Stop, 60000};
  RemoteDriveStep limit{"limit-keeps", bench, bridge, Kind::Limit, 60000};
  RemoteDriveStep green{"green-stops", bench, bridge, Kind::Green, 60000};
  SameColorStep color{"color-same", bridge, 60000};
  ReturnStep back{"restart-connected", bench, pairings, 150000};
  RememberedStep remembered{"restart-settings", bench, pairings, bridge, memory};
  selftest::Step* drive[10] = {&connect, &motorFound, &hold,  &faster, &slower,
                               &reverse, &stop,       &limit, &green,  &color};
  selftest::Step* restart[2] = {&back, &remembered};
  selftest::Suite suites[2] = {{"remote", drive, 10}, {"remote-restart", restart, 2}};
  selftest::Runner runner{suites, 2, person};

  TestRun(SimulatedLego& simulated, MemoryStore& store)
      : Device0(simulated, store), memory(store) {}

  // As App::restart().
  void noteSettings() {
    char settings[Pairings::kFingerprintSize];
    pairings.fingerprint(settings);
    memory.putString(kBeforeRestartKey, settings);
  }

  bool runTest(size_t suite, uint32_t durationMs = 400000) {
    selftest::RunOptions options;
    options.suite = suite;
    runner.start(nowMs, options);
    bridge.setEnabled(false);  // as App::watchSelfTest()
    for (uint32_t elapsed = 0; elapsed < durationMs && !runner.finished(); elapsed += 10) {
      tick();
      runner.tick(nowMs);
    }
    bridge.setEnabled(true);
    return runner.passed();
  }
  const char* report() {
    static char text[2048];
    runner.report(text, sizeof(text));
    return text;
  }
};

void test_self_test_passes() {
  nowMs = 1000;
  SimulatedLego radio;
  MemoryStore store;
  auto s = std::make_unique<TestRun>(radio, store);
  TEST_ASSERT_TRUE_MESSAGE(s->runTest(0), s->report());
  TEST_ASSERT_EQUAL(10, s->runner.passCount());
  TEST_ASSERT_EQUAL_STRING("5 x a+: 50 %, current off 35, on 100 mA", s->faster.detail());
  TEST_ASSERT_EQUAL_STRING("5 x a-: -50 %, current off 35, on 100 mA", s->reverse.detail());
  TEST_ASSERT_NOT_NULL(strstr(s->stop.detail(), "1 x a.stop: off 35, on 100 mA, stopped in "));
  TEST_ASSERT_EQUAL_STRING("5 x a+: 30 % 74 mA, without limit 80 % 140 mA", s->limit.detail());
  s->run(100);
  TEST_ASSERT_EQUAL(127, radio.power);
  TEST_ASSERT_EQUAL(100, s->motor().maxSpeed());

  s->noteSettings();
  // Device switched off and on again, while the others keep blinking.
  s.reset();
  radio.dropConnection(radio.link(SimulatedLego::kTrain));
  radio.dropConnection(radio.link(SimulatedLego::kRemote));
  nowMs = 2000;
  s = std::make_unique<TestRun>(radio, store);
  TEST_ASSERT_TRUE_MESSAGE(s->runTest(1), s->report());
  TEST_ASSERT_EQUAL(0, s->person.switchedOn);
  TEST_ASSERT_EQUAL_STRING("train1, operated by the remote control, top speed 100 of 100 %",
                           s->remembered.detail());

  // They have switched themselves off: only then the person has to do something.
  s.reset();
  radio.switchOff(SimulatedLego::kTrain);
  radio.switchOff(SimulatedLego::kRemote);
  nowMs = 2000;
  s = std::make_unique<TestRun>(radio, store);
  TEST_ASSERT_TRUE_MESSAGE(s->runTest(1), s->report());
  TEST_ASSERT_GREATER_OR_EQUAL(1, s->person.switchedOn);
  TEST_ASSERT_NOT_NULL(strstr(s->back.detail(), "green button asked for"));

  s->pairings.setMotorLimit(kMotor, 40);  // as if a setting had been lost
  TEST_ASSERT_FALSE(s->runTest(1));
  TEST_ASSERT_EQUAL_STRING("settings differ from those before the restart", s->remembered.detail());
}

void test_self_test_on_side_b_with_other_steps() {
  nowMs = 1000;
  SimulatedLego radio;
  MemoryStore store;
  TestRun s(radio, store);
  s.connectNew();
  s.pairings.setTarget(kRemote, 0, "");
  s.pairings.setTarget(kRemote, 1, kMotor);
  s.pairings.setMotorLimit(kMotor, 70);
  for (int step : {5, 20, 25}) {
    s.pairings.setStep(kRemote, step);
    TEST_ASSERT_TRUE_MESSAGE(s.runTest(0), s.report());
    TEST_ASSERT_NOT_NULL(strstr(s.faster.detail(), "b+"));
    TEST_ASSERT_EQUAL(70, s.motor().maxSpeed());  // as set before
  }
  s.pairings.setGreenStops(kRemote, false);
  TEST_ASSERT_TRUE_MESSAGE(s.runTest(0), s.report());
  TEST_ASSERT_EQUAL(1, s.runner.skipCount());
}

void test_self_test_forgives_some_mistakes() {
  nowMs = 1000;
  SimulatedLego radio;
  MemoryStore store;
  TestRun s(radio, store);
  s.person.wrongKeys = 1;
  s.person.tooOften = 1;
  TEST_ASSERT_TRUE_MESSAGE(s.runTest(0), s.report());
  s.person.wrongKeys = 100;
  TEST_ASSERT_FALSE(s.runTest(0));
  TEST_ASSERT_EQUAL_STRING("wrong button or too often, 3 times", s.faster.detail());
  s.run(100);
  TEST_ASSERT_EQUAL(127, radio.power);
}

void test_self_test_finds_problems() {
  nowMs = 1000;
  SimulatedLego radio;
  MemoryStore store;
  TestRun s(radio, store);
  radio.motorBlocked = true;
  TEST_ASSERT_FALSE(s.runTest(0));
  TEST_ASSERT_EQUAL_STRING("current off 35, at 50 % 35 mA: motor does not run", s.faster.detail());
  TEST_ASSERT_EQUAL_STRING("current off 35, on 35 mA: motor does not run", s.stop.detail());
  radio.motorBlocked = false;

  s.pairings.setTarget(kRemote, 0, "");
  TEST_ASSERT_FALSE(s.runTest(0));
  TEST_ASSERT_NOT_NULL(strstr(s.faster.detail(), "does not operate the motor"));
  s.noteSettings();
  TEST_ASSERT_FALSE(s.runTest(1));
  TEST_ASSERT_NOT_NULL(strstr(s.remembered.detail(), "NOT operated"));
  s.pairings.setTarget(kRemote, 0, kMotor);

  s.person.presses = false;
  TEST_ASSERT_FALSE(s.runTest(0));
  TEST_ASSERT_EQUAL_STRING("a+ was not pressed", s.faster.detail());
  TEST_ASSERT_FALSE(s.motor().speed() != 0);

  s.pairings.forget(kRemote, s.lego);
  s.run(100);
  TEST_ASSERT_FALSE(s.runTest(1));
  TEST_ASSERT_EQUAL_STRING("no remote control remembered", s.back.detail());
}

// Of two motors the first one is pulled out while it is tested.
void test_self_test_never_starts_another_motor() {
  for (const bool withRemote : {true, false}) {
    nowMs = 1000;
    SimulatedLego radio;
    MemoryStore store;
    TestRun s(radio, store);
    s.connectNew();
    radio.plug(0, 0x02);
    s.run(100);
    constexpr char kOther[] = "lego-001122334400-p0";
    MotorCapability& other = *s.registry.find(kOther)->as<MotorCapability>();
    s.pairings.setMotorLimit(kOther, 40);
    MotorStep wp12("motor-forward", s.bench, MotorStep::Kind::Stop, 50);
    selftest::Step& step = withRemote ? static_cast<selftest::Step&>(s.slower) : wp12;
    s.bench.trainHeld = true;
    TEST_ASSERT_TRUE(step.begin(s.person, nowMs) == selftest::Status::Running);
    radio.unplug(SimulatedLego::kMotorPort);
    selftest::Status status = selftest::Status::Running;
    for (int i = 0; i < 1000 && status == selftest::Status::Running; ++i) {
      s.tick();
      status = step.poll(s.person, nowMs);
    }
    step.end();
    TEST_ASSERT_TRUE(status == selftest::Status::Fail);
    TEST_ASSERT_EQUAL_STRING("connection lost", step.detail());
    TEST_ASSERT_EQUAL(0, other.speed());
    TEST_ASSERT_EQUAL(0, other.commandCount());
    TEST_ASSERT_EQUAL(40, other.maxSpeed());
  }
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_new_devices_need_no_settings);
  RUN_TEST(test_restart);
  RUN_TEST(test_self_test_passes);
  RUN_TEST(test_self_test_on_side_b_with_other_steps);
  RUN_TEST(test_self_test_forgives_some_mistakes);
  RUN_TEST(test_self_test_finds_problems);
  RUN_TEST(test_self_test_never_starts_another_motor);
  return UNITY_END();
}
