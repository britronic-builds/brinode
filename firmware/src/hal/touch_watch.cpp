#include "hal/touch_watch.h"

#include <Arduino.h>
#include <M5Unified.h>

#include <atomic>

namespace lpu {
namespace hal {

namespace {

using selftest::Contact;
using selftest::ContactFilter;

constexpr uint32_t kSampleMs = 2;
constexpr UBaseType_t kQueueLength = 8;
constexpr uint32_t kStackBytes = 2048;
constexpr UBaseType_t kPriority = 10;  // short, but on time: above web server and app loop

class TouchWatch : public selftest::ContactSource {
 public:
  bool start() override {
    if (task_) return true;
    if (!queue_) queue_ = xQueueCreate(kQueueLength, sizeof(Contact));
    if (!queue_) return false;
    xQueueReset(queue_);
    filter_.reset();
    polls_.reset();
    pollMs_ = millis();
    longestGapMs_ = 0;
    const auto* panel = M5.Display.touch();
    pin_ = panel ? panel->config().pin_int : -1;
    active_ = true;
    if (pin_ < 0) return true;
    running_ = true;
    if (xTaskCreatePinnedToCore(run, "touchwatch", kStackBytes, this, kPriority, &task_, 0) ==
        pdPASS) {
      return true;
    }
    task_ = nullptr;
    active_ = running_ = false;
    return false;
  }

  void stop() override {
    active_ = false;
    running_ = false;
    // The task ends itself within a sample; the next start() must not meet it.
    while (task_ && !ended_) vTaskDelay(1);
    ended_ = false;
    task_ = nullptr;
  }

  bool take(Contact& contact) override {
    if (!queue_ || xQueueReceive(queue_, &contact, 0) != pdTRUE) return false;
    contact.polled = pin_ < 0 || polls_.saw(contact);
    return true;
  }

  const char* name() const override { return pin_ >= 0 ? "signal" : "loop"; }

  uint32_t longestPollGapMs() const override { return longestGapMs_; }

  void onPoll(bool touched) {
    if (!active_) return;
    const uint32_t now = millis();
    if (now - pollMs_ > longestGapMs_) longestGapMs_ = now - pollMs_;
    pollMs_ = now;
    polls_.onPoll(touched, now);
    if (pin_ < 0) sample(touched, now);
  }

 private:
  void sample(bool down, uint32_t nowMs) {
    Contact contact;
    if (filter_.sample(down, nowMs, contact)) xQueueSend(queue_, &contact, 0);
  }

  static void run(void* argument) {
    auto* self = static_cast<TouchWatch*>(argument);
    TickType_t wake = xTaskGetTickCount();
    while (self->running_) {
      // Low as long as a finger is on the panel (polling mode, set by M5GFX).
      self->sample(digitalRead(self->pin_) == LOW, millis());
      vTaskDelayUntil(&wake, pdMS_TO_TICKS(kSampleMs));
    }
    self->ended_ = true;
    vTaskDelete(nullptr);
  }

  QueueHandle_t queue_ = nullptr;
  TaskHandle_t task_ = nullptr;
  std::atomic<bool> running_{false};
  std::atomic<bool> ended_{false};
  bool active_ = false;
  int pin_ = -1;
  selftest::PollHistory polls_;
  uint32_t pollMs_ = 0;
  uint32_t longestGapMs_ = 0;
  ContactFilter filter_;
};

TouchWatch watch;

}  // namespace

selftest::ContactSource& touchWatch() { return watch; }

void touchWatchOnPoll(bool touched) { watch.onPoll(touched); }

}  // namespace hal
}  // namespace lpu
