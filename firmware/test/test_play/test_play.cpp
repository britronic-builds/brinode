// An editor in the network drives the train: runtime API, manifest and the self-test that judges
// them, against simulated LEGO devices.
#include <unity.h>

#include <ArduinoJson.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../test_devices/fake_device.h"
#include "../test_lego/simulated_lego.h"
#include "../test_storage/memory_programs.h"
#include "../test_storage/memory_store.h"
#include "lego/lego_devices.h"
#include "play/play_api.h"
#include "play/trains.h"
#include "play_test/play_self_test.h"

using namespace lpu;

namespace {

uint32_t nowMs = 0;
constexpr char kHub[] = "lego-001122334400";
constexpr char kMotor[] = "lego-001122334400-p1";
constexpr char kRemote[] = "lego-001122334401";
constexpr char kOtherMotor[] = "lego-001122334400-p0";

class FakeChannel : public MessageChannel {
 public:
  struct Message {
    uint32_t client;
    std::string text;
  };
  void send(uint32_t client, const char* text, size_t length) override {
    sent.push_back({client, std::string(text, length)});
    // Written to a file on request, to check the messages against the schemas of BriCode.
    if (const char* path = getenv("LPU_PLAY_MESSAGES")) {
      if (FILE* file = fopen(path, "a")) {
        fprintf(file, "%s\n", sent.back().text.c_str());
        fclose(file);
      }
    }
  }
  // All messages to this client since the last call, one per line.
  std::string take(uint32_t client) {
    std::string result;
    for (const Message& message : sent) {
      if (message.client == client) result += message.text + "\n";
    }
    sent.clear();
    return result;
  }
  std::vector<Message> sent;
};

class FakeSpeaker : public Device, private SoundCapability {
 public:
  FakeSpeaker() : Device("speaker", "speaker", "sound") {
    addCapability(static_cast<SoundCapability&>(*this));
  }
  std::string playing;
  std::string of;

 private:
  bool play(const char* name, const Device* train) override {
    playing = name;
    of = train ? train->id() : "";
    return true;
  }
  void stop() override { playing = ""; }
};

// The lamps of the M5Stack.
class FakeLeds : public Device, private RgbCapability, private LightShowCapability {
 public:
  FakeLeds() : Device("leds", "leds", "light") {
    addCapability(static_cast<RgbCapability&>(*this));
    addCapability(static_cast<LightShowCapability&>(*this));
  }
  LightEffect effect = LightEffect::Steady;
  Color color = Color::Off;
  bool frozen = false;

 private:
  void setColor(Color next) override { show(LightEffect::Steady, next); }
  void show(LightEffect next, Color nextColor) override {
    effect = next;
    color = nextColor;
    frozen = false;
  }
  void freeze() override { frozen = true; }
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
  PlayApi api{engine, registry, pairings, store, programs, channel};

  Setup() {
    nowMs = 1000;
    bridge.setClaims(api);
    bridge.begin();
    pairings.begin();
    TEST_ASSERT_TRUE(lego.begin(registry));
  }
  void tick() {
    nowMs += 10;
    lego.update(nowMs);
    registry.update(nowMs);
    bridge.update();
    pairings.update();
    engine.tick(nowMs);
    api.update(nowMs);
    lego.update(nowMs);  // like the app
    if (nowMs - sentMs() >= answerMs) radio.answer();
  }
  // When the last command left for a LEGO hub.
  uint32_t sentMs() {
    const auto& writes = radio.writes();
    for (; seen_ < writes.size(); ++seen_) {
      sentMs_ = nowMs;
      const auto& data = writes[seen_].data;
      if (data[2] == 0x81 && data[3] == SimulatedLego::kMotorPort) motorMs.push_back(nowMs);
    }
    return sentMs_;
  }
  void run(uint32_t durationMs) {
    for (uint32_t elapsed = 0; elapsed < durationMs; elapsed += 10) tick();
  }
  void connectTrain() {
    TEST_ASSERT_TRUE(lego.startScan());
    run(100);
    TEST_ASSERT_TRUE(lego.connect(0));
    run(1000);
    lego.stopScan();
    run(100);
    TEST_ASSERT_NOT_NULL(registry.find(kMotor));
  }
  void connectRemote() {
    TEST_ASSERT_TRUE(lego.startScan());
    run(100);
    TEST_ASSERT_TRUE(lego.connect(1));
    run(1000);
    lego.stopScan();
    run(100);
    TEST_ASSERT_NOT_NULL(registry.find(kRemote));
  }
  // Presses and releases a button.
  void press(RemoteKey key) {
    if (key == RemoteKey::Green) {
      radio.pressGreen(true);
      radio.pressGreen(false);
    } else {
      constexpr int kValues[] = {0x01, 0x7F, 0xFF};  // plus, red, minus
      const int number = static_cast<int>(key) - 1;
      radio.press(number / 3, kValues[number % 3]);
      radio.press(number / 3, 0x00);
    }
    run(100);
  }
  std::string say(uint32_t client, const char* text) {
    channel.sent.clear();
    api.onClientMessage(client, text, strlen(text));
    return channel.take(client);
  }
  int speed() { return registry.find(kMotor)->as<MotorCapability>()->speed(); }

  uint32_t answerMs = 0;          // the real train hub takes about 100 ms
  std::vector<uint32_t> motorMs;  // when the commands for the motor left

 private:
  size_t seen_ = 0;
  uint32_t sentMs_ = 0;
};

void expect(const char* wanted, const std::string& text) {
  TEST_ASSERT_EQUAL_STRING(wanted, text.c_str());
}
void expectIn(const char* wanted, const std::string& text) {
  TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text.c_str(), wanted), text.c_str());
}

// --- Runtime API --------------------------------------------------------------------------

void test_greeting() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  const std::string all = s.channel.take(5);
  expect(
      "{\"t\":\"hello\",\"v\":1,\"engine\":\"0.1.0\",\"limits\":{\"bytes\":4096,\"rules\":16,"
      "\"steps\":256,\"depth\":4,\"variables\":0}}\n"
      "{\"t\":\"manifest\",\"manifest\":{\"v\":1,\"project\":{\"id\":\"brinode\","
      "\"name\":\"BriNode\",\"iconset\":\"example-train\"},\"maxLevel\":2,\"devices\":["
      "{\"role\":\"train1\",\"name\":\"zug\",\"icon\":\"train-red\",\"online\":true,\"caps\":{"
      "\"motor\":{\"reverse\":true,\"speeds\":{\"slow\":30,\"medium\":60,\"fast\":90},\"max\":100},"
      "\"rgb\":{\"colors\":[\"red\",\"yellow\",\"green\","
      "\"blue\",\"white\",\"off\"]},\"custom\":{\"actions\":[{\"name\":\"blink\",\"icon\":\"light-"
      "blink\",\"level\":1,\"changes\":\"rgb\",\"hold\":1,\"params\":[{\"name\":\"color\",\"type\":"
      "\"color\",\"colors\":[\"red\","
      "\"yellow\",\"green\",\"blue\",\"white\"]}]}]}}},"
      "{\"role\":\"display1\",\"icon\":\"display\",\"caps\":{\"custom\":{\"actions\":["
      "{\"name\":\"board\",\"icon\":\"scene-board\",\"until\":\"tapped\"},"
      "{\"name\":\"alight\",\"icon\":\"scene-alight\",\"until\":\"tapped\"},"
      "{\"name\":\"load\",\"icon\":\"scene-load\",\"until\":\"tapped\"},"
      "{\"name\":\"unload\",\"icon\":\"scene-unload\",\"until\":\"tapped\"}],"
      "\"events\":[{\"name\":\"tapped\",\"icon\":\"when-event\",\"level\":3}]}}}]}}\n"
      "{\"t\":\"programs\",\"programs\":[]}\n"
      "{\"t\":\"run\",\"state\":\"stopped\",\"rules\":[],\"failed\":[]}\n"
      "{\"t\":\"state\",\"dev\":\"train1\",\"key\":\"motor\",\"value\":0}\n",
      all);
}

void test_drive() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.api.onClientJoined(6);
  s.run(200);
  expect("{\"t\":\"ok\",\"id\":1}\n",
         s.say(5, R"({"t":"do","op":"motor.run","dev":"train1","speed":"slow","id":1})"));
  s.run(200);
  TEST_ASSERT_EQUAL(30, s.radio.power);
  // Everybody hears about it, once.
  expect("{\"t\":\"state\",\"dev\":\"train1\",\"key\":\"motor\",\"value\":30}\n",
         s.channel.take(6));

  expect("{\"t\":\"ok\",\"id\":0}\n",
         s.say(6, R"({"t":"do","op":"motor.run","speed":"fast","dir":"rev","id":0})"));
  TEST_ASSERT_EQUAL(-90, s.speed());
  s.say(5, R"({"t":"do","op":"motor.run","speed":-45,"dir":"rev"})");
  TEST_ASSERT_EQUAL(45, s.speed());
  expect("{\"t\":\"ok\",\"id\":2}\n", s.say(5, R"({"t":"do","op":"motor.stop","id":2})"));
  TEST_ASSERT_EQUAL(0, s.speed());

  for (const char* stop :
       {R"({"t":"stop"})", R"({"t":"program.stop"})", R"({"t":"do","op":"stop.all"})"}) {
    s.say(5, R"({"t":"do","op":"motor.run","speed":"medium"})");
    TEST_ASSERT_EQUAL(60, s.speed());
    expect("", s.say(6, stop));  // no ID, no answer
    TEST_ASSERT_EQUAL(0, s.speed());
  }
}

void test_top_speed_applies() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.channel.take(5);
  s.pairings.setMotorLimit(kMotor, 50);
  s.run(200);
  expectIn("\"max\":50", s.channel.take(5));  // new manifest
  s.say(5, R"({"t":"do","op":"motor.run","speed":"fast"})");
  TEST_ASSERT_EQUAL(50, s.speed());
}

