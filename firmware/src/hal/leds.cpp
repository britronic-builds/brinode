#include "hal/leds.h"

#include <M5Unified.h>
#include <driver/rmt_encoder.h>
#include <driver/rmt_tx.h>

#include "core/log.h"
#include "core/slow_call.h"

namespace lpu {
namespace hal {

#if defined(LPU_BOARD_CORE2)

namespace {

constexpr char kTag[] = "leds";
// Core2 for AWS, and M5GO Bottom2 for the other Core2: ten SK6812, data on GPIO 25. The board
// cannot tell whether they are there; without them the pin has no use in this firmware.
constexpr gpio_num_t kDataPin = GPIO_NUM_25;
constexpr uint32_t kTicksPerSecond = 10000000;  // 0.1 us
constexpr size_t kBytes = kLedCount * 3;

// M5.Led is not used: it sends in pieces of 64 bits, each of which an interrupt has to refill in
// time, or the lamps show wrong colors for a moment. Here the whole frame fits into the memory of
// the peripheral. The functions of the driver are part of the firmware anyway, through M5Unified.
constexpr size_t kSymbols = 256;
static_assert(kBytes * 8 < kSymbols, "the frame has to fit as a whole");

class RmtStrip : public LedStrip {
 public:
  bool begin() override {
    rmt_tx_channel_config_t channel = {};
    channel.gpio_num = kDataPin;
    channel.clk_src = RMT_CLK_SRC_DEFAULT;
    channel.resolution_hz = kTicksPerSecond;
    channel.mem_block_symbols = kSymbols;
    channel.trans_queue_depth = 1;
    rmt_bytes_encoder_config_t bits = {};
    bits.bit0 = symbol(3, 9);  // times as in M5Unified, LED_Strip_Class.hpp
    bits.bit1 = symbol(9, 3);
    bits.flags.msb_first = 1;
    const bool ready = rmt_new_tx_channel(&channel, &channel_) == ESP_OK &&
                       rmt_new_bytes_encoder(&bits, &encoder_) == ESP_OK &&
                       rmt_enable(channel_) == ESP_OK;
    if (!ready) LOG_E(kTag, "no output");
    return ready;
  }

  // Only the AXP192 (Core2 for AWS). On boards with AXP2101 switching can make the supply of the
  // whole device drop, so there it stays on.
  bool setPower(bool on) override {
    SlowCall watch("lamp supply");
    if (M5.Power.getType() != m5::Power_Class::pmic_axp192) return true;
    return M5.Power.setExtOutput(on);
  }

  bool write(const LedFrame& frame) override {
    // The next frame comes after 10 ms at the earliest, which is also the pause the lamps need.
    if (rmt_tx_wait_all_done(channel_, 0) != ESP_OK) return false;
    for (size_t i = 0; i < kLedCount; ++i) {
      bytes_[3 * i] = frame[i].green;
      bytes_[3 * i + 1] = frame[i].red;
      bytes_[3 * i + 2] = frame[i].blue;
    }
    const rmt_transmit_config_t once = {};
    return rmt_transmit(channel_, encoder_, bytes_, sizeof(bytes_), &once) == ESP_OK;
  }

 private:
  static rmt_symbol_word_t symbol(uint16_t high, uint16_t low) {
    rmt_symbol_word_t word = {};
    word.level0 = 1;
    word.duration0 = high;
    word.level1 = 0;
    word.duration1 = low;
    return word;
  }

  rmt_channel_handle_t channel_ = nullptr;
  rmt_encoder_handle_t encoder_ = nullptr;
  uint8_t bytes_[kBytes] = {};
};

}  // namespace

LedStrip* ledStrip() {
  static RmtStrip strip;  // in internal RAM, the peripheral reads from it
  return &strip;
}

#else

LedStrip* ledStrip() { return nullptr; }

#endif

}  // namespace hal
}  // namespace lpu
