#include "hal/board.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <esp_heap_caps.h>

#include <new>

#include "core/log.h"
#include "hal/lvgl_port.h"

namespace lpu {
namespace hal {

namespace {

constexpr size_t kLogRecordsPsram = 256;
constexpr size_t kLogRecordsInternal = 32;
// Default of the core: 4096. Network packets are about 1.5 kB and come from malloc(), so with the
// default a browser that loads the page fills the internal RAM (docs/decisions.md E41).
constexpr size_t kLargestInternalMalloc = 512;

class SerialSink : public LogSink {
 public:
  void write(const LogRecord& record) override {
    char line[kLogLineSize + 2];
    size_t length = formatLogLine(record, line, kLogLineSize);
    line[length++] = '\r';
    line[length++] = '\n';
    Serial.write(reinterpret_cast<const uint8_t*>(line), length);
  }
};

SerialSink serialSink;

constexpr uint8_t kDimBrightness = 32;  // of 255, still readable
uint8_t fullBrightness = 128;

bool hasAxp192() { return M5.Power.getType() == m5::Power_Class::pmic_axp192; }

PowerReading::Source powerSource() {
  using Source = PowerReading::Source;
#if defined(LPU_BOARD_CORE2)
  // The USB socket is at the input "ACIN" of this chip. Its input "VBUS" is the 5 V line of the
  // ports: it carries the output of our own converter while that is on, and otherwise what a
  // module feeds in.
  if (hasAxp192()) {
    auto& chip = M5.Power.Axp192;
    const bool fedByModule = chip.isVBUS() && !chip.getEXTEN();
    return chip.isACIN() || fedByModule ? Source::External : Source::Battery;
  }
#endif
#if defined(LPU_BOARD_CORE2) || defined(LPU_BOARD_CORES3)
  if (M5.Power.getType() == m5::Power_Class::pmic_axp2101) {
    return M5.Power.Axp2101.isVBUS() ? Source::External : Source::Battery;
  }
#endif
  return Source::Unknown;
}

uint32_t uptimeMs() { return millis(); }

void beginLogger() {
  size_t capacity = kLogRecordsPsram;
  void* storage = heap_caps_malloc(capacity * sizeof(LogRecord), MALLOC_CAP_SPIRAM);
  if (!storage) {
    capacity = kLogRecordsInternal;
    storage = heap_caps_malloc(capacity * sizeof(LogRecord), MALLOC_CAP_INTERNAL);
    if (!storage) capacity = 0;
  }
  Logger::instance().begin(static_cast<LogRecord*>(storage), capacity, uptimeMs);
  Logger::instance().addSink(serialSink);
}

}  // namespace

void beginLog() {
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);  // never wait for a USB host that is not listening
#else
  Serial.setTxBufferSize(2048);
#endif
  Serial.begin(115200);
  beginLogger();
}

void beginBoard() {
  auto config = M5.config();
  config.serial_baudrate = 0;  // the port is ours, see above
  config.internal_mic = false;
  config.internal_imu = false;
  M5.begin(config);
#if CONFIG_SPIRAM_USE_MALLOC
  // Falls back to internal RAM by itself. Whoever needs internal RAM (DMA, stacks) asks for it.
  if (psramFound()) heap_caps_malloc_extmem_enable(kLargestInternalMalloc);
#endif
  // The default rotation is upright. On these boards that is landscape already
  // (rotation 0 of a 320 x 240 panel); this only corrects a portrait default.
  if (M5.Display.width() < M5.Display.height()) {
    M5.Display.setRotation(M5.Display.getRotation() ^ 1);
  }
  fullBrightness = M5.Display.getBrightness();
  setPortSupply(false);
}

void updateBoard() {
  M5.update();
  if (M5.Touch.isEnabled()) pollTouch();
}

const char* boardName() {
  switch (M5.getBoard()) {
    case m5::board_t::board_M5Stack:
      return "Core Basic";
    case m5::board_t::board_M5StackCore2:
      return "Core2";
    case m5::board_t::board_M5StackCoreS3:
      return "CoreS3";
    case m5::board_t::board_M5StackCoreS3SE:
      return "CoreS3 SE";
    default:
      return "Unknown";
  }
}

bool boardMatchesBuild() {
  const auto board = M5.getBoard();
#if defined(LPU_BOARD_CORE2)
  return board == m5::board_t::board_M5StackCore2;
#elif defined(LPU_BOARD_CORES3)
  return board == m5::board_t::board_M5StackCoreS3 || board == m5::board_t::board_M5StackCoreS3SE;
#elif defined(LPU_BOARD_CORE_BASIC)
  return board == m5::board_t::board_M5Stack;
#else
#error "Set one of the LPU_BOARD_ flags in platformio.ini"
#endif
}

bool hasTouch() { return M5.Touch.isEnabled(); }

const char* powerChipName() {
  switch (M5.Power.getType()) {
    case m5::Power_Class::pmic_axp192:
      return "AXP192";
    case m5::Power_Class::pmic_axp2101:
      return "AXP2101";
    case m5::Power_Class::pmic_ip5306:
      return "IP5306";
    default:
      return "unknown";
  }
}

int batteryLevel() {
  const int level = M5.Power.getBatteryLevel();
  return level >= 0 && level <= 100 ? level : -1;
}

int batteryMillivolts() { return M5.Power.getBatteryVoltage(); }

bool batteryCharging() { return M5.Power.isCharging(); }

int batteryMilliamperes() { return M5.Power.getBatteryCurrent(); }

PowerReading readPower() {
  PowerReading reading;
  reading.source = powerSource();
  reading.millivolts = batteryMillivolts();
  reading.level = batteryLevel();
  reading.milliamperes = batteryMilliamperes();
  return reading;
}

int usbMillivolts() {
#if defined(LPU_BOARD_CORE2)
  if (hasAxp192()) return static_cast<int>(M5.Power.Axp192.getACINVoltage() * 1000);
#endif
  return M5.Power.getVBUSVoltage();
}

// Not on boards with AXP2101: there the supply of the board may dip while this is switched.
bool setPortSupply(bool on) { return hasAxp192() && M5.Power.setExtOutput(on); }

void setDisplayState(DisplayState state) {
  switch (state) {
    case DisplayState::Bright:
      M5.Display.setBrightness(fullBrightness);
      break;
    case DisplayState::Dim:
      M5.Display.setBrightness(kDimBrightness);
      break;
    case DisplayState::Off:
      M5.Display.setBrightness(0);  // switches the backlight off
      break;
  }
}

bool powerButtonHeld() { return M5.BtnPWR.wasHold(); }

void powerOff() {
  Serial.flush();
  M5.Display.sleep();
  M5.Display.waitDisplay();
  // Not M5.Power.powerOff(): for boards without power chip it contains the sleep modes of the
  // ESP32, whose code takes almost 2 kB of the scarce instruction RAM.
#if defined(LPU_BOARD_CORE2)
  if (hasAxp192()) M5.Power.Axp192.powerOff();
#endif
#if !defined(LPU_BOARD_CORE_BASIC)
  if (M5.Power.getType() == m5::Power_Class::pmic_axp2101) M5.Power.Axp2101.powerOff();
#endif
  vTaskDelay(pdMS_TO_TICKS(3000));
  ESP.restart();  // still here: better than a dark device that does nothing
}

}  // namespace hal
}  // namespace lpu