void test_color() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  expect("{\"t\":\"ok\",\"id\":1}\n",
         s.say(5, R"({"t":"do","op":"rgb.set","dev":"train1","color":"red","id":1})"));
  s.run(200);
  TEST_ASSERT_EQUAL(9, s.radio.led);  // 3.32.21.
  expectIn("\"key\":\"rgb\",\"value\":\"red\"", s.channel.take(5));
  s.api.onClientJoined(6);
  expectIn("\"key\":\"rgb\",\"value\":\"red\"", s.channel.take(6));
  expectIn("unknown-value", s.say(5, R"({"t":"do","op":"rgb.set","color":"pink","id":1})"));
}

// How often the light changes within `ms`.
int changesOfLight(Setup& s, uint32_t ms) {
  int changes = 0;
  int before = s.radio.led;
  for (uint32_t passed = 0; passed < ms; passed += 10) {
    s.run(10);
    if (s.radio.led != before) ++changes;
    before = s.radio.led;
  }
  return changes;
}

void test_blink() {
  constexpr int kRed = 9;  // 3.32.21.
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.run(200);
  const char* blink = R"({"t":"do","op":"act","name":"blink","args":{"color":"red"},"id":1})";
  expect("{\"t\":\"ok\",\"id\":1}\n", s.say(5, blink));
  s.run(20);
  TEST_ASSERT_EQUAL(kRed, s.radio.led);
  const int changes = changesOfLight(s, 2000);
  TEST_ASSERT_INT_WITHIN(1, 8, changes);

  // Another color ends it, also "stop", which leaves the light on.
  s.say(5, R"({"t":"do","op":"rgb.set","color":"green"})");
  s.run(20);
  TEST_ASSERT_EQUAL(0, changesOfLight(s, 1000));
  s.say(5, blink);
  s.run(300);
  TEST_ASSERT_EQUAL(0, s.radio.led);
  s.say(5, R"({"t":"stop"})");
  s.run(20);
  TEST_ASSERT_EQUAL(kRed, s.radio.led);
  TEST_ASSERT_EQUAL(0, changesOfLight(s, 1000));
  // A motor may run meanwhile, and stopping only the motor changes nothing.
  s.say(5, blink);
  s.say(5, R"({"t":"do","op":"motor.run","speed":"slow"})");
  s.say(5, R"({"t":"do","op":"motor.stop"})");
  s.run(20);
  TEST_ASSERT_GREATER_THAN(2, changesOfLight(s, 1000));
  s.api.setEnabled(false);  // an update
  s.run(20);
  TEST_ASSERT_EQUAL(0, changesOfLight(s, 1000));
  s.api.setEnabled(true);

  expectIn("unknown-value",
           s.say(5, R"({"t":"do","op":"act","name":"blink","args":{"color":"off"},"id":1})"));
  expectIn("unknown-value",
           s.say(5, R"({"t":"do","op":"act","name":"dance","args":{"color":"red"},"id":1})"));
  expectIn("bad-field", s.say(5, R"({"t":"do","op":"act","name":"blink","id":1})"));
}

void test_light() {
  Setup s;
  s.connectTrain();
  s.radio.plug(0, 0x08);
  s.run(100);
  s.api.onClientJoined(5);
  expectIn("\"light\":{}", s.channel.take(5));
  s.say(5, R"({"t":"do","op":"light.set","level":"dim"})");
  s.run(200);
  TEST_ASSERT_EQUAL(30, s.radio.light);
  expectIn("\"key\":\"light\",\"value\":30", s.channel.take(5));
  expectIn("out-of-range", s.say(5, R"({"t":"do","op":"light.set","level":-1,"id":1})"));
}

void test_errors() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  const struct {
    const char* message;
    const char* code;
  } cases[] = {
      {R"({"t":"do","op":"motor.run","speed":"slow","dev":"train2","id":1})", "unknown-role"},
      {R"({"t":"do","op":"motor.run","speed":"slow","dev":7,"id":1})", "bad-field"},
      {R"({"t":"do","op":"motor.run","speed":"warp","id":1})", "unknown-value"},
      {R"({"t":"do","op":"motor.run","speed":101,"id":1})", "out-of-range"},
      {R"({"t":"do","op":"motor.run","speed":{"var":"x"},"id":1})", "bad-field"},
      {R"({"t":"do","op":"motor.run","speed":10,"dir":"up","id":1})", "bad-field"},
      {R"({"t":"do","op":"motor.run","id":1})", "bad-field"},
      {R"({"t":"do","op":"light.set","level":"dim","id":1})", "missing-capability"},
      {R"({"t":"do","op":"light.set","level":"dim","dev":"train1","id":1})", "missing-capability"},
      {R"({"t":"do","op":"sound.play","sound":"horn","id":1})", "missing-capability"},
      {R"({"t":"do","op":"wait","time":1,"id":1})", "unknown-op"},
      {R"({"t":"do","id":1})", "unknown-op"},
      {R"({"t":"program.put","data":{},"id":1})", "bad-version"},
      {R"({"t":"program.put","data":7,"id":1})", "bad-message"},
      {R"({"t":"program.put","program":"../x","data":{},"id":1})", "bad-message"},
      {R"({"t":"program.run","data":{},"id":1})", "bad-version"},
      {R"({"t":"program.run","id":1})", "bad-message"},
      {R"({"t":"program.run","program":"","id":1})", "not-found"},
      {R"({"t":"program.run","program":"p1","data":{},"id":1})", "bad-message"},
      {R"({"t":"program.delete","program":"p1","id":1})", "not-found"},
      {R"({"t":"program.delete","id":1})", "not-found"},
      {R"({"t":"program.other","id":1})", "bad-message"},
      {R"({"t":"program.run","program":"p1","id":1})", "not-found"},
      {R"({"t":"program.get","program":"p1","id":1})", "not-found"},
      {R"({"t":"x.other","id":1})", "bad-message"},
      {R"({"id":1})", "bad-message"},
      {R"({"t":"settings.set","id":1})", "bad-message"},
      {R"({"t":"settings.set","settings":{"level":3},"id":1})", "unsupported-level"},
      {R"({"t":"settings.set","settings":{"lang":"fr"},"id":1})", "unknown-value"},
      {R"({"t":"settings.set","settings":{"durations":{}},"id":1})", "bad-field"},
  };
  for (const auto& test : cases) {
    const std::string answer = s.say(5, test.message);
    expectIn("{\"t\":\"error\",\"id\":1,", answer);
    expectIn((std::string("\"code\":\"") + test.code + "\"").c_str(), answer);
    TEST_ASSERT_EQUAL(0, s.speed());
  }
  for (const char* text : {"", "{", "[]", "7", "null", "\xff\xff", R"({"t":7})", R"({"t":"x"})"}) {
    expect("", s.say(5, text));
  }
  expect("", s.say(9, R"({"t":"do","op":"motor.run","speed":10,"id":1})"));  // never joined
  TEST_ASSERT_EQUAL(0, s.speed());
}

std::string runData(const char* steps) {
  return std::string(
             R"({"t":"program.run","id":1,"data":{"v":1,"rules":[{"when":{"type":"start"},)") +
         R"("do":[)" + steps + "]}]}}";
}
constexpr char kThereAndBack[] =
    R"({"op":"motor.run","dev":"train1","speed":"slow"},{"op":"wait","time":"short"},)"
    R"({"op":"rgb.set","dev":"train1","color":"red"},)"
    R"({"op":"motor.run","dev":"train1","speed":"fast","dir":"rev"},)"
    R"({"op":"wait","time":"medium"},{"op":"motor.stop","dev":"train1"})";

void test_settings() {
  Setup s;
  s.api.onClientJoined(5);
  expect(
      "{\"t\":\"settings\",\"id\":3,\"settings\":{\"level\":0,\"lang\":\"de\",\"devices\":{}}}\n",
      s.say(5, R"({"t":"settings.get","id":3})"));
  expect(
      "{\"t\":\"ok\",\"id\":4}\n{\"t\":\"settings\",\"settings\":{\"level\":0,\"lang\":\"en\","
      "\"devices\":{}}}\n",
      s.say(5, R"({"t":"settings.set","settings":{"lang":"en","level":0},"id":4})"));
  // After a restart.
  PlayApi again(s.engine, s.registry, s.pairings, s.store, s.programs, s.channel);
  again.onClientJoined(1);
  s.channel.sent.clear();
  const char* get = R"({"t":"settings.get","id":1})";
  again.onClientMessage(1, get, strlen(get));
  expectIn("\"lang\":\"en\"", s.channel.take(1));
}

void test_speeds() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.api.onClientJoined(6);
  s.run(200);
  s.channel.sent.clear();
  const char* set =
      R"({"t":"settings.set","id":1,"settings":{"devices":{"train1":{"speeds":{"slow":15,"fast":80}}}}})";
  const std::string heard = s.say(5, set);
  expectIn("{\"t\":\"ok\",\"id\":1}", heard);
  expectIn("\"devices\":{\"train1\":{\"speeds\":{\"slow\":15,\"medium\":60,\"fast\":80}}}", heard);
  s.run(200);
  expectIn("\"speeds\":{\"slow\":15,\"medium\":60,\"fast\":80}", s.channel.take(6));  // manifest
  s.say(5, R"({"t":"do","op":"motor.run","speed":"slow"})");
  TEST_ASSERT_EQUAL(15, s.speed());
  s.say(5, R"({"t":"settings.set","settings":{"devices":{"train1":{"speeds":{"slow":20}}}}})");
  s.run(500);
  TEST_ASSERT_EQUAL(15, s.speed());  // goes on until the next command
  s.say(5, R"({"t":"settings.set","settings":{"devices":{"train1":{"speeds":{"slow":15}}}}})");
  s.say(5, runData(kThereAndBack).c_str());
  s.run(1200);
  TEST_ASSERT_EQUAL(-80, s.speed());
  s.say(5, R"({"t":"stop"})");

  // Nothing changes if anything is wrong.
  const struct {
    const char* devices;
    const char* code;
  } wrong[] = {
      {R"({"train9":{"speeds":{"slow":20}}})", "unknown-role"},
      {R"({"train1":{"speeds":{"slow":20,"fast":0}}})", "out-of-range"},
      {R"({"train1":{"speeds":{"slow":20,"fast":101}}})", "out-of-range"},
      {R"({"train1":{"speeds":{"slow":20,"fast":"90"}}})", "bad-field"},
      {R"({"train1":{"speeds":{"slow":20,"warp":90}}})", "unknown-value"},
      {R"({"train1":{"speeds":{"slow":20},"max":50}})", "bad-field"},
      {R"({"train1":{"speeds":{"slow":20}},"train9":{}})", "unknown-role"},
      {"[]", "bad-field"},
  };
  for (const auto& test : wrong) {
    expectIn(test.code,
             s.say(5, (std::string(R"({"t":"settings.set","id":2,"settings":{"devices":)") +
                       test.devices + "}}")
                          .c_str()));
  }
  expectIn("\"slow\":15,\"medium\":60", s.say(5, R"({"t":"settings.get","id":3})"));
}

