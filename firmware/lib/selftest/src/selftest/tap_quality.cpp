#include "selftest/tap_quality.h"

#include "core/log.h"

namespace lpu {
namespace selftest {

namespace {
constexpr char kTag[] = "selftest";
unsigned ms(uint32_t us) { return static_cast<unsigned>((us + 500) / 1000); }
}  // namespace

// --- ContactFilter ----------------------------------------------------------------------

bool ContactFilter::sample(bool down, uint32_t nowMs, Contact& contact) {
  switch (state_) {
    case State::Up:
      if (down) {
        state_ = State::MaybeDown;
        changeMs_ = nowMs;
      }
      break;
    case State::MaybeDown:
      if (!down) {
        state_ = State::Up;
      } else if (nowMs - changeMs_ >= kMinContactMs) {
        state_ = State::Down;
        current_ = Contact();
        current_.beginMs = changeMs_;
      }
      break;
    case State::Down:
      if (!down) {
        state_ = State::MaybeUp;
        changeMs_ = nowMs;
      }
      break;
    case State::MaybeUp:
      if (down) {
        state_ = State::Down;
        ++current_.gaps;
      } else if (nowMs - changeMs_ >= kMaxGapMs) {
        state_ = State::Up;
        current_.endMs = changeMs_;
        contact = current_;
        return true;
      }
      break;
  }
  return false;
}

// --- PollHistory ------------------------------------------------------------------------

void PollHistory::onPoll(bool touched, uint32_t nowMs) {
  if (touched && !touched_) stretches_[count_++ % kCapacity].firstMs = nowMs;
  if (touched) stretches_[(count_ - 1) % kCapacity].lastMs = nowMs;
  touched_ = touched;
}

bool PollHistory::saw(const Contact& contact) const {
  const size_t stored = count_ < kCapacity ? count_ : kCapacity;
  for (size_t i = 0; i < stored; ++i) {
    if (static_cast<int32_t>(stretches_[i].lastMs - contact.beginMs) >= 0 &&
        static_cast<int32_t>(contact.endMs - stretches_[i].firstMs) >= 0) {
      return true;
    }
  }
  return false;
}

// --- TapMeter ---------------------------------------------------------------------------

const char* tapResultName(TapResult result) {
  switch (result) {
    case TapResult::Click:
      return "click";
    case TapResult::LostInLoop:
      return "lost, app loop did not see it";
    case TapResult::LostInScreen:
      return "lost, user interface did not see it";
    case TapResult::Scrolled:
      return "taken for scrolling";
    case TapResult::Beside:
      return "beside the target";
  }
  return "?";
}

void TapMeter::onContact(const Contact& contact, uint32_t nowMs) {
  if (waitingCount_ >= kMaxWaiting) return;
  knownMs_[waitingCount_] = nowMs;
  waiting_[waitingCount_++] = contact;
}

void TapMeter::onOutcome(const TapOutcome& outcome) {
  if (outcomeCount_ < kMaxWaiting) outcomes_[outcomeCount_++] = outcome;
}

// Index of the outcome that belongs to the oldest contact, or -1. From the latest contact
// backwards, so that an outcome goes to the last contact that had begun by then.
int TapMeter::outcomeOfFirst() const {
  int next = static_cast<int>(outcomeCount_) - 1;
  for (size_t i = waitingCount_; i-- > 0;) {
    const Contact& contact = waiting_[i];
    int match = -1;
    for (int k = next; k >= 0 && match < 0; --k) {
      const uint32_t pressMs = outcomes_[k].pressMs;
      if (static_cast<int32_t>(pressMs - contact.beginMs) >= 0 &&
          static_cast<int32_t>(contact.endMs + kMaxDelayMs - pressMs) >= 0) {
        match = k;
      }
    }
    if (i == 0) return match;
    if (match >= 0) next = match - 1;
  }
  return -1;
}

bool TapMeter::judge(uint32_t nowMs, TapResult& result) {
  if (waitingCount_ == 0) return false;
  const int match = outcomeOfFirst();
  if (nowMs - knownMs_[0] < kSettleMs) {
    // Certain at once if it was noticed while the finger was still there.
    if (match < 0 || static_cast<int32_t>(outcomes_[match].pressMs - waiting_[0].endMs) > 0) {
      return false;
    }
  }

  judged_ = waiting_[0];
  --waitingCount_;
  for (size_t i = 0; i < waitingCount_; ++i) {
    waiting_[i] = waiting_[i + 1];
    knownMs_[i] = knownMs_[i + 1];
  }

  reactionMs_ = 0;
  outcome_ = TapOutcome();
  if (match < 0) {
    result = judged_.polled ? TapResult::LostInScreen : TapResult::LostInLoop;
  } else {
    const TapOutcome& outcome = outcome_ = outcomes_[match];
    result = outcome.kind == TapOutcome::Kind::Click      ? TapResult::Click
             : outcome.kind == TapOutcome::Kind::Scrolled ? TapResult::Scrolled
                                                          : TapResult::Beside;
    if (result == TapResult::Click && (outcome.beyondX != 0 || outcome.beyondY != 0)) ++margin_;
    if (outcome.drawn) {
      reactionMs_ = outcome.drawnMs - judged_.beginMs;
      reactionSumMs_ += reactionMs_;
      ++reactions_;
      if (reactionMs_ > reactionMaxMs_) reactionMaxMs_ = reactionMs_;
    }
  }
  // Nothing up to here can belong to a later contact.
  size_t kept = 0;
  for (size_t k = 0; k < outcomeCount_; ++k) {
    if (static_cast<int>(k) <= match ||
        static_cast<int32_t>(outcomes_[k].pressMs - judged_.endMs) <= 0) {
      continue;
    }
    outcomes_[kept++] = outcomes_[k];
  }
  outcomeCount_ = kept;
  ++taps_;
  ++counts_[static_cast<size_t>(result)];
  return true;
}

// --- TapQualityStep ---------------------------------------------------------------------

Status TapQualityStep::begin(Prompt& prompt, uint32_t) {
  measuring_ = false;
  if (!prompt.hasTouch()) {
    setDetail("no touch panel");
    return Status::Skip;
  }
  if (!contacts_.start()) {
    setDetail("the panel cannot be watched");
    return Status::Fail;
  }
  meter_.reset();
  loop_.reset();
  measuring_ = true;
  showNext(prompt);
  return Status::Running;
}

void TapQualityStep::showNext(Prompt& prompt) {
  // 7 has no divisor in common with the number of targets: far jumps, every target appears.
  const size_t index = static_cast<size_t>(meter_.taps()) * 7 % targetCount_;
  prompt.showTapTarget(targets_[index], meter_.taps() + 1, kTaps);
}

Status TapQualityStep::poll(Prompt& prompt, uint32_t nowMs) {
  TapOutcome outcome;
  while (prompt.takeTap(outcome)) meter_.onOutcome(outcome);
  Contact contact;
  while (contacts_.take(contact)) meter_.onContact(contact, nowMs);

  TapResult result;
  bool judged = false;
  while (meter_.taps() < kTaps && meter_.judge(nowMs, result)) {
    judged = true;
    if (result == TapResult::Click) continue;
    const Contact& tap = meter_.contact();
    LOG_W(kTag, "TAP %s %d: %s, contact %u ms, %u gaps, %d,%d beyond the edge", id(), meter_.taps(),
          tapResultName(result), static_cast<unsigned>(tap.endMs - tap.beginMs),
          static_cast<unsigned>(tap.gaps), meter_.outcome().beyondX, meter_.outcome().beyondY);
  }
  if (!judged) return Status::Running;
  setDetail("only %d of %d taps, %d lost, %d scrolled", meter_.taps(), kTaps, meter_.lost(),
            meter_.count(TapResult::Scrolled));
  if (meter_.taps() < kTaps) {
    showNext(prompt);
    return Status::Running;
  }
  summarize();
  const bool passed = meter_.lost() == 0 && meter_.count(TapResult::Scrolled) == 0 &&
                      meter_.count(TapResult::Beside) <= kMaxBeside;
  return passed ? Status::Pass : Status::Fail;
}

void TapQualityStep::summarize() {
  const LoopMonitor::Pause& pause = loop_.longest();
  LOG_I(kTag,
        "TOUCH %s taps=%d click=%d lost_loop=%d lost_screen=%d scrolled=%d beside=%d margin=%d "
        "shown=%d",
        id(), meter_.taps(), meter_.count(TapResult::Click), meter_.count(TapResult::LostInLoop),
        meter_.count(TapResult::LostInScreen), meter_.count(TapResult::Scrolled),
        meter_.count(TapResult::Beside), meter_.margin(), meter_.shown());
  LOG_I(kTag,
        "TOUCH %s reaction_avg=%u reaction_max=%u pause_max=%u (%s %u) pauses=%u "
        "poll_gap=%u by=%s",
        id(), static_cast<unsigned>(meter_.averageReactionMs()),
        static_cast<unsigned>(meter_.longestReactionMs()), ms(pause.us), loopStageName(pause.stage),
        ms(pause.stageUs), static_cast<unsigned>(loop_.pauses()),
        static_cast<unsigned>(contacts_.longestPollGapMs()), contacts_.name());
  setDetail("%d lost, %d scrolled, %d beside; reaction %u/%u ms, pause %u ms", meter_.lost(),
            meter_.count(TapResult::Scrolled), meter_.count(TapResult::Beside),
            static_cast<unsigned>(meter_.averageReactionMs()),
            static_cast<unsigned>(meter_.longestReactionMs()), ms(pause.us));
}

void TapQualityStep::end() {
  if (measuring_) contacts_.stop();
  measuring_ = false;
}

}  // namespace selftest
}  // namespace lpu
