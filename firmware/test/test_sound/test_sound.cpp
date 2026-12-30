// Sounds and the speaker device, with an output that plays in simulated time.
//
// Set LPU_SOUND_DIR to an existing directory to write everything as WAV files to listen to.
#include <unity.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../test_devices/fake_device.h"
#include "../test_storage/memory_store.h"
#include "core/log.h"
#include "sound/driving_sound.h"
#include "sound/effect_sound.h"
#include "sound/train_speaker.h"
#include "sound_test/sound_self_test.h"

using namespace lpu;

namespace {

using Samples = std::vector<int16_t>;

int peakOf(const Samples& samples, size_t from, size_t to) {
  int peak = 0;
  for (size_t i = from; i < to && i < samples.size(); ++i) peak = std::max(peak, abs(samples[i]));
  return peak;
}

void writeWav(const char* name, const Samples& samples) {
  const char* directory = getenv("LPU_SOUND_DIR");
  if (!directory) return;
  FILE* file = fopen((std::string(directory) + "/" + name + ".wav").c_str(), "wb");
  if (!file) return;
  const auto put = [file](uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) fputc(static_cast<int>(value >> (8 * i) & 0xFF), file);
  };
  const uint32_t size = static_cast<uint32_t>(samples.size() * 2);
  fputs("RIFF", file);
  put(36 + size, 4);
  fputs("WAVEfmt ", file);
  put(16, 4);
  put(1, 2);
  put(1, 2);
  put(synth::kSampleRate, 4);
  put(synth::kSampleRate * 2, 4);
  put(2, 2);
  put(16, 2);
  fputs("data", file);
  put(size, 4);
  for (const int16_t sample : samples) put(static_cast<uint16_t>(sample), 2);
  fclose(file);
}

// Takes blocks in real time, like the one of M5Unified.
class FakeOutput : public AudioOutput {
 public:
  struct Block {
    const int16_t* samples;
    size_t count;
    Samples copy;
  };
  bool begin() override { return works; }
  void setPower(bool on) override { power = on; }
  void setLevel(uint8_t value) override { level = value; }
  bool hasRoom(int channel) const override { return waiting[channel].size() < 2; }
  bool playing(int channel) const override { return !waiting[channel].empty(); }
  void queue(int channel, const int16_t* samples, size_t count) override {
    TEST_ASSERT_TRUE(hasRoom(channel));
    TEST_ASSERT_TRUE(power);
    waiting[channel].push_back({samples, count, Samples(samples, samples + count)});
  }
  void cut(int channel) override { waiting[channel].clear(); }

  void advance(uint32_t ms) {
    for (size_t channel = 0; channel < kChannels; ++channel) {
      auto& blocks = waiting[channel];
      size_t left = ms * synth::kSampleRate / 1000;
      for (; left > 0; --left) {
        int16_t sample = 0;
        if (!blocks.empty()) {
          Block& block = blocks.front();
          // Nobody may touch a block before it was played.
          TEST_ASSERT_EQUAL_INT16(block.copy[position[channel]], block.samples[position[channel]]);
          sample = block.samples[position[channel]++];
          if (position[channel] == block.count) blocks.erase(blocks.begin());
        }
        if (blocks.empty() || position[channel] == blocks.front().count) position[channel] = 0;
        heard[channel].push_back(sample);
      }
    }
  }

  bool works = true;
  bool power = true;
  int level = -1;
  std::vector<Block> waiting[kChannels];
  size_t position[kChannels] = {};
  Samples heard[kChannels];
};

struct Setup {
  MemoryStore store;
  DeviceRegistry registry;
  FakeOutput output;
  FakeDevice train{"train", FakeDevice::kMotor};
  TrainSpeaker speaker{registry, store, output};
  uint32_t nowMs = 1000;

