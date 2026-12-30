// Measures how reliably taps are recognized: every contact that the touch panel reports is
// compared with what the user interface made of it.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/loop_monitor.h"
#include "selftest/self_test.h"

namespace lpu {
namespace selftest {

// A finger on the panel, from the signal of the touch controller.
struct Contact {
  uint32_t beginMs = 0;
  uint32_t endMs = 0;
  uint16_t gaps = 0;   // short interruptions in between
  bool polled = true;  // the app loop saw it as well; set by the ContactSource
};

// Turns samples of the "finger is there" signal into contacts. Single samples are noise, and
// a short interruption is a flickering contact, not a second tap.
class ContactFilter {
 public:
  static constexpr uint32_t kMinContactMs = 4;
  static constexpr uint32_t kMaxGapMs = 40;

  void reset() { *this = ContactFilter(); }
  // True when a contact is over, i.e. kMaxGapMs after its end.
  bool sample(bool down, uint32_t nowMs, Contact& contact);

 private:
  enum class State : uint8_t { Up, MaybeDown, Down, MaybeUp };
  State state_ = State::Up;
  uint32_t changeMs_ = 0;
  Contact current_;
};

// When the app loop saw a finger, as stretches of time without a break: tells for every contact
// whether it was seen, not only for the last one.
class PollHistory {
 public:
  void reset() { *this = PollHistory(); }
  void onPoll(bool touched, uint32_t nowMs);
  bool saw(const Contact& contact) const;

 private:
  static constexpr size_t kCapacity = 16;
  struct Stretch {
    uint32_t firstMs, lastMs;
  };
  Stretch stretches_[kCapacity] = {};
  size_t count_ = 0;  // ever recorded, the oldest are overwritten
  bool touched_ = false;
};

// Watches the panel independently of the app loop, as far as the board allows it.
class ContactSource {
 public:
  virtual ~ContactSource() = default;
  virtual bool start() = 0;  // forgets earlier contacts
  virtual void stop() = 0;
  virtual bool take(Contact& contact) = 0;
  virtual const char* name() const = 0;
  // Between two looks of the app loop at the panel, since start().
  virtual uint32_t longestPollGapMs() const = 0;
};

enum class TapResult : uint8_t {
  Click,
  LostInLoop,    // the app loop did not look at the panel in time
  LostInScreen,  // the app loop saw it, the user interface did not
  Scrolled,      // taken for scrolling
  Beside,        // the finger did not hit the target
};
const char* tapResultName(TapResult result);

// Assigns what the user interface noticed to the contacts. It notices a touch after its
// beginning, usually before its end, so that a missed tap does not take the result of the next.
class TapMeter {
 public:
  // Time for events after a contact became known. Longer than the ticks that the app loop
  // catches up in one pass (200 ms), so that LVGL has run in between.
  static constexpr uint32_t kSettleMs = 250;
  static constexpr uint32_t kMaxDelayMs = 100;  // from the end of a contact until it is noticed

  void reset() { *this = TapMeter(); }
  void onContact(const Contact& contact, uint32_t nowMs);
  void onOutcome(const TapOutcome& outcome);
  // True once per tap, as soon as its result is certain.
  bool judge(uint32_t nowMs, TapResult& result);

  const Contact& contact() const { return judged_; }      // of the last judged tap
  uint32_t reactionMs() const { return reactionMs_; }     // of the last judged tap, 0: none
  const TapOutcome& outcome() const { return outcome_; }  // of the last judged tap

  int taps() const { return taps_; }
  int count(TapResult result) const { return counts_[static_cast<size_t>(result)]; }
  int lost() const { return count(TapResult::LostInLoop) + count(TapResult::LostInScreen); }
  // From the contact until the pressed button is on the display.
  uint32_t averageReactionMs() const { return reactions_ ? reactionSumMs_ / reactions_ : 0; }
  uint32_t longestReactionMs() const { return reactionMaxMs_; }
  int margin() const { return margin_; }    // clicks beside the visible edge
  int shown() const { return reactions_; }  // taps that were visible as pressed

 private:
  static constexpr size_t kMaxWaiting = 4;

  int outcomeOfFirst() const;

  Contact waiting_[kMaxWaiting];
  uint32_t knownMs_[kMaxWaiting] = {};
  size_t waitingCount_ = 0;
  TapOutcome outcomes_[kMaxWaiting];
  size_t outcomeCount_ = 0;
  Contact judged_;
  TapOutcome outcome_;
  int margin_ = 0;
  uint32_t reactionMs_ = 0;
  int taps_ = 0;
  int counts_[5] = {};
  uint32_t reactionSumMs_ = 0;
  uint32_t reactionMaxMs_ = 0;
  int reactions_ = 0;
};

// A person taps on changing targets. Passes if no tap was lost or taken for scrolling. The
// complete numbers are in the log, one line "TAP ..." for each tap that failed and one line
// "TOUCH ..." at the end.
class TapQualityStep : public Step {
 public:
  static constexpr int kTaps = 30;
  static constexpr int kMaxBeside = 3;

  TapQualityStep(const char* id, ContactSource& contacts, LoopMonitor& loop, const Rect* targets,
                 size_t targetCount, uint32_t timeoutMs)
      : Step(id, timeoutMs),
        contacts_(contacts),
        loop_(loop),
        targets_(targets),
        targetCount_(targetCount) {}

  Status begin(Prompt& prompt, uint32_t nowMs) override;
  Status poll(Prompt& prompt, uint32_t nowMs) override;
  void end() override;
  bool needsPerson() const override { return true; }

  const TapMeter& meter() const { return meter_; }

 private:
  void showNext(Prompt& prompt);
  void summarize();

  ContactSource& contacts_;
  LoopMonitor& loop_;
  const Rect* targets_;
  size_t targetCount_;
  TapMeter meter_;
  bool measuring_ = false;
};

}  // namespace selftest
}  // namespace lpu
