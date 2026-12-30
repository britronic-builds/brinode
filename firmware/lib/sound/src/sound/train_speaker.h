// The speaker as a device: plays the noise of the train that is on its way, and effects.
//
// It listens to the motors in the registry, whoever drives them. Calculates the sound in the app
// loop, one block ahead. App loop only.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/locomotive.h"
#include "core/volume.h"
#include "devices/device_registry.h"
#include "engine/scene.h"
#include "sound/audio_output.h"
#include "sound/driving_sound.h"
#include "sound/effect_sound.h"
#include "storage/key_value_store.h"

namespace lpu {

class TrainSpeaker : public Device,
                     public VolumeControl,
                     public SceneListener,
                     private SoundCapability {
 public:
  static constexpr char kId[] = "speaker";
  // The app loop may pause for one block, see the PAUSE lines of the log for how long it does.
  static constexpr size_t kBlock = synth::kSampleRate * 80 / 1000;
  static constexpr uint32_t kPowerOffMs = 1000;  // after the last sound

  TrainSpeaker(DeviceRegistry& registry, KeyValueStore& store, AudioOutput& output);

  // Reads the volume, takes the memory for the output and puts the speaker into the registry.
  // Without memory there is no speaker, and nobody is offered sounds.
  bool begin();

  // Quiet at once while something else needs the device to itself (update, self-test).
  void setEnabled(bool enabled);

  // Blocks that came too late, so that the noise had a gap.
  uint32_t gaps() const { return gaps_; }

  // Longest time that the calculation held up the app loop, since the last reset. It has to stay
  // far below the length of a block.
  uint32_t longestUpdateMs() const { return longestUpdateMs_; }
  void resetLongestUpdate() { longestUpdateMs_ = 0; }

  // VolumeControl. Plays the bell to try it.
  int volume() const override { return volume_; }
  void setVolume(int volume) override;

  // Without it every train has a diesel engine. `choice` must stay valid.
  void attachLocomotives(const LocomotiveChoice& choice) { locomotives_ = &choice; }

  // SceneListener: a chime while people wait, then the whistle; crates only once they move.
  void onScene(Scene scene, SceneMoment moment) override;

  // For a self-test, also while not enabled: the horn, and the noise at a speed without a train.
  static constexpr int kNotSimulated = -1;
  bool ready() const { return ready_; }
  void playTest() { startEffect(Effect::Horn); }
  void simulate(int percent);
  bool effectPlaying() const;

  // Device
  void update(uint32_t nowMs) override;

 private:
  enum : int { kDriving, kEffects };
  static constexpr int kBuffers = 3;  // one plays, one waits, one is filled

  // SoundCapability
  bool play(const char* name, const Device* train) override;
  void stop() override;

  void startEffect(Effect effect);
  void silence();
  void followTrains();
  bool feedDriving();
  bool feedEffect();
  int16_t* nextBuffer(int channel);

  DeviceRegistry& registry_;
  KeyValueStore& store_;
  AudioOutput& output_;
  bool ready_ = false;
  bool enabled_ = true;
  bool powered_ = false;
  bool wasDriving_ = false;
  int volume_ = kLoudest;
  const LocomotiveChoice* locomotives_ = nullptr;
  int simulated_ = kNotSimulated;
  uint32_t lastSoundMs_ = 0;
  uint32_t gaps_ = 0;
  uint32_t longestUpdateMs_ = 0;
  DrivingSound driving_;
  EffectSound effect_;
  uint8_t next_[AudioOutput::kChannels] = {};
  int16_t buffers_[AudioOutput::kChannels][kBuffers][kBlock] = {};
};

}  // namespace lpu