  Setup() {
    TEST_ASSERT_TRUE(registry.add(train));
    TEST_ASSERT_TRUE(speaker.begin());
  }
  void run(uint32_t durationMs, uint32_t stepMs = 10) {
    for (uint32_t elapsed = 0; elapsed < durationMs; elapsed += stepMs) {
      nowMs += stepMs;
      registry.update(nowMs);
      output.advance(stepMs);
    }
  }
  SoundCapability& sound() {
    return *registry.findOnly(CapabilityType::Sound)->as<SoundCapability>();
  }
  bool quiet() { return !output.playing(0) && !output.playing(1); }
};

void test_every_effect_is_heard_and_ends() {
  for (int i = 0; i < kEffectCount; ++i) {
    const Effect effect = static_cast<Effect>(i);
    TEST_ASSERT_EQUAL_INT(i, findEffect(effectName(effect)));
    EffectSound sound;
    TEST_ASSERT_FALSE(sound.playing());
    sound.start(effect);
    Samples samples(effectDurationMs(effect) * synth::kSampleRate / 1000 + 1000);
    sound.render(samples.data(), samples.size());
    TEST_ASSERT_FALSE(sound.playing());
    TEST_ASSERT_GREATER_THAN_INT(8000, peakOf(samples, 0, samples.size()));
    TEST_ASSERT_LESS_THAN_INT(32768, peakOf(samples, 0, samples.size()));
    // No click at the end, and nothing after it.
    TEST_ASSERT_LESS_THAN_INT(600, peakOf(samples, samples.size() - 1010, samples.size() - 1000));
    TEST_ASSERT_EQUAL_INT(0, peakOf(samples, samples.size() - 1000, samples.size()));
    writeWav(effectName(effect), samples);
  }
  TEST_ASSERT_EQUAL_INT(-1, findEffect("moo"));
  TEST_ASSERT_EQUAL_INT(-1, findEffect(nullptr));
}

void checkDriving(Locomotive locomotive, const char* name) {
  DrivingSound sound;
  sound.setLocomotive(locomotive);
  TEST_ASSERT_TRUE(sound.silent());
  Samples all;
  const auto listen = [&](float seconds) {
    Samples part(static_cast<size_t>(seconds * synth::kSampleRate));
    sound.render(part.data(), part.size());
    all.insert(all.end(), part.begin(), part.end());
    return peakOf(part, 0, part.size());
  };
  TEST_ASSERT_EQUAL_INT(0, listen(0.5f));
  sound.setSpeed(-60);  // backwards sounds the same
  TEST_ASSERT_GREATER_THAN_INT(3000, listen(3.0f));
  sound.setSpeed(100);
  TEST_ASSERT_GREATER_THAN_INT(3000, listen(3.0f));
  sound.setSpeed(0);
  TEST_ASSERT_GREATER_THAN_INT(3000, listen(2.0f));
  TEST_ASSERT_FALSE(sound.silent());  // the engine still idles
  listen(DrivingSound::kIdleSeconds + 1.0f);
  TEST_ASSERT_TRUE(sound.silent());
  TEST_ASSERT_LESS_THAN_INT(300, abs(all.back()));
  writeWav(name, all);
}

void test_driving_noise_starts_brakes_and_ends() {
  checkDriving(Locomotive::Diesel, "driving-diesel");
  checkDriving(Locomotive::Steam, "driving-steam");
}

void test_speaker_follows_the_motor() {
  Setup s;
  s.run(200);
  TEST_ASSERT_FALSE(s.output.power);  // saves the battery
  s.train.motor.value = 60;
  s.run(3000);
  TEST_ASSERT_TRUE(s.output.power);
  TEST_ASSERT_GREATER_THAN_INT(3000, peakOf(s.output.heard[0], 0, s.output.heard[0].size()));
  s.train.motor.value = 0;
  s.run(9000);
  TEST_ASSERT_TRUE(s.quiet());
  TEST_ASSERT_FALSE(s.output.power);
  TEST_ASSERT_EQUAL_UINT32(0, s.speaker.gaps());
}

