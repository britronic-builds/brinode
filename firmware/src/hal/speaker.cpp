#include "hal/speaker.h"

#include <Arduino.h>
#include <M5Unified.h>

#include "core/slow_call.h"
#include "sound/synth.h"

namespace lpu {
namespace hal {

namespace {

constexpr char kTaskName[] = "spk_task";  // given by M5Unified

class M5Output : public AudioOutput {
 public:
  bool begin() override {
    auto config = M5.Speaker.config();
    // Internal RAM is scarce: 32 ms of sound in the DMA buffers instead of 43 ms at three times
    // the rate. About 1 to 2 kB for them and 2 kB for the stack of the task.
    config.sample_rate = synth::kSampleRate;
    config.dma_buf_len = 128;
    config.dma_buf_count = 4;
    // Beside the app loop, away from Wi-Fi and Bluetooth, whose tasks have a higher priority.
    config.task_pinned_core = 1;
    M5.Speaker.config(config);
    return M5.Speaker.begin();
  }

  // Only the amplifier. M5.Speaker.end() would give the memory back, and later there may be none.
  void setPower(bool on) override {
    SlowCall watch("amplifier switch");
#if defined(LPU_BOARD_CORE2)
    switch (M5.Power.getType()) {
      case m5::Power_Class::pmic_axp192:
        M5.Power.Axp192.setGPIO2(on);
        break;
      case m5::Power_Class::pmic_axp2101:
        M5.Power.Axp2101.setALDO3(on ? 3300 : 0);
        break;
      default:
        break;
    }
#else
    (void)on;
#endif
  }

  void setLevel(uint8_t level) override { M5.Speaker.setVolume(level); }

  bool hasRoom(int channel) const override {
    return M5.Speaker.isPlaying(static_cast<uint8_t>(channel)) < 2;
  }
  bool playing(int channel) const override {
    return M5.Speaker.isPlaying(static_cast<uint8_t>(channel)) > 0;
  }
  void queue(int channel, const int16_t* samples, size_t count) override {
    SlowCall watch("sound queue");
    // Does not wait, because the caller has asked hasRoom().
    M5.Speaker.playRaw(samples, count, synth::kSampleRate, false, 1, channel, false);
  }
  void cut(int channel) override {
    SlowCall watch("sound stop");
    M5.Speaker.stop(static_cast<uint8_t>(channel));
  }
};

M5Output output;

}  // namespace

AudioOutput* speaker() { return psramFound() && M5.Speaker.isEnabled() ? &output : nullptr; }

size_t speakerStackLeft() {
  const TaskHandle_t task = xTaskGetHandle(kTaskName);
  return task ? uxTaskGetStackHighWaterMark(task) : 0;
}

}  // namespace hal
}  // namespace lpu