void test_blink_in_a_program() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5,
        runData(R"({"op":"act","dev":"train1","name":"blink","args":{"color":"red"}},)"
                R"({"op":"motor.run","dev":"train1","speed":"slow"},{"op":"wait","time":"long"})")
            .c_str());
  s.run(20);
  TEST_ASSERT_EQUAL(30, s.speed());
  TEST_ASSERT_GREATER_THAN(2, changesOfLight(s, 1000));
  s.run(10000);
  TEST_ASSERT_EQUAL(9, s.radio.led);  // ends with the program
  TEST_ASSERT_EQUAL(0, changesOfLight(s, 1000));
}

// SimulatedLego::power of a motor that was stopped.
constexpr int kBrake = 127;

// Steps of the same kind without a pause: each one is to be seen, different kinds start together.
void test_steps_in_a_row_stay_a_moment() {
  constexpr int kRed = 9, kGreen = 6;  // 3.32.21.
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.run(200);
  s.say(5, runData(R"({"op":"motor.run","dev":"train1","speed":"slow"},)"
                   R"({"op":"rgb.set","dev":"train1","color":"red"},)"
                   R"({"op":"motor.stop","dev":"train1"},)"
                   R"({"op":"rgb.set","dev":"train1","color":"green"},)"
                   R"({"op":"motor.run","dev":"train1","speed":"slow","dir":"rev"},)"
                   R"({"op":"act","dev":"train1","name":"blink","args":{"color":"red"}},)"
                   R"({"op":"rgb.set","dev":"train1","color":"green"})")
               .c_str());
  s.run(400);
  TEST_ASSERT_EQUAL(30, s.radio.power);
  TEST_ASSERT_EQUAL(kRed, s.radio.led);
  s.run(500);
  TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  TEST_ASSERT_EQUAL(kGreen, s.radio.led);
  s.run(200);
  TEST_ASSERT_EQUAL(-30, s.speed());
  TEST_ASSERT_INT_WITHIN(1, 3, changesOfLight(s, 850));  // blinks twice
  s.run(100);
  TEST_ASSERT_EQUAL(kGreen, s.radio.led);
  TEST_ASSERT_EQUAL(-30, s.speed());  // the end of the program changes nothing

  // The hand and the stop button do not wait.
  s.say(5, runData(R"({"op":"motor.run","dev":"train1","speed":"slow"},)"
                   R"({"op":"motor.stop","dev":"train1"})")
               .c_str());
  s.run(100);
  TEST_ASSERT_EQUAL(30, s.speed());
  s.say(5, R"({"t":"do","op":"motor.run","speed":"fast"})");
  TEST_ASSERT_EQUAL(90, s.speed());
  s.say(5, R"({"t":"stop"})");
  TEST_ASSERT_EQUAL(0, s.speed());
}

// The hub executes one command after the other, so a color can delay the motor.
void test_steps_before_the_motor_do_not_shorten_the_drive() {
  const char* const kBefore[] = {
      "",
      R"({"op":"rgb.set","dev":"train1","color":"red"},)",
      R"({"op":"rgb.set","dev":"train1","color":"red"},{"op":"rgb.set","dev":"train1","color":"blue"},)",
      R"({"op":"act","dev":"train1","name":"blink","args":{"color":"red"}},)",
      R"({"op":"sound.play","dev":"train1","sound":"horn"},)",
  };
  FakeSpeaker speaker;
  for (const char* before : kBefore) {
    Setup s;
    TEST_ASSERT_TRUE(s.registry.add(speaker));
    s.connectTrain();
    s.api.onClientJoined(5);
    s.run(200);
    s.answerMs = 100;
    s.motorMs.clear();
    const std::string steps = std::string(before) +
                              R"({"op":"motor.run","dev":"train1","speed":"slow"},)"
                              R"({"op":"wait","time":"short"},{"op":"motor.stop","dev":"train1"})";
    s.say(5, runData(steps.c_str()).c_str());
    s.run(2500);
    TEST_ASSERT_EQUAL_MESSAGE(2, s.motorMs.size(), before);
    // Only a light that blinks while the train drives may hold up the stop, by one answer.
    const uint32_t late = strstr(before, "blink") ? s.answerMs + 10 : 0;
    const uint32_t driveMs = s.motorMs[1] - s.motorMs[0];
    TEST_ASSERT_TRUE_MESSAGE(driveMs >= 1000 && driveMs <= 1000 + late, before);
  }
}

void test_train_drives_a_moment_before_a_scene() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.run(200);
  s.say(5, runData(R"({"op":"motor.run","dev":"train1","speed":"slow"},)"
                   R"({"op":"act","dev":"display1","name":"board"})")
               .c_str());
  s.run(400);
  TEST_ASSERT_EQUAL(30, s.radio.power);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
  s.run(200);
  TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Board);
}

// --- Scenes on the display ----------------------------------------------------------------

constexpr char kDriveAndBoard[] =
    R"({"op":"motor.run","dev":"train1","speed":"slow"},{"op":"wait","time":"short"},)"
    R"({"op":"act","dev":"display1","name":"board"},{"op":"wait","time":"long"},)"
    R"({"op":"motor.stop","dev":"train1"})";

// The program has driven and shows its scene.
void driveAndBoard(Setup& s) {
  s.connectTrain();
  s.api.onClientJoined(5);
  s.run(200);
  expectIn("\"ok\"", s.say(5, runData(kDriveAndBoard).c_str()));
  s.run(500);
  TEST_ASSERT_EQUAL(30, s.radio.power);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
  s.run(1000);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Board);
}

void test_scene_holds_the_train_until_the_tap() {
  Setup s;
  driveAndBoard(s);
  TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  s.channel.sent.clear();
  s.run(60000);  // nobody is in a hurry
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Board);
  TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  s.api.onClientJoined(6);
  expectIn("\"state\":\"running\",\"rules\":[{\"rule\":0,\"path\":[2]}]", s.channel.take(6));

  s.api.scenes().tap();
  s.run(1000);  // the people are still getting on
  s.api.scenes().tap();
  TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  s.run(700);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
  TEST_ASSERT_EQUAL(30, s.radio.power);
  s.run(5000);
  TEST_ASSERT_EQUAL(0, s.speed());
  expectIn("\"state\":\"stopped\"", s.channel.take(5));
}

// Whoever stops or drives meanwhile has the last word.
void test_scene_does_not_start_a_train_that_was_stopped() {
  for (const char* message : {R"({"t":"program.stop"})", R"({"t":"stop"})"}) {
    Setup s;
    driveAndBoard(s);
    s.say(5, message);
    TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
    s.api.scenes().tap();
    s.run(5000);
    TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  }
  for (const bool afterTap : {false, true}) {
    Setup s;
    driveAndBoard(s);
    if (afterTap) s.api.scenes().tap();
    s.run(100);
    s.say(5, R"({"t":"do","op":"motor.stop","dev":"train1"})");
    s.api.scenes().tap();
    s.run(3000);
    TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  }
  {  // with the remote control: any command, also a stop
    Setup s;
    driveAndBoard(s);
    s.registry.find(kMotor)->as<MotorCapability>()->setSpeed(0);
    s.api.scenes().tap();
    s.run(3000);
    TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  }
  {
    Setup s;
    driveAndBoard(s);
    s.registry.find(kMotor)->as<MotorCapability>()->setSpeed(-50);
    s.api.scenes().tap();
    s.run(3000);
    TEST_ASSERT_EQUAL(-50, s.speed());
  }
  {
    Setup s;
    driveAndBoard(s);
    s.engine.stopAll();
    TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
    s.run(5000);
    TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  }
  {  // an update or a self-test begins
    Setup s;
    driveAndBoard(s);
    s.api.setEnabled(false);
    TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
    s.run(5000);
    TEST_ASSERT_EQUAL(kBrake, s.radio.power);
  }
}

// Two scenes in a row are one stop, and a stop right behind them does not let the train twitch.
void test_scenes_in_a_row() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5,
        runData(R"({"op":"motor.run","dev":"train1","speed":"slow"},{"op":"wait","time":"short"},)"
                R"({"op":"act","dev":"display1","name":"alight"},)"
                R"({"op":"act","dev":"display1","name":"board"},{"op":"wait","time":"short"},)"
                R"({"op":"act","dev":"display1","name":"load"},{"op":"motor.stop","dev":"train1"},)"
                R"({"op":"wait","time":"short"},{"op":"act","dev":"display1","name":"unload"})")
            .c_str());
  s.run(1500);
  const uint32_t first = s.api.scenes().number();
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Alight);
  s.api.scenes().tap();
  s.run(1600);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Board);
  TEST_ASSERT_EQUAL(first + 1, s.api.scenes().number());
  TEST_ASSERT_EQUAL(0, s.speed());
  s.api.scenes().tap();
  s.run(1700);
  TEST_ASSERT_EQUAL(30, s.speed());
  s.run(1000);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Load);
  s.api.scenes().tap();
  for (int i = 0; i < 200; ++i) {
    s.tick();
    TEST_ASSERT_EQUAL(0, s.speed());
  }
  s.run(1000);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Unload);
  s.api.scenes().tap();
  s.run(2000);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
  s.api.onClientJoined(6);
  expectIn("\"state\":\"stopped\"", s.channel.take(6));
}