void test_lost_train_is_not_heard() {
  Setup s;
  s.train.motor.value = 60;
  s.train.isConnected = false;
  s.run(500);
  TEST_ASSERT_TRUE(s.quiet());
}

void test_pause_of_the_app_loop() {
  Setup s;
  s.train.motor.value = 60;
  s.run(1000);
  s.run(1200, 60);  // redrawing the whole screen takes so long
  TEST_ASSERT_EQUAL_UINT32(0, s.speaker.gaps());
  s.run(400, 200);
  TEST_ASSERT_GREATER_THAN_UINT32(0, s.speaker.gaps());
}

void test_effect_beside_the_driving_noise() {
  Setup s;
  s.train.motor.value = 60;
  s.run(500);
  TEST_ASSERT_TRUE(s.sound().play("horn"));
  s.registry.update(s.nowMs);
  TEST_ASSERT_TRUE(s.output.playing(1));  // without waiting for the noise
  TEST_ASSERT_TRUE(s.output.playing(0));
  s.run(1400);
  TEST_ASSERT_FALSE(s.output.playing(1));
  TEST_ASSERT_TRUE(s.output.playing(0));
  TEST_ASSERT_FALSE(s.sound().play("moo"));
}

void test_a_new_effect_replaces_the_old_one() {
  Setup s;
  s.sound().play("bell");
  s.run(300);
  s.sound().play("horn");
  s.run(1300);
  TEST_ASSERT_TRUE(s.quiet());  // the bell would still ring
}

void test_emergency_stop_ends_the_horn_but_brakes() {
  Setup s;
  s.train.motor.value = 80;
  s.run(3000);
  s.sound().play("horn");
  s.run(100);
  s.registry.stopAll();
  TEST_ASSERT_FALSE(s.output.playing(1));
  s.run(200);
  TEST_ASSERT_TRUE(s.output.playing(0));  // squealing wheels
}

void test_scenes_are_heard() {
  Setup s;
  SceneStage stage;
  stage.setListener(s.speaker);
  for (const Scene scene : {Scene::Board, Scene::Alight, Scene::Load, Scene::Unload}) {
    const bool people = scene == Scene::Board || scene == Scene::Alight;
    stage.show(scene);
    s.run(100);
    TEST_ASSERT_EQUAL(people, s.output.playing(1));
    s.run(2000);
    TEST_ASSERT_TRUE(s.quiet());  // while waiting for the child
    stage.tap();
    s.run(100);
    TEST_ASSERT_TRUE(s.output.playing(1));
    // Over before the animation is, otherwise the end would be cut off.
    s.run(SceneStage::kAnimationMs - 100);
    TEST_ASSERT_TRUE(s.quiet());
    stage.close();
  }
  stage.show(Scene::Board);
  s.run(100);
  stage.close();
  TEST_ASSERT_TRUE(s.quiet());
  s.speaker.setEnabled(false);
  stage.show(Scene::Board);
  s.run(100);
  TEST_ASSERT_TRUE(s.quiet());
}

void test_quiet_at_once_during_update_and_self_test() {
  Setup s;
  s.train.motor.value = 80;
  s.sound().play("horn");
  s.run(300);
  s.speaker.setEnabled(false);
  TEST_ASSERT_TRUE(s.quiet());
  TEST_ASSERT_FALSE(s.output.power);
  s.sound().play("horn");
  s.run(300);
  TEST_ASSERT_TRUE(s.quiet());
  s.speaker.setEnabled(true);
  s.run(300);
  TEST_ASSERT_TRUE(s.output.playing(0));
}

