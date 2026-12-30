#include "sound/train_speaker.h"

#include <cstring>

#include "core/log.h"
#include "core/slow_call.h"

namespace lpu {

namespace {

constexpr char kTag[] = "sound";
constexpr char kVolumeKey[] = "volume";
// Of the output, by ear on a PC; not yet compared on the device.
constexpr uint8_t kLevels[VolumeControl::kLoudest + 1] = {0, 90, 180};

}  // namespace

TrainSpeaker::TrainSpeaker(DeviceRegistry& registry, KeyValueStore& store, AudioOutput& output)
    : Device(kId, "speaker", "sound"), registry_(registry), store_(store), output_(output) {
  addCapability(static_cast<SoundCapability&>(*this));
}

bool TrainSpeaker::begin() {
  char stored[4] = "";
  if (store_.getString(kVolumeKey, stored, sizeof(stored)) && stored[0] >= '0' &&
      stored[0] <= '0' + kLoudest) {
    volume_ = stored[0] - '0';
  }
  ready_ = output_.begin();
  if (!ready_) {
    LOG_E(kTag, "no memory for the speaker");
    return false;
  }
  output_.setPower(false);
  output_.setLevel(kLevels[volume_]);
  return registry_.add(*this);
}

void TrainSpeaker::setEnabled(bool enabled) {
  if (enabled == enabled_) return;
  enabled_ = enabled;
  if (!enabled) silence();
}

void TrainSpeaker::setVolume(int volume) {
  if (volume < 0 || volume > kLoudest) return;
  if (volume != volume_) {
    volume_ = volume;
    const char text[] = {static_cast<char>('0' + volume), '\0'};
    if (!store_.putString(kVolumeKey, text)) LOG_W(kTag, "volume not stored");
    if (ready_) output_.setLevel(kLevels[volume]);
  }
  if (volume == 0) {
    silence();
  } else if (enabled_) {
    startEffect(Effect::Bell);
  }
}

void TrainSpeaker::onScene(Scene scene, SceneMoment moment) {
  if (moment == SceneMoment::Closed) {
    stop();
    return;
  }
  if (!enabled_) return;
  const bool tapped = moment == SceneMoment::Tapped;
  switch (scene) {
    case Scene::Board:
    case Scene::Alight:
      startEffect(tapped ? Effect::Whistle : Effect::Chime);
      break;
    case Scene::Load:
      if (tapped) startEffect(Effect::Load);
      break;
    case Scene::Unload:
      if (tapped) startEffect(Effect::Unload);
      break;
    case Scene::None:
      break;
  }
}

void TrainSpeaker::simulate(int percent) {
  if (percent == kNotSimulated && simulated_ != kNotSimulated) silence();
  simulated_ = percent;
}

bool TrainSpeaker::play(const char* name, const Device* train) {
  int effect = findEffect(name);
  if (effect < 0) return false;
  if (effect == static_cast<int>(Effect::Horn) && train && locomotives_ &&
      locomotives_->locomotiveOf(train->id()) == Locomotive::Steam) {
    effect = static_cast<int>(Effect::SteamWhistle);
  }
  if (enabled_) startEffect(static_cast<Effect>(effect));
  return true;
}

void TrainSpeaker::stop() {
  if (!effectPlaying()) return;
  effect_.stop();
  output_.cut(kEffects);
}

bool TrainSpeaker::effectPlaying() const {
  return effect_.playing() || (ready_ && output_.playing(kEffects));
}

void TrainSpeaker::startEffect(Effect effect) {
  stop();
  if (ready_ && volume_ > 0) effect_.start(effect);
}

void TrainSpeaker::silence() {
  stop();
  driving_.silence();
  wasDriving_ = false;
  if (!ready_) return;
  output_.cut(kDriving);
  if (powered_) output_.setPower(false);
  powered_ = false;
}

// The fastest one is heard: there is one speaker for all. If several are equally fast, the engine
// that is heard already goes on.
void TrainSpeaker::followTrains() {
  int fastest = 0;
  Locomotive locomotive = driving_.locomotive();
  for (size_t i = 0; const Device* device = registry_.at(i); ++i) {
    const auto* motor = device->connected() ? device->as<MotorCapability>() : nullptr;
    if (!motor || motor->speed() == 0) continue;
    const int speed = motor->speed() < 0 ? -motor->speed() : motor->speed();
    if (speed < fastest) continue;
    const Locomotive own =
        locomotives_ ? locomotives_->locomotiveOf(device->id()) : Locomotive::Diesel;
    if (speed > fastest || own == driving_.locomotive()) locomotive = own;
    fastest = speed;
  }
  driving_.setLocomotive(locomotive);  // stays while the last train brakes
  driving_.setSpeed(fastest);
}

int16_t* TrainSpeaker::nextBuffer(int channel) {
  int16_t* buffer = buffers_[channel][next_[channel]];
  next_[channel] = static_cast<uint8_t>((next_[channel] + 1) % kBuffers);
  return buffer;
}

bool TrainSpeaker::feedDriving() {
  if (driving_.silent()) {
    wasDriving_ = false;
    return output_.playing(kDriving);
  }
  if (wasDriving_ && !output_.playing(kDriving)) ++gaps_;
  wasDriving_ = true;
  if (output_.hasRoom(kDriving)) {
    int16_t* buffer = nextBuffer(kDriving);
    SlowCall watch("driving sound");
    driving_.render(buffer, kBlock);
    output_.queue(kDriving, buffer, kBlock);
  }
  return true;
}

bool TrainSpeaker::feedEffect() {
  if (effect_.playing() && output_.hasRoom(kEffects)) {
    int16_t* buffer = nextBuffer(kEffects);
    SlowCall watch("sound effect");
    effect_.render(buffer, kBlock);
    output_.queue(kEffects, buffer, kBlock);
  }
  return effectPlaying();
}

void TrainSpeaker::update(uint32_t nowMs) {
  if (!ready_ || volume_ == 0) return;
  if (simulated_ != kNotSimulated) {
    driving_.setSpeed(simulated_);
  } else if (enabled_) {
    followTrains();
  }
  if (!powered_ && (!driving_.silent() || effect_.playing())) {
    powered_ = true;
    output_.setPower(true);
  }
  const uint32_t startMs = Logger::instance().now();
  const bool drives = feedDriving();
  const bool plays = feedEffect();
  const uint32_t took = Logger::instance().now() - startMs;
  if (took > longestUpdateMs_) longestUpdateMs_ = took;
  if (drives || plays) {
    lastSoundMs_ = nowMs;
  } else if (powered_ && nowMs - lastSoundMs_ >= kPowerOffMs) {
    powered_ = false;
    output_.setPower(false);
  }
}

}  // namespace lpu