void test_trying_a_scene() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  const char* load = R"({"t":"do","op":"act","dev":"display1","name":"load","id":1})";
  expect("{\"t\":\"ok\",\"id\":1}\n", s.say(5, load));
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Load);
  s.run(PlayApi::kTryoutMs + 20);  // disappears by itself
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
  s.say(5, R"({"t":"do","op":"act","name":"board"})");
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Board);
  s.say(5, R"({"t":"stop"})");
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
  expectIn("unknown-value",
           s.say(5, R"({"t":"do","op":"act","dev":"display1","name":"blink","id":1})"));

  // A program replaces it, and only a tap on its own scene counts.
  s.say(5, load);
  s.api.scenes().tap();
  s.say(5, runData(R"({"op":"act","dev":"display1","name":"board"})").c_str());
  s.run(3000);
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::Board);
  expectIn("busy", s.say(5, load));
  s.api.setEnabled(false);
  expectIn("busy", s.say(5, load));
}

void test_scene_listener() {
  struct Recorder : SceneListener {
    void onScene(Scene scene, SceneMoment moment) override {
      log += std::to_string(static_cast<int>(scene)) + (moment == SceneMoment::Shown    ? "+"
                                                        : moment == SceneMoment::Tapped ? "!"
                                                                                        : "-");
    }
    std::string log;
  } recorder;
  Setup s;
  s.api.scenes().setListener(recorder);
  s.api.scenes().show(Scene::Board);
  s.run(5000);
  s.api.scenes().tap();
  s.run(2000);
  s.api.scenes().show(Scene::Unload);
  s.api.scenes().show(Scene::Load);
  s.api.scenes().close();
  s.api.scenes().close();
  expect("1+1!1-4+4-3+3-", recorder.log);
}

// The biggest manifest and program that are possible still fit.
void test_whole_manifest_fits() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  std::string steps;
  for (int i = 0; i < 60; ++i) steps += R"({"op":"act","dev":"display1","name":"board"},)";
  steps += R"({"op":"wait","time":"short"})";
  expectIn("\"ok\"", s.say(5, runData(steps.c_str()).c_str()));

  // Four trains with everything, beside speaker and display, and as many steps as a program has.
  struct FakeLight : LightCapability {
    void setBrightness(int percent) override { value = percent; }
    int brightness() const override { return value; }
    int value = 0;
  };
  struct FakeHub : Device {
    explicit FakeHub(const char* id) : Device(id, kHubType, "A train with a long name") {}
    using Device::addCapability;
  };
  struct FakeRemote : Device {
    explicit FakeRemote(const char* id) : Device(id, kRemoteType, "A remote with a long name") {}
  };
  struct FakeTrain {
    explicit FakeTrain(int number)
        : id("hub-000000000000-" + std::to_string(number)),
          motorId(id + "/m"),
          lightId(id + "/l"),
          hub(id.c_str()),
          motor(motorId.c_str(), FakeDevice::kMotor, &hub),
          lamp(lightId.c_str(), 0, &hub) {
      hub.addCapability(rgb);
      lamp.addCapability(light);
    }
    std::string id, motorId, lightId;
    struct : RgbCapability {
      void setColor(Color) override {}
    } rgb;
    FakeLight light;
    FakeHub hub;
    FakeDevice motor, lamp;
  };
  FakeSpeaker speaker;
  FakeTrain trains[3] = {FakeTrain(1), FakeTrain(2), FakeTrain(3)};
  FakeLeds leds;
  TEST_ASSERT_TRUE(s.registry.add(speaker));
  TEST_ASSERT_TRUE(s.registry.add(leds));
  for (FakeTrain& train : trains) {
    TEST_ASSERT_TRUE(s.registry.add(train.hub));
    TEST_ASSERT_TRUE(s.registry.add(train.motor));
    TEST_ASSERT_TRUE(s.registry.add(train.lamp));
  }
  // More devices are not remembered.
  FakeRemote remotes[DeviceConfig::kMaxDevices - 4] = {
      FakeRemote("remote-1"), FakeRemote("remote-2"), FakeRemote("remote-3"),
      FakeRemote("remote-4")};
  for (FakeRemote& remote : remotes) TEST_ASSERT_TRUE(s.registry.add(remote));
  s.run(200);
  s.api.onClientJoined(6);
  const std::string manifest = s.channel.take(6);
  expectIn("\"role\":\"remote4\"", manifest);
  expectIn("\"role\":\"train4\"", manifest);
  expectIn("\"role\":\"display1\"", manifest);
  expectIn("\"role\":\"leds1\"", manifest);
  // The shortest step there is.
  steps = R"({"op":"stop.all"})";
  while (steps.size() < 3980) steps += R"(,{"op":"stop.all"})";
  expectIn("\"ok\"", s.say(5, runData(steps.c_str()).c_str()));
}

// Whoever drives by hand while a chain runs ends it first. The stop must not come later than the
// new speed, and the chain must not go on.
void test_drive_by_hand_after_a_program() {
  for (const int waited : {10, 100, 250, 400, 600}) {
    Setup s;
    s.connectTrain();
    s.api.onClientJoined(5);
    s.say(5, runData(kThereAndBack).c_str());
    s.run(waited);
    expectIn("\"ok\"", s.say(5, R"({"t":"program.stop","id":2})"));
    expectIn("\"ok\"", s.say(5, R"({"t":"do","op":"motor.run","speed":"medium","id":3})"));
    s.run(300);
    TEST_ASSERT_EQUAL(60, s.speed());
    TEST_ASSERT_EQUAL(60, s.radio.power);
    s.run(5000);
    TEST_ASSERT_EQUAL(60, s.radio.power);
  }
}

// A chain that runs with the old speeds ends.
void test_speeds_end_a_program() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5, runData(kThereAndBack).c_str());
  s.run(100);
  TEST_ASSERT_EQUAL(30, s.speed());
  s.say(5, R"({"t":"settings.set","settings":{"devices":{"train1":{"speeds":{"slow":15}}}}})");
  s.run(100);
  TEST_ASSERT_EQUAL(0, s.speed());
}

void test_level() {
  Setup s;
  s.api.onClientJoined(5);
  expectIn("\"level\":2", s.say(5, R"({"t":"settings.set","settings":{"level":2},"id":4})"));
  PlayApi again(s.engine, s.registry, s.pairings, s.store, s.programs, s.channel);
  again.onClientJoined(1);
  s.channel.sent.clear();
  const char* get = R"({"t":"settings.get","id":1})";
  again.onClientMessage(1, get, strlen(get));
  expectIn("\"level\":2", s.channel.take(1));
}

// --- Programs ----------------------------------------------------------------------------

void test_program() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.run(200);
  expect("{\"t\":\"ok\",\"id\":1}\n", s.say(5, runData(kThereAndBack).c_str()));
  s.run(500);
  TEST_ASSERT_EQUAL(30, s.radio.power);
  std::string heard = s.channel.take(5);
  expectIn(
      "{\"t\":\"run\",\"state\":\"running\",\"rules\":[{\"rule\":0,\"path\":[1]}],\"failed\":[]}",
      heard);
  expectIn("\"key\":\"motor\",\"value\":30", heard);
  s.run(1000);
  TEST_ASSERT_EQUAL(-90, s.speed());
  heard = s.channel.take(5);
  expectIn("\"path\":[4]", heard);
  expectIn("\"key\":\"rgb\",\"value\":\"red\"", heard);
  s.api.onClientJoined(6);  // sees at once what is going on
  expectIn("\"path\":[4]", s.channel.take(6));
  s.run(3000);
  TEST_ASSERT_EQUAL(0, s.speed());
  expectIn("{\"t\":\"run\",\"state\":\"stopped\",\"rules\":[],\"failed\":[]}", s.channel.take(5));
}

// --- Buttons of the remote control ----------------------------------------------------------

struct RemoteSetup : Setup {
  RemoteSetup() {
    api.begin();
    connectTrain();
    connectRemote();
    api.onClientJoined(5);
    run(200);
  }
  void start(const char* rules) {
    const std::string text =
        std::string(R"({"t":"program.run","id":1,"data":{"v":1,"level":2,"rules":[)") + rules +
        "]}}";
    expectIn("\"ok\"", say(5, text.c_str()));
    run(100);
  }
};

constexpr char kButtonRules[] =
    R"({"when":{"type":"button","dev":"remote1","button":"a-plus"},)"
    R"("do":[{"op":"motor.run","dev":"train1","speed":"medium"}]},)"
    R"({"when":{"type":"button","dev":"remote1","button":"b-stop"},)"
    R"("do":[{"op":"motor.run","dev":"train1","speed":"slow","dir":"rev"}]})";

void test_remote_in_the_manifest() {
  Setup s;
  s.api.begin();
  s.api.onClientJoined(5);
  s.connectRemote();
  // Nothing that a button could start.
  expectIn("\"devices\":[]", s.channel.take(5));
  s.connectTrain();
  const std::string all = s.channel.take(5);
  expectIn(
      "{\"role\":\"remote1\",\"name\":\"Handset\",\"icon\":\"remote\",\"online\":true,\"caps\":{"
      "\"buttons\":{\"buttons\":[{\"name\":\"a-plus\",\"icon\":\"remote-a-plus\"},"
      "{\"name\":\"a-stop\",\"icon\":\"remote-a-stop\"},"
      "{\"name\":\"a-minus\",\"icon\":\"remote-a-minus\"},"
      "{\"name\":\"b-plus\",\"icon\":\"remote-b-plus\"},"
      "{\"name\":\"b-stop\",\"icon\":\"remote-b-stop\"},"
      "{\"name\":\"b-minus\",\"icon\":\"remote-b-minus\"}]}}}",
      all);
  TEST_ASSERT_NULL(strstr(all.c_str(), "green\",\"icon"));
  s.radio.switchOff(SimulatedLego::kRemote);
  s.run(200);
  expectIn("\"icon\":\"remote\",\"online\":false", s.channel.take(5));
}