void test_volume_is_stored_and_tried() {
  Setup s;
  TEST_ASSERT_EQUAL_INT(VolumeControl::kLoudest, s.speaker.volume());
  const int loud = s.output.level;
  s.speaker.setVolume(1);
  TEST_ASSERT_LESS_THAN_INT(loud, s.output.level);
  s.run(200);
  TEST_ASSERT_TRUE(s.output.playing(1));
  s.speaker.setVolume(0);
  TEST_ASSERT_TRUE(s.quiet());
  TEST_ASSERT_TRUE(s.sound().play("horn"));  // no error, just nothing to hear
  s.train.motor.value = 80;
  s.run(500);
  TEST_ASSERT_TRUE(s.quiet());
  s.speaker.setVolume(7);
  TEST_ASSERT_EQUAL_INT(0, s.speaker.volume());

  DeviceRegistry registry;
  FakeOutput output;
  TrainSpeaker restarted(registry, s.store, output);
  TEST_ASSERT_TRUE(restarted.begin());
  TEST_ASSERT_EQUAL_INT(0, restarted.volume());
}

class Choice : public LocomotiveChoice {
 public:
  Locomotive locomotiveOf(const char* device) const override {
    return steam == device ? Locomotive::Steam : Locomotive::Diesel;
  }
  std::string steam;
};

void test_every_train_has_its_own_horn() {
  Setup s;
  Choice choice;
  FakeDevice other{"other", FakeDevice::kMotor};
  TEST_ASSERT_TRUE(s.registry.add(other));
  const auto horn = [&s](const Device* train) {
    s.output.heard[1].clear();
    TEST_ASSERT_TRUE(s.sound().play("horn", train));
    s.run(1400);
    TEST_ASSERT_TRUE(s.quiet());
    return s.output.heard[1];
  };
  const Samples diesel = horn(nullptr);
  choice.steam = "other";
  TEST_ASSERT_TRUE(horn(&other) == diesel);  // nobody has chosen anything
  s.speaker.attachLocomotives(choice);
  TEST_ASSERT_TRUE(horn(&s.train) == diesel);
  TEST_ASSERT_TRUE(horn(&other) != diesel);
}

// What is heard is compared with a device that has only the train in question.
void test_noise_of_the_fastest_train() {
  const auto ride = [](int first, int second, const char* steam, int secondBefore = 0) {
    Setup s;
    Choice choice;
    choice.steam = steam;
    s.speaker.attachLocomotives(choice);
    FakeDevice other{"other", FakeDevice::kMotor};
    TEST_ASSERT_TRUE(s.registry.add(other));
    if (secondBefore) {
      other.motor.value = secondBefore;
      s.run(1000);
    }
    s.train.motor.value = first;
    other.motor.value = second;
    s.run(2000);
    s.train.motor.value = other.motor.value = 0;
    s.run(1000);  // the engine idles as the train that has just stopped
    return s.output.heard[0];
  };
  const Samples diesel = ride(60, 0, "");
  const Samples steam = ride(60, 0, "train");
  TEST_ASSERT_TRUE(diesel != steam);
  TEST_ASSERT_TRUE(ride(0, 60, "other") == steam);
  TEST_ASSERT_TRUE(ride(60, 40, "other") == diesel);
  TEST_ASSERT_TRUE(ride(60, 40, "train") == steam);
  // Equally fast: the engine that is heard already goes on.
  TEST_ASSERT_TRUE(ride(60, 60, "other", 60) == ride(0, 60, "other", 60));
}

void test_one_engine_fades_into_the_other() {
  DrivingSound kept;
  kept.setSpeed(60);
  Samples part(3 * synth::kSampleRate);
  kept.render(part.data(), part.size());
  DrivingSound changed = kept;
  changed.setLocomotive(Locomotive::Steam);
  Samples other = part;
  kept.render(part.data(), part.size());
  changed.render(other.data(), other.size());
  // Without a hole in between.
  for (size_t at = 0; at < 8000; at += 1600) {
    TEST_ASSERT_GREATER_THAN_INT(2000, peakOf(other, at, at + 1600));
  }
  TEST_ASSERT_TRUE(part != other);
  changed.silence();
  TEST_ASSERT_TRUE(changed.locomotive() == Locomotive::Steam);
}