void test_editors_hear_about_buttons() {
  RemoteSetup s;
  s.channel.take(5);
  s.press(RemoteKey::BPlus);
  expectIn("{\"t\":\"state\",\"dev\":\"remote1\",\"key\":\"button\",\"value\":\"b-plus\"}\n",
           s.channel.take(5));
  s.press(RemoteKey::Green);
  TEST_ASSERT_NULL(strstr(s.channel.take(5).c_str(), "\"button\""));
}

void test_button_starts_a_rule() {
  RemoteSetup s;
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(10, s.speed());  // drives by hand, no program runs
  s.press(RemoteKey::AStop);
  s.start(kButtonRules);
  TEST_ASSERT_EQUAL(0, s.speed());
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(60, s.speed());
  // The rule has ended, but the button still belongs to it.
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(60, s.speed());
  // This one is not used by the program.
  s.press(RemoteKey::AMinus);
  TEST_ASSERT_EQUAL(50, s.speed());
  s.say(5, R"({"t":"program.stop"})");
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(10, s.speed());
}

void test_red_button_stops_and_starts_its_rule() {
  RemoteSetup s;
  s.start(R"({"when":{"type":"start"},"do":[{"op":"motor.run","dev":"train1","speed":"fast"}]},)"
          R"({"when":{"type":"button","dev":"remote1","button":"a-stop"},"do":[)"
          R"({"op":"wait","time":1},{"op":"motor.run","dev":"train1","speed":"slow"}]})");
  TEST_ASSERT_EQUAL(90, s.speed());
  s.press(RemoteKey::AStop);
  TEST_ASSERT_EQUAL(0, s.speed());
  s.run(1200);
  TEST_ASSERT_EQUAL(30, s.speed());
}

void test_green_button_ends_the_program() {
  RemoteSetup s;
  s.start(kButtonRules);
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(60, s.speed());
  s.press(RemoteKey::Green);
  TEST_ASSERT_EQUAL(0, s.speed());
  s.press(RemoteKey::BStop);
  TEST_ASSERT_EQUAL(0, s.speed());
  expectIn("\"stopped\"", s.channel.take(5));
}

// Without "dev" the only remote control is meant.
void test_wait_until_a_button() {
  RemoteSetup s;
  s.start(R"({"when":{"type":"start"},"do":[)"
          R"({"op":"wait.until","until":{"type":"button","button":"a-minus"}},)"
          R"({"op":"motor.run","dev":"train1","speed":"slow"}]})");
  s.press(RemoteKey::APlus);
  TEST_ASSERT_EQUAL(10, s.speed());
  s.press(RemoteKey::AMinus);
  TEST_ASSERT_EQUAL(30, s.speed());
}

// The program was checked with the remote control.
void test_forgotten_remote_ends_the_program() {
  RemoteSetup s;
  s.start(kButtonRules);
  s.press(RemoteKey::APlus);
  s.radio.switchOff(SimulatedLego::kRemote);
  s.run(200);
  TEST_ASSERT_EQUAL(60, s.speed());  // only out of reach
  s.pairings.forget(kRemote, s.lego);
  s.run(200);
  expectIn("\"stopped\"", s.channel.take(5));
}

// As the tablet records them: any speed, and a pause between all steps.
void test_recorded_program() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.run(200);
  const std::string recorded = runData(
      R"({"op":"motor.run","dev":"train1","speed":47},{"op":"wait","time":0.3},)"
      R"({"op":"motor.run","dev":"train1","speed":82},{"op":"wait","time":1.2},)"
      R"({"op":"motor.stop","dev":"train1"},{"op":"wait","time":0.2},)"
      R"({"op":"motor.run","dev":"train1","speed":35,"dir":"rev"},{"op":"wait","time":0.7},)"
      R"({"op":"motor.stop","dev":"train1"})");
  expect("{\"t\":\"ok\",\"id\":1}\n", s.say(5, recorded.c_str()));
  // How long each speed lasts. Pauses below the minimum time of 0.5 s count, too.
  const struct {
    int speed;
    uint32_t ms;
  } wanted[] = {{47, 300}, {82, 1200}, {0, 200}, {-35, 700}};
  s.run(50);
  for (const auto& part : wanted) {
    TEST_ASSERT_EQUAL(part.speed, s.speed());
    s.run(part.ms);
  }
  TEST_ASSERT_EQUAL(0, s.speed());
  expectIn("\"stopped\"", s.channel.take(5));
}

void test_program_repeats_until_stop() {
  const std::string forever = runData(
      (std::string(R"({"op":"repeat","count":"forever","do":[)") + kThereAndBack + "]}").c_str());
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5, forever.c_str());
  s.run(4800);                       // a pass takes 4.5 s: the stop at its end stays a moment, too
  TEST_ASSERT_EQUAL(30, s.speed());  // the second time
  expectIn("\"path\":[0,1]", s.channel.take(5));
  s.api.onClientLeft(5);
  s.run(4500);
  TEST_ASSERT_EQUAL(30, s.speed());  // goes on without the tablet

  s.api.onClientJoined(6);
  expect("{\"t\":\"ok\",\"id\":2}\n", s.say(6, R"({"t":"program.stop","id":2})"));
  TEST_ASSERT_EQUAL(0, s.speed());
  s.run(5000);
  TEST_ASSERT_EQUAL(0, s.speed());
  expectIn("\"stopped\"", s.channel.take(6));

  // The remote control and the display stop everything.
  s.say(6, forever.c_str());
  s.run(100);
  TEST_ASSERT_EQUAL(30, s.speed());
  s.engine.stopAll();
  s.run(5000);
  TEST_ASSERT_EQUAL(0, s.speed());

  // So does an update or a self-test.
  s.say(6, forever.c_str());
  s.run(100);
  s.api.setEnabled(false);
  TEST_ASSERT_EQUAL(0, s.speed());
  s.run(5000);
  TEST_ASSERT_EQUAL(0, s.speed());
  expectIn("\"busy\"", s.say(6, forever.c_str()));
}

void test_program_errors() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5,
        runData(R"({"op":"motor.run","dev":"train1","speed":"slow"},{"op":"wait","time":"long"})")
            .c_str());
  s.run(100);
  // Not accepted: the first one goes on.
  expect(
      "{\"t\":\"error\",\"id\":1,\"code\":\"unknown-role\",\"msg\":\"program not accepted\","
      "\"at\":{\"rule\":0,\"path\":[1],\"field\":\"dev\"}}\n",
      s.say(5,
            runData(R"({"op":"wait","time":"short"},{"op":"motor.stop","dev":"train2"})").c_str()));
  expectIn("unsupported-level",
           s.say(5, runData(R"({"op":"var.set","name":"n","value":1})").c_str()));
  TEST_ASSERT_EQUAL(30, s.speed());

  std::string steps = R"({"op":"wait","time":"short"})";
  while (steps.size() < ProgramRunner::kMaxProgram) steps += R"(,{"op":"wait","time":"short"})";
  expectIn("too-large", s.say(5, runData(steps.c_str()).c_str()));
  TEST_ASSERT_EQUAL(30, s.speed());
}

void test_program_survives_lost_hub() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5,
        runData((std::string(R"({"op":"repeat","count":"forever","do":[)") + kThereAndBack + "]}")
                    .c_str())
            .c_str());
  s.run(500);
  s.radio.switchOff(SimulatedLego::kTrain);
  s.run(5000);
  std::string heard = s.channel.take(5);
  expectIn("\"failed\":[{\"dev\":\"train1\",\"rule\":0,\"path\":[0,", heard);
  s.radio.setSwitchedOn(SimulatedLego::kTrain, true);
  bool moved = false;
  for (int i = 0; i < 3000; ++i) {
    s.tick();
    moved = moved || s.speed() == 30;
  }
  TEST_ASSERT_TRUE(moved);

  // Another top speed: the program was checked for the old one.
  s.pairings.setMotorLimit(kMotor, 50);
  s.run(100);
  TEST_ASSERT_EQUAL(0, s.speed());
  s.run(5000);
  TEST_ASSERT_EQUAL(0, s.speed());
}

void test_stored_programs() {
  Setup s;
  s.connectTrain();
  s.api.begin();
  s.api.onClientJoined(5);
  s.run(200);
  const std::string data = std::string(R"({"v":1,"name":"Hin und her","level":1,"rules":[)") +
                           R"({"when":{"type":"start"},"do":[)" + kThereAndBack + "]}]}";
  const std::string put = R"({"t":"program.put","id":1,"data":)" + data + "}";
  expect(
      "{\"t\":\"ok\",\"id\":1,\"program\":\"p1\"}\n{\"t\":\"programs\",\"programs\":[{\"program\":"
      "\"p1\",\"name\":\"Hin und her\",\"level\":1}]}\n",
      s.say(5, put.c_str()));
  TEST_ASSERT_EQUAL(0, s.speed());
  expect((R"({"t":"program","id":2,"program":"p1","data":)" + data + "}\n").c_str(),
         s.say(5, R"({"t":"program.get","program":"p1","id":2})"));

  // After a restart.
  PlayApi again(s.engine, s.registry, s.pairings, s.store, s.programs, s.channel);
  again.begin();
  s.channel.sent.clear();
  again.onClientJoined(1);
  expectIn("\"name\":\"Hin und her\"", s.channel.take(1));
  const char* run = R"({"t":"program.run","program":"p1","id":1})";
  again.onClientMessage(1, run, strlen(run));
  s.engine.tick(nowMs);
  TEST_ASSERT_EQUAL(30, s.speed());
  s.channel.sent.clear();
  again.update(nowMs);
  expectIn("\"program\":\"p1\"", s.channel.take(1));
  // Another one is stored and one is deleted meanwhile.
  again.onClientMessage(1, put.c_str(), put.size());
  expectIn("\"p2\"", s.channel.take(1));
  const char* remove = R"({"t":"program.delete","program":"p1","id":1})";
  again.onClientMessage(1, remove, strlen(remove));
  TEST_ASSERT_NULL(strstr(s.channel.take(1).c_str(), "\"p1\""));
  TEST_ASSERT_EQUAL(30, s.speed());
  for (int i = 0; i < 7; ++i) again.onClientMessage(1, put.c_str(), put.size());
  s.channel.sent.clear();
  again.onClientMessage(1, put.c_str(), put.size());
  expectIn("storage-full", s.channel.take(1));
  s.programs.works = false;
  const std::string replace = R"({"t":"program.put","program":"p2","id":1,"data":)" + data + "}";
  again.onClientMessage(1, replace.c_str(), replace.size());
  expectIn("storage-full", s.channel.take(1));
}

// What the display shows, and starting without any editor.
void test_programs_at_the_display() {
  Setup s;
  s.connectTrain();
  s.api.begin();
  ProgramShelf& shelf = s.api;
  using Result = ProgramShelf::StartResult;
  TEST_ASSERT_NULL(shelf.programId(0));
  TEST_ASSERT_NULL(shelf.programId(shelf.programSlots()));
  TEST_ASSERT_TRUE(shelf.startProgram("p2") == Result::Missing);
  TEST_ASSERT_NULL(shelf.runningProgram());

  const uint32_t before = shelf.programsRevision();
  s.api.onClientJoined(5);
  s.say(5, (R"({"t":"program.put","id":1,"program":"p2","data":{"v":1,"rules":[{"when":)"
            R"({"type":"start"},"do":[)" +
            std::string(kThereAndBack) + "]}]}}")
               .c_str());
  s.api.onClientLeft(5);
  TEST_ASSERT_TRUE(shelf.programsRevision() != before);
  TEST_ASSERT_EQUAL_STRING("p2", shelf.programId(0));
  TEST_ASSERT_TRUE(shelf.programPreview(0).pictures[0].kind == StepPicture::Kind::Forwards);

  TEST_ASSERT_TRUE(shelf.startProgram("p2") == Result::Started);
  s.run(50);
  TEST_ASSERT_EQUAL(30, s.speed());
  TEST_ASSERT_EQUAL_STRING("p2", shelf.runningProgram());
  TEST_ASSERT_FALSE(shelf.programFailed());
  TEST_ASSERT_FALSE(s.api.hasClients());
  s.api.onClientJoined(6);  // an editor that connects meanwhile
  TEST_ASSERT_TRUE(s.api.hasClients());
  expectIn("\"state\":\"running\",\"program\":\"p2\"", s.channel.take(6));
  s.engine.stopAll();
  TEST_ASSERT_EQUAL(0, s.speed());
  TEST_ASSERT_NULL(shelf.runningProgram());

  s.api.setEnabled(false);
  TEST_ASSERT_TRUE(shelf.startProgram("p2") == Result::Busy);
  s.api.setEnabled(true);

  // After switching on: the programs are there, the train is not.
  Setup other;
  other.programs.programs = s.programs.programs;
  other.api.begin();
  TEST_ASSERT_EQUAL_STRING("p2", other.api.programId(0));
  TEST_ASSERT_TRUE(other.api.startProgram("p2") == Result::Refused);
}

ProgramPreview previewOfSteps(const char* steps) {
  JsonDocument document;
  const std::string text = std::string(R"({"rules":[{"do":[)") + steps + "]}]}";
  TEST_ASSERT_FALSE(deserializeJson(document, text));
  return previewOf(document.as<JsonObjectConst>());
}

void test_preview() {
  using Kind = StepPicture::Kind;
  const auto first = [](const char* step) { return previewOfSteps(step).pictures[0]; };
  TEST_ASSERT_TRUE(first(R"({"op":"motor.run","speed":"slow"})").kind == Kind::Forwards);
  TEST_ASSERT_TRUE(first(R"({"op":"motor.run","speed":"slow","dir":"fwd"})").kind ==
                   Kind::Forwards);
  TEST_ASSERT_TRUE(first(R"({"op":"motor.run","speed":"slow","dir":"rev"})").kind ==
                   Kind::Backwards);
  TEST_ASSERT_TRUE(first(R"({"op":"motor.run","speed":-20})").kind == Kind::Backwards);
  TEST_ASSERT_TRUE(first(R"({"op":"motor.run","speed":-20,"dir":"rev"})").kind == Kind::Forwards);
  TEST_ASSERT_TRUE(first(R"({"op":"motor.stop"})").kind == Kind::MotorStop);
  TEST_ASSERT_TRUE(first(R"({"op":"wait","time":"short"})").kind == Kind::Wait);
  TEST_ASSERT_TRUE(first(R"({"op":"light.set","level":"bright"})").kind == Kind::LightOn);
  TEST_ASSERT_TRUE(first(R"({"op":"light.set","level":40})").kind == Kind::LightOn);
  TEST_ASSERT_TRUE(first(R"({"op":"light.set","level":"off"})").kind == Kind::LightOff);
  TEST_ASSERT_TRUE(first(R"({"op":"light.set","level":0})").kind == Kind::LightOff);
  TEST_ASSERT_TRUE(first(R"({"op":"rgb.set","color":"blue"})").kind == Kind::Color);
  TEST_ASSERT_TRUE(first(R"({"op":"rgb.set","color":"blue"})").color == Color::Blue);
  TEST_ASSERT_TRUE(first(R"({"op":"sound.play","sound":"horn"})").kind == Kind::Sound);
  TEST_ASSERT_TRUE(first(R"({"op":"act","name":"blink"})").kind == Kind::Blink);
  const StepPicture scene = first(R"({"op":"act","dev":"display1","name":"unload"})");
  TEST_ASSERT_TRUE(scene.kind == Kind::Scene && scene.scene == Scene::Unload);
  TEST_ASSERT_TRUE(first(R"({"op":"act","name":"dance"})").kind == Kind::Other);
  TEST_ASSERT_TRUE(first(R"({"op":"new"})").kind == Kind::Other);

  const std::string wait = R"({"op":"wait"},)";
  const std::string stop = R"({"op":"motor.stop"})";
  ProgramPreview preview = previewOfSteps((wait + wait + wait + stop).c_str());
  TEST_ASSERT_EQUAL(4, preview.count);
  TEST_ASSERT_FALSE(preview.more);
  TEST_ASSERT_EQUAL(1, preview.repeats);
  preview = previewOfSteps((wait + wait + wait + wait + stop).c_str());
  TEST_ASSERT_EQUAL(4, preview.count);
  TEST_ASSERT_TRUE(preview.more);

  preview = previewOfSteps((R"({"op":"repeat","count":3,"do":[)" + wait + stop + "]}").c_str());
  TEST_ASSERT_EQUAL(3, preview.repeats);
  TEST_ASSERT_EQUAL(2, preview.count);
  preview = previewOfSteps(R"({"op":"repeat","count":"forever","do":[{"op":"wait"}]})");
  TEST_ASSERT_EQUAL(ProgramPreview::kForever, preview.repeats);
  preview = previewOfSteps((wait + R"({"op":"repeat","count":3,"do":[]})").c_str());
  TEST_ASSERT_EQUAL(1, preview.repeats);
  TEST_ASSERT_TRUE(preview.pictures[1].kind == Kind::Repeat);

  TEST_ASSERT_EQUAL(0, previewOf(JsonObjectConst()).count);
}

// --- Safety ------------------------------------------------------------------------------

void test_leaving_stops_the_train() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.api.onClientJoined(6);
  s.say(5, R"({"t":"do","op":"motor.run","speed":"slow"})");
  s.api.onClientLeft(6);
  TEST_ASSERT_EQUAL(30, s.speed());  // the other one drives
  s.api.onClientLeft(5);
  TEST_ASSERT_EQUAL(0, s.speed());

  // Somebody has taken over at the display or with the remote control.
  s.api.onClientJoined(7);
  s.say(7, R"({"t":"do","op":"motor.run","speed":"slow"})");
  s.registry.find(kMotor)->as<MotorCapability>()->setSpeed(40);
  s.api.onClientLeft(7);
  TEST_ASSERT_EQUAL(40, s.speed());
}

// A program goes on without its client, so a lost "stop" must end it in another way.
void test_lost_message_stops_everything() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5, runData(kThereAndBack).c_str());
  s.run(100);
  TEST_ASSERT_EQUAL(30, s.speed());
  s.channel.take(5);
  s.api.onMessageLost();
  s.api.onClientLeft(5);
  TEST_ASSERT_EQUAL(0, s.speed());
  s.run(5000);
  TEST_ASSERT_EQUAL(0, s.speed());
  s.api.onClientJoined(6);
  expectIn("\"state\":\"stopped\"", s.channel.take(6));
}

// The hub has another motor by now, which somebody else drives.
void test_leaving_keeps_other_motor() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5, R"({"t":"do","op":"motor.run","speed":"slow"})");
  s.radio.unplug(1);
  s.radio.plug(0, 0x02);
  s.tick();
  TEST_ASSERT_NULL(s.registry.find(kMotor));
  auto* other = s.registry.find(kOtherMotor)->as<MotorCapability>();
  other->setSpeed(40);
  TEST_ASSERT_EQUAL(1, other->commandCount());  // as many as the first one had
  s.api.onClientLeft(5);
  TEST_ASSERT_EQUAL(40, other->speed());
}

void test_only_the_motor_under_test() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  const char* run = R"({"t":"do","op":"motor.run","speed":"slow","id":1})";
  s.api.enableOnly(kOtherMotor);
  expectIn("\"busy\"", s.say(5, run));
  TEST_ASSERT_EQUAL(0, s.speed());
  s.api.enableOnly(kMotor);
  expectIn("\"ok\"", s.say(5, run));
  TEST_ASSERT_EQUAL(30, s.speed());
  s.say(5, R"({"t":"stop"})");
  s.api.enableOnly(kOtherMotor);
  s.api.setEnabled(true);
  expectIn("\"ok\"", s.say(5, run));
}