void test_without_memory_there_is_no_speaker() {
  MemoryStore store;
  DeviceRegistry registry;
  FakeOutput output;
  output.works = false;
  TrainSpeaker speaker(registry, store, output);
  TEST_ASSERT_FALSE(speaker.begin());
  TEST_ASSERT_NULL(registry.findOnly(CapabilityType::Sound));
}

class NoPrompt : public selftest::Prompt {
 public:
  bool hasTouch() const override { return true; }
  void showTarget(const selftest::Rect&) override {}
  void showQuestion(selftest::Question) override {}
  void showInstruction(selftest::Instruction, int) override {}
  void clear() override {}
  bool takeTouch(selftest::Point&) override { return false; }
  selftest::Answer takeAnswer() override { return selftest::Answer::None; }
};

selftest::Status runStep(Setup& s, selftest::Step& step, uint32_t loopMs) {
  NoPrompt prompt;
  selftest::Status status = step.begin(prompt, s.nowMs);
  for (int i = 0; i < 2000 && status == selftest::Status::Running; ++i) {
    s.run(loopMs, loopMs);
    status = step.poll(prompt, s.nowMs);
  }
  step.end();
  return status;
}

// Every look at it takes time, as if the calculation did. The speaker looks a few times per update.
uint32_t slowClock() {
  static uint32_t ms = 0;
  return ms += 5;
}
uint32_t slowerClock() {
  static uint32_t ms = 0;
  return ms += 41;
}

void test_self_test_judges_the_time_to_calculate() {
  Setup s;
  DriveNoiseStep drive(s.speaker);
  LogRecord storage[1];
  Logger::instance().begin(storage, 1, slowClock);
  const bool fast = runStep(s, drive, 10) == selftest::Status::Pass;
  Logger::instance().begin(storage, 1, slowerClock);
  const bool slow = runStep(s, drive, 10) == selftest::Status::Pass;
  Logger::instance().begin(nullptr, 0, nullptr);
  TEST_ASSERT_TRUE(fast);
  TEST_ASSERT_FALSE(slow);
}

void test_self_test_judges_the_output() {
  Setup s;
  s.speaker.setEnabled(false);  // as the application does during a self-test
  HornStep horn(s.speaker);
  DriveNoiseStep drive(s.speaker);
  TEST_ASSERT_TRUE(runStep(s, horn, 10) == selftest::Status::Pass);
  TEST_ASSERT_TRUE(runStep(s, drive, 10) == selftest::Status::Pass);
  TEST_ASSERT_TRUE(s.quiet());
  TEST_ASSERT_TRUE(runStep(s, drive, 200) == selftest::Status::Fail);  // gaps
  s.speaker.setVolume(0);
  TEST_ASSERT_TRUE(runStep(s, horn, 10) == selftest::Status::Fail);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_every_effect_is_heard_and_ends);
  RUN_TEST(test_driving_noise_starts_brakes_and_ends);
  RUN_TEST(test_speaker_follows_the_motor);
  RUN_TEST(test_lost_train_is_not_heard);
  RUN_TEST(test_pause_of_the_app_loop);
  RUN_TEST(test_effect_beside_the_driving_noise);
  RUN_TEST(test_a_new_effect_replaces_the_old_one);
  RUN_TEST(test_emergency_stop_ends_the_horn_but_brakes);
  RUN_TEST(test_scenes_are_heard);
  RUN_TEST(test_quiet_at_once_during_update_and_self_test);
  RUN_TEST(test_volume_is_stored_and_tried);
  RUN_TEST(test_every_train_has_its_own_horn);
  RUN_TEST(test_noise_of_the_fastest_train);
  RUN_TEST(test_one_engine_fades_into_the_other);
  RUN_TEST(test_without_memory_there_is_no_speaker);
  RUN_TEST(test_self_test_judges_the_time_to_calculate);
  RUN_TEST(test_self_test_judges_the_output);
  return UNITY_END();
}