void test_busy() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5, R"({"t":"do","op":"motor.run","speed":"slow"})");
  s.api.setEnabled(false);
  expectIn("\"busy\"", s.say(5, R"({"t":"do","op":"motor.run","speed":"fast","id":1})"));
  TEST_ASSERT_EQUAL(30, s.speed());
  expect("{\"t\":\"ok\",\"id\":2}\n", s.say(5, R"({"t":"stop","id":2})"));
  TEST_ASSERT_EQUAL(0, s.speed());
}

void test_lost_hub() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  s.say(5, R"({"t":"do","op":"rgb.set","color":"red"})");
  s.run(200);
  s.channel.take(5);
  s.radio.switchOff(SimulatedLego::kTrain);
  s.run(200);
  const std::string lost = s.channel.take(5);
  expectIn("\"t\":\"manifest\"", lost);
  expectIn("\"online\":false", lost);
  expectIn("\"failed\"", s.say(5, R"({"t":"do","op":"motor.run","speed":"slow","id":1})"));
  s.radio.setSwitchedOn(SimulatedLego::kTrain, true);
  s.run(20000);
  expectIn("\"online\":true", s.channel.take(5));
  TEST_ASSERT_EQUAL(0, s.speed());
  s.say(5, R"({"t":"do","op":"motor.run","speed":"slow"})");
  TEST_ASSERT_EQUAL(30, s.speed());

  s.pairings.forget(kHub, s.lego);
  s.run(200);
  expectIn("\"devices\":[]", s.channel.take(5));
}

void test_long_name_and_other_symbol() {
  Setup s;
  s.connectTrain();
  // 15 letters of 2 bytes, then one byte each: 31 bytes are stored.
  s.pairings.rename(kHub, "ääääääääääääääää");
  s.pairings.setSymbol(kHub, DeviceSymbol::Rocket);
  char text[PlayApi::kMaxMessage];
  TEST_ASSERT_GREATER_THAN(
      0, writeManifest(s.pairings, s.registry, ManifestForm::Message, text, sizeof(text)));
  expectIn("\"name\":\"äääääääääääääää\"", text);
  TEST_ASSERT_NULL(strstr(text, "icon\":\"train"));
  s.pairings.rename(kHub, "abcdefghijklmnopqrstuvwxyz");
  writeManifest(s.pairings, s.registry, ManifestForm::Message, text, sizeof(text));
  expectIn("\"name\":\"abcdefghijklmnopqrstuvwx\"", text);
  TEST_ASSERT_EQUAL(0, writeManifest(s.pairings, s.registry, ManifestForm::Message, text, 100));
}

void test_no_devices() {
  Setup s;
  s.api.onClientJoined(5);
  expectIn("\"devices\":[]", s.channel.take(5));
  expectIn("missing-capability", s.say(5, R"({"t":"do","op":"motor.run","speed":10,"id":1})"));
}

// --- Self-test ---------------------------------------------------------------------------

class Person : public selftest::Prompt {
 public:
  bool hasTouch() const override { return true; }
  void showTarget(const selftest::Rect&) override {}
  void showQuestion(selftest::Question) override { asked_ = true; }
  void showInstruction(selftest::Instruction instruction, int detail) override {
    if (instruction == selftest::Instruction::PressKeyTimes) askedKey = selftest::keyOf(detail);
  }
  void clear() override {}
  bool takeTouch(selftest::Point&) override { return false; }
  selftest::Answer takeAnswer() override {
    const bool asked = asked_;
    asked_ = false;
    return asked ? selftest::Answer::Yes : selftest::Answer::None;
  }
  int askedKey = -1;

 private:
  bool asked_ = false;
};

struct TestRun : Setup {
  LegoTestBench bench{lego, registry};
  Person person;
  HubStep hub{"connect-hub", bench, 30000};
  HoldTrainStep hold{"hold-train", bench, 30000};
  WebDriveStep drive{"web-drive", bench, api};
  WebDriveStep leave{"web-leave", bench, api};
  WebDriveStep program{"web-program", bench, api};
  WebDriveStep stored{"stored-program", bench, api, "hwcheck"};
  ButtonProgramStep button{"remote-button", bench, api};
  selftest::Step* steps[7] = {&hub, &hold, &drive, &leave, &program, &stored, &button};
  selftest::Suite suite{"play", steps, 7};
  selftest::Runner runner{&suite, 1, person};
  bool editorStops = true;

  // Does what scripts/play_check.py does.
  bool runTest() {
    uint32_t startedMs = 0;
    uint32_t client = 10;
    api.setEnabled(false);
    runner.start(nowMs);
    for (int i = 0; i < 20000 && !runner.finished(); ++i) {
      tick();
      runner.tick(nowMs);
      if (api.enabled() && startedMs == 0 && speed() == 0) {
        api.onClientJoined(++client);
        if (runner.currentStep() >= 4) {
          std::string message =
              runData(R"({"op":"motor.run","dev":"train1","speed":"medium"},)"
                      R"({"op":"rgb.set","dev":"train1","color":"red"},)"
                      R"({"op":"rgb.set","dev":"train1","color":"green"},)"
                      R"({"op":"rgb.set","dev":"train1","color":"blue"},)"
                      R"({"op":"wait","time":"medium"},{"op":"motor.stop","dev":"train1"})");
          if (runner.currentStep() == 5) {
            message.replace(message.find("program.run\""), 12,
                            "program.put\",\"program\":\"hwcheck\"");
          }
          if (runner.currentStep() == 6) {
            const std::string start = R"({"type":"start"})";
            message.replace(message.find(start), start.size(),
                            R"({"type":"button","dev":"remote1","button":"a-plus"})");
          }
          say(client, message.c_str());
        } else {
          say(client, R"({"t":"do","op":"motor.run","speed":"medium"})");
        }
        startedMs = nowMs;
      } else if (startedMs != 0 && nowMs - startedMs > 2500 && speed() != 0 && editorStops &&
                 runner.currentStep() < 4) {
        if (runner.currentStep() == 2) say(client, R"({"t":"stop"})");
        api.onClientLeft(client);
      } else if (!api.enabled()) {
        if (startedMs != 0) api.onClientLeft(client);
        startedMs = 0;
      }
      if (person.askedKey >= 0) {
        press(static_cast<RemoteKey>(person.askedKey));
        person.askedKey = -1;
      }
    }
    return runner.passed();
  }
  const char* report() {
    static char text[1024];
    runner.report(text, sizeof(text));
    return text;
  }
};

void test_scene_step() {
  Setup s;
  Person person;
  SceneStep step("display-scene", s.api.scenes());
  s.api.setEnabled(false);
  TEST_ASSERT_TRUE(step.begin(person, nowMs) == selftest::Status::Running);
  s.run(2000);
  TEST_ASSERT_TRUE(step.poll(person, nowMs) == selftest::Status::Running);
  s.api.scenes().tap();
  selftest::Status status = selftest::Status::Running;
  for (int i = 0; i < 300 && status == selftest::Status::Running; ++i) {
    s.tick();
    status = step.poll(person, nowMs);
  }
  TEST_ASSERT_TRUE(status == selftest::Status::Pass);
  expectIn("tapped after 20", step.detail());
  step.begin(person, nowMs);
  s.api.scenes().close();
  TEST_ASSERT_TRUE(step.poll(person, nowMs) == selftest::Status::Fail);
  step.begin(person, nowMs);
  step.end();
  TEST_ASSERT_TRUE(s.api.scenes().scene() == Scene::None);
}

void test_self_test() {
  TestRun s;
  TEST_ASSERT_FALSE(s.runTest());
  TEST_ASSERT_EQUAL_STRING("no train is paired, search for it first", s.hub.detail());
  s.connectTrain();
  TEST_ASSERT_TRUE_MESSAGE(s.runTest(), s.report());
  expectIn("off 35, on 1", s.drive.detail());
  expectIn("off 35, on 1", s.program.detail());
  expectIn("off 35, on 1", s.stored.detail());
  TEST_ASSERT_EQUAL_STRING("no remote control connected", s.button.detail());
  s.api.begin();
  s.connectRemote();
  TEST_ASSERT_TRUE_MESSAGE(s.runTest(), s.report());
  expectIn("off 35, on 1", s.button.detail());
  TEST_ASSERT_FALSE(s.api.enabled());

  s.editorStops = false;
  TEST_ASSERT_FALSE(s.runTest());
  TEST_ASSERT_EQUAL_STRING("the editor did not stop the motor", s.drive.detail());
  TEST_ASSERT_EQUAL(0, s.speed());
  s.editorStops = true;

  s.radio.motorBlocked = true;
  TEST_ASSERT_FALSE(s.runTest());
  expectIn("motor did not run", s.drive.detail());
}

// --- Sounds -------------------------------------------------------------------------------

void test_train_with_a_speaker() {
  Setup s;
  FakeSpeaker speaker;
  TEST_ASSERT_TRUE(s.registry.add(speaker));
  s.connectTrain();
  s.api.onClientJoined(5);
  expectIn(
      "\"sound\":{\"hold\":2,\"sounds\":[{\"name\":\"horn\",\"icon\":\"sound-horn\"},"
      "{\"name\":\"bell\",\"icon\":\"sound-bell\"}]}",
      s.channel.take(5));

  expect(
      "{\"t\":\"ok\",\"id\":1}\n",
      s.say(5,
            "{\"t\":\"do\",\"id\":1,\"op\":\"sound.play\",\"dev\":\"train1\",\"sound\":\"horn\"}"));
  TEST_ASSERT_EQUAL_STRING("horn", speaker.playing.c_str());
  TEST_ASSERT_EQUAL_STRING(kMotor, speaker.of.c_str());  // its own horn
  s.say(5, "{\"t\":\"stop\"}");
  TEST_ASSERT_EQUAL_STRING("", speaker.playing.c_str());

  expectIn("\"code\":\"unknown-value\"",
           s.say(5, "{\"t\":\"do\",\"id\":2,\"op\":\"sound.play\",\"sound\":\"moo\"}"));
  expectIn("\"code\":\"bad-field\"", s.say(5, "{\"t\":\"do\",\"id\":3,\"op\":\"sound.play\"}"));
  s.api.setEnabled(false);
  expectIn("\"code\":\"busy\"",
           s.say(5, "{\"t\":\"do\",\"id\":4,\"op\":\"sound.play\",\"sound\":\"horn\"}"));
}

void test_sound_without_a_speaker() {
  Setup s;
  s.connectTrain();
  s.api.onClientJoined(5);
  expectIn("\"code\":\"missing-capability\"",
           s.say(5, "{\"t\":\"do\",\"id\":1,\"op\":\"sound.play\",\"sound\":\"horn\"}"));
}

void test_program_with_a_sound() {
  Setup s;
  FakeSpeaker speaker;
  TEST_ASSERT_TRUE(s.registry.add(speaker));
  s.connectTrain();
  s.api.onClientJoined(5);
  constexpr char kProgram[] =
      "{\"t\":\"program.run\",\"id\":1,\"data\":{\"v\":1,\"rules\":[{\"when\":{\"type\":\"start\"},"
      "\"do\":[{\"op\":\"sound.play\",\"dev\":\"train1\",\"sound\":\"horn\"},"
      "{\"op\":\"wait\",\"time\":\"short\"},"
      "{\"op\":\"sound.play\",\"dev\":\"train1\",\"sound\":\"bell\"}]}]}}";
  expectIn("\"t\":\"ok\"", s.say(5, kProgram));
  s.run(500);
  TEST_ASSERT_EQUAL_STRING("horn", speaker.playing.c_str());
  TEST_ASSERT_EQUAL_STRING(kMotor, speaker.of.c_str());
  s.run(1000);
  // The program is over, its last sound may end by itself.
  TEST_ASSERT_EQUAL_STRING("bell", speaker.playing.c_str());

  s.say(5, kProgram);
  s.run(500);
  s.say(5, "{\"t\":\"program.stop\",\"id\":2}");
  TEST_ASSERT_EQUAL_STRING("", speaker.playing.c_str());
}

void test_leds() {
  Setup s;
  FakeLeds leds;
  TEST_ASSERT_TRUE(s.registry.add(leds));
  s.api.onClientJoined(5);
  s.run(200);
  // Nothing without a train, like the display.
  TEST_ASSERT_NULL(strstr(s.channel.take(5).c_str(), "leds1"));
  s.connectTrain();
  s.run(200);
  const std::string joined = s.channel.take(5);
  expectIn("{\"role\":\"leds1\",\"icon\":\"leds\",\"caps\":{\"rgb\":{\"colors\":[\"red\",", joined);
  expectIn(
      "{\"name\":\"rainbow\",\"icon\":\"leds-rainbow\",\"level\":1,\"changes\":\"rgb\",\"hold\":2}",
      joined);
  expectIn(R"({"t":"state","dev":"leds1","key":"rgb","value":"off"})", joined);

  expect("{\"t\":\"ok\",\"id\":1}\n",
         s.say(5, R"({"t":"do","op":"rgb.set","dev":"leds1","color":"blue","id":1})"));
  TEST_ASSERT_TRUE(leds.color == Color::Blue && leds.effect == LightEffect::Steady);
  s.run(200);
  expect("{\"t\":\"state\",\"dev\":\"leds1\",\"key\":\"rgb\",\"value\":\"blue\"}\n",
         s.channel.take(5));

  s.say(5, R"({"t":"do","op":"act","dev":"leds1","name":"chase","args":{"color":"green"}})");
  TEST_ASSERT_TRUE(leds.color == Color::Green && leds.effect == LightEffect::Chase);
  s.say(5, R"({"t":"stop"})");
  TEST_ASSERT_TRUE(leds.frozen);
  s.say(5, R"({"t":"do","op":"act","dev":"leds1","name":"rainbow"})");
  TEST_ASSERT_TRUE(leds.effect == LightEffect::Rainbow);
  s.run(200);
  expect("{\"t\":\"state\",\"dev\":\"leds1\",\"key\":\"rgb\",\"value\":\"none\"}\n",
         s.channel.take(5));

  // The light of the train is another one.
  const int trainLed = s.radio.led;
  s.say(5, R"({"t":"do","op":"act","dev":"leds1","name":"blink","args":{"color":"red"}})");
  TEST_ASSERT_TRUE(leds.effect == LightEffect::Blink);
  s.run(500);
  TEST_ASSERT_EQUAL(trainLed, s.radio.led);
  s.say(5, R"({"t":"do","op":"rgb.set","dev":"train1","color":"red"})");
  s.run(50);
  TEST_ASSERT_EQUAL(9, s.radio.led);
  TEST_ASSERT_TRUE(leds.effect == LightEffect::Blink);

  const auto error = [&](const char* code, const char* rest) {
    const std::string message = std::string(R"({"t":"do","id":1,"op":)") + rest + "}";
    expectIn((std::string("\"code\":\"") + code + "\"").c_str(), s.say(5, message.c_str()));
  };
  error("ambiguous-role", R"("rgb.set","color":"red")");
  error("ambiguous-role", R"("act","name":"blink","args":{"color":"red"})");
  error("unknown-value", R"("act","dev":"train1","name":"chase","args":{"color":"red"})");
  error("unknown-value", R"("act","dev":"leds1","name":"dance")");
  error("unknown-value", R"("act","dev":"leds1","name":"chase","args":{"color":"off"})");
  error("bad-field", R"("act","dev":"leds1","name":"chase")");
  error("missing-capability", R"("motor.run","dev":"leds1","speed":"slow")");
  // Only the lamps can do that.
  expectIn("\"ok\"", s.say(5, R"({"t":"do","op":"act","name":"rainbow","id":1})"));
  s.api.setEnabled(false);
  error("busy", R"("act","dev":"leds1","name":"rainbow")");
}

void test_leds_in_a_program() {
  Setup s;
  FakeLeds leds;
  TEST_ASSERT_TRUE(s.registry.add(leds));
  s.connectTrain();
  s.api.onClientJoined(5);
  expectIn("\"ok\"", s.say(5, runData(R"({"op":"rgb.set","dev":"leds1","color":"red"},
      {"op":"act","dev":"leds1","name":"chase","args":{"color":"blue"}},
      {"op":"rgb.set","dev":"train1","color":"green"},
      {"op":"act","dev":"leds1","name":"rainbow"},
      {"op":"wait","time":"short"})")
                                  .c_str()));
  s.run(100);
  TEST_ASSERT_TRUE(leds.color == Color::Red);
  s.run(500);
  TEST_ASSERT_TRUE(leds.effect == LightEffect::Chase && leds.color == Color::Blue);
  s.run(1000);
  TEST_ASSERT_TRUE(leds.effect == LightEffect::Rainbow);
  TEST_ASSERT_FALSE(leds.frozen);
  s.run(3000);
  TEST_ASSERT_TRUE(leds.frozen);  // the program is over
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_greeting);
  RUN_TEST(test_drive);
  RUN_TEST(test_top_speed_applies);
  RUN_TEST(test_color);
  RUN_TEST(test_light);
  RUN_TEST(test_blink);
  RUN_TEST(test_blink_in_a_program);
  RUN_TEST(test_steps_in_a_row_stay_a_moment);
  RUN_TEST(test_steps_before_the_motor_do_not_shorten_the_drive);
  RUN_TEST(test_train_drives_a_moment_before_a_scene);
  RUN_TEST(test_scene_holds_the_train_until_the_tap);
  RUN_TEST(test_scene_does_not_start_a_train_that_was_stopped);
  RUN_TEST(test_scenes_in_a_row);
  RUN_TEST(test_trying_a_scene);
  RUN_TEST(test_scene_listener);
  RUN_TEST(test_whole_manifest_fits);
  RUN_TEST(test_errors);
  RUN_TEST(test_settings);
  RUN_TEST(test_speeds);
  RUN_TEST(test_drive_by_hand_after_a_program);
  RUN_TEST(test_speeds_end_a_program);
  RUN_TEST(test_level);
  RUN_TEST(test_program);
  RUN_TEST(test_remote_in_the_manifest);
  RUN_TEST(test_editors_hear_about_buttons);
  RUN_TEST(test_button_starts_a_rule);
  RUN_TEST(test_red_button_stops_and_starts_its_rule);
  RUN_TEST(test_green_button_ends_the_program);
  RUN_TEST(test_wait_until_a_button);
  RUN_TEST(test_forgotten_remote_ends_the_program);
  RUN_TEST(test_recorded_program);
  RUN_TEST(test_program_repeats_until_stop);
  RUN_TEST(test_program_errors);
  RUN_TEST(test_program_survives_lost_hub);
  RUN_TEST(test_stored_programs);
  RUN_TEST(test_programs_at_the_display);
  RUN_TEST(test_preview);
  RUN_TEST(test_leaving_stops_the_train);
  RUN_TEST(test_lost_message_stops_everything);
  RUN_TEST(test_leaving_keeps_other_motor);
  RUN_TEST(test_only_the_motor_under_test);
  RUN_TEST(test_busy);
  RUN_TEST(test_lost_hub);
  RUN_TEST(test_long_name_and_other_symbol);
  RUN_TEST(test_no_devices);
  RUN_TEST(test_scene_step);
  RUN_TEST(test_self_test);
  RUN_TEST(test_train_with_a_speaker);
  RUN_TEST(test_sound_without_a_speaker);
  RUN_TEST(test_program_with_a_sound);
  RUN_TEST(test_leds);
  RUN_TEST(test_leds_in_a_program);
  return UNITY_END();
}
