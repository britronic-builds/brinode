// Measurement of the touch quality.
#include <unity.h>

#include <cstring>
#include <deque>
#include <string>

#include "core/loop_monitor.h"
#include "core/touch_buffer.h"
#include "selftest/tap_quality.h"

using namespace lpu;
using namespace lpu::selftest;

namespace {

// --- Loop monitor -----------------------------------------------------------------------

void test_loop_monitor_finds_the_slowest_part() {
  LoopMonitor monitor;
  uint32_t now = 0xFFFFF000;  // survives the overflow of micros()
  LoopMonitor::Pause pause;
  const auto pass = [&](uint32_t networkUs, uint32_t drawUs) {
    monitor.beginPass(now);
    monitor.enter(LoopStage::Network, now);
    now += networkUs / 2;
    monitor.enter(LoopStage::Screens, now);
    now += 10;
    monitor.enter(LoopStage::Network, now);
    now += networkUs / 2;
    monitor.enter(LoopStage::Draw, now);
    now += drawUs;
    monitor.enter(LoopStage::Wait, now);
    now += 5000;
  };
  pass(1000, 2000);
  pass(40000, 25000);
  pass(1000, 50000);
  monitor.beginPass(now);
  TEST_ASSERT_EQUAL(70010, monitor.longest().us);
  TEST_ASSERT_TRUE(monitor.longest().stage == LoopStage::Network);
  TEST_ASSERT_EQUAL(40000, monitor.longest().stageUs);
  TEST_ASSERT_EQUAL(2, monitor.pauses());

  TEST_ASSERT_TRUE(monitor.takeReport(now + 20000000, pause));
  TEST_ASSERT_EQUAL(70010, pause.us);
  TEST_ASSERT_FALSE(monitor.takeReport(now + 40000000, pause));  // reported already

  // The pass in which the measurement begins does not count.
  now += 90000;
  monitor.reset();
  monitor.beginPass(now);
  now += 12000;
  monitor.beginPass(now);
  TEST_ASSERT_EQUAL(12000, monitor.longest().us);
  TEST_ASSERT_EQUAL(0, monitor.pauses());
}

// --- Contacts ---------------------------------------------------------------------------

int feed(ContactFilter& filter, bool down, uint32_t durationMs, uint32_t& now, Contact& last) {
  int contacts = 0;
  for (uint32_t end = now + durationMs; now != end; now += 2) {
    if (filter.sample(down, now, last)) ++contacts;
  }
  return contacts;
}

void test_contact_filter() {
  ContactFilter filter;
  Contact contact;
  uint32_t now = 1000;
  TEST_ASSERT_EQUAL(0, feed(filter, false, 100, now, contact));
  TEST_ASSERT_EQUAL(0, feed(filter, true, 2, now, contact));  // noise
  TEST_ASSERT_EQUAL(0, feed(filter, false, 100, now, contact));
  const uint32_t begin = now;
  TEST_ASSERT_EQUAL(0, feed(filter, true, 30, now, contact));
  TEST_ASSERT_EQUAL(0, feed(filter, false, 20, now, contact));  // flickers
  TEST_ASSERT_EQUAL(0, feed(filter, true, 30, now, contact));
  const uint32_t end = now;
  TEST_ASSERT_EQUAL(1, feed(filter, false, 100, now, contact));
  TEST_ASSERT_EQUAL(begin, contact.beginMs);
  TEST_ASSERT_EQUAL(end, contact.endMs);
  TEST_ASSERT_EQUAL(1, contact.gaps);
}

// --- Meter ------------------------------------------------------------------------------

Contact tapAt(uint32_t beginMs, bool polled = true) {
  Contact contact;
  contact.beginMs = beginMs;
  contact.endMs = beginMs + 60;
  contact.polled = polled;
  return contact;
}

TapOutcome outcomeAt(uint32_t pressMs, TapOutcome::Kind kind, uint32_t drawnMs = 0) {
  TapOutcome outcome;
  outcome.kind = kind;
  outcome.pressMs = pressMs;
  outcome.drawn = drawnMs != 0;
  outcome.drawnMs = drawnMs;
  return outcome;
}
using Kind = TapOutcome::Kind;

void expectResult(TapMeter& meter, uint32_t now, TapResult expected) {
  TapResult result;
  TEST_ASSERT_TRUE(meter.judge(now, result));
  TEST_ASSERT_EQUAL_STRING(tapResultName(expected), tapResultName(result));
}

void test_poll_history() {
  PollHistory polls;
  // The first contact was over before the app loop looked again; it only saw the second.
  polls.onPoll(false, 990);
  polls.onPoll(true, 1130);
  polls.onPoll(true, 1140);
  polls.onPoll(false, 1200);
  TEST_ASSERT_FALSE(polls.saw(tapAt(1000)));
  TEST_ASSERT_TRUE(polls.saw(tapAt(1120)));
  for (uint32_t t = 2000; t < 4000; t += 100) {
    polls.onPoll(true, t);
    polls.onPoll(false, t + 10);
  }
  TEST_ASSERT_TRUE(polls.saw(tapAt(3880)));
  TEST_ASSERT_FALSE(polls.saw(tapAt(5000)));
}

void test_meter_judges_each_tap() {
  TapMeter meter;
  TapResult result;
  meter.onOutcome(outcomeAt(1015, Kind::Click, 1045));
  TEST_ASSERT_FALSE(meter.judge(1100, result));  // the contact is not over
  meter.onContact(tapAt(1000), 1100);
  expectResult(meter, 1100, TapResult::Click);
  TEST_ASSERT_EQUAL(45, meter.reactionMs());

  meter.onContact(tapAt(2000), 2100);
  TEST_ASSERT_FALSE(meter.judge(2340, result));
  expectResult(meter, 2350, TapResult::LostInScreen);
  TEST_ASSERT_EQUAL(0, meter.reactionMs());

  meter.onContact(tapAt(3000, false), 3100);
  expectResult(meter, 3400, TapResult::LostInLoop);

  meter.onOutcome(outcomeAt(4020, Kind::Scrolled, 4095));
  meter.onContact(tapAt(4000), 4100);
  expectResult(meter, 4400, TapResult::Scrolled);

  meter.onOutcome(outcomeAt(5010, Kind::Beside));
  meter.onContact(tapAt(5000), 5100);
  expectResult(meter, 5400, TapResult::Beside);

  TapOutcome atTheEdge = outcomeAt(6010, Kind::Click);  // over before it was drawn
  atTheEdge.beyondX = 5;
  meter.onOutcome(atTheEdge);
  meter.onContact(tapAt(6000), 6100);
  expectResult(meter, 6100, TapResult::Click);

  TEST_ASSERT_EQUAL(6, meter.taps());
  TEST_ASSERT_EQUAL(2, meter.lost());
  TEST_ASSERT_EQUAL(2, meter.shown());
  TEST_ASSERT_EQUAL(1, meter.margin());
  TEST_ASSERT_EQUAL(70, meter.averageReactionMs());
  TEST_ASSERT_EQUAL(95, meter.longestReactionMs());
}

void test_meter_with_fast_taps() {
  TapMeter meter;
  TapResult result;
  // Two taps beside the target are two, not one and a lost one.
  meter.onOutcome(outcomeAt(1010, Kind::Beside));
  meter.onContact(tapAt(1000), 1100);
  meter.onOutcome(outcomeAt(1130, Kind::Beside));
  meter.onContact(tapAt(1120), 1220);
  expectResult(meter, 1220, TapResult::Beside);
  expectResult(meter, 1220, TapResult::Beside);

  // The click of the second does not hide that the first was lost.
  meter.onContact(tapAt(2000), 2100);
  meter.onOutcome(outcomeAt(2130, Kind::Click, 2150));
  meter.onContact(tapAt(2120), 2220);
  TEST_ASSERT_FALSE(meter.judge(2220, result));
  expectResult(meter, 2350, TapResult::LostInScreen);
  expectResult(meter, 2350, TapResult::Click);
  TEST_ASSERT_EQUAL(30, meter.reactionMs());

  // Both noticed only after a pause of the app loop.
  meter.onContact(tapAt(3000), 3190);
  meter.onContact(tapAt(3100), 3200);
  meter.onOutcome(outcomeAt(3150, Kind::Click));
  meter.onOutcome(outcomeAt(3170, Kind::Click));
  expectResult(meter, 3500, TapResult::Click);
  expectResult(meter, 3500, TapResult::Click);

  // A touch that comes much later belongs to a contact that is not over yet.
  meter.onContact(tapAt(4000), 4100);
  meter.onOutcome(outcomeAt(4300, Kind::Beside));
  expectResult(meter, 4400, TapResult::LostInScreen);
  meter.onContact(tapAt(4290), 4410);
  expectResult(meter, 4410, TapResult::Beside);
  TEST_ASSERT_FALSE(meter.judge(9000, result));
}

// --- Step -------------------------------------------------------------------------------

class FakeContacts : public ContactSource {
 public:
  bool start() override {
    ++starts;
    return works;
  }
  void stop() override { ++stops; }
  bool take(Contact& contact) override {
    if (queue.empty()) return false;
    contact = queue.front();
    queue.pop_front();
    return true;
  }
  const char* name() const override { return "fake"; }
  uint32_t longestPollGapMs() const override { return 0; }
  std::deque<Contact> queue;
  bool works = true;
  int starts = 0;
  int stops = 0;
};

class TapPrompt : public Prompt {
 public:
  bool hasTouch() const override { return touchPanel; }
  void showTarget(const Rect&) override {}
  void showQuestion(Question) override {}
  void showInstruction(Instruction, int) override {}
  void clear() override {}
  bool takeTouch(Point&) override { return false; }
  Answer takeAnswer() override { return Answer::None; }
  void showTapTarget(const Rect& target, int number, int) override {
    if (number == 1) shownTargets = 0;
    shownTargets |= 1u << target.x;
    shownNumber = number;
  }
  bool takeTap(TapOutcome& tap) override {
    if (taps.empty()) return false;
    tap = taps.front();
    taps.pop_front();
    return true;
  }
  bool touchPanel = true;
  std::deque<TapOutcome> taps;
  unsigned shownTargets = 0;
  int shownNumber = 0;
};

constexpr Rect kTargets[] = {{0, 0, 60, 60}, {1, 0, 60, 60}, {2, 0, 60, 60}, {3, 0, 60, 60}};

Status tapThirtyTimes(TapQualityStep& step, TapPrompt& prompt, FakeContacts& contacts, int lost,
                      int beside) {
  uint32_t now = 1000;
  Status status = step.begin(prompt, now);
  for (int i = 0; i < 2000 && status == Status::Running; ++i) {
    if (i % 40 == 0) {
      contacts.queue.push_back(tapAt(now - 70));
      if (lost > 0) {
        --lost;
      } else if (beside > 0) {
        --beside;
        prompt.taps.push_back(outcomeAt(now - 60, Kind::Beside));
      } else {
        prompt.taps.push_back(outcomeAt(now - 60, Kind::Click));
      }
    }
    status = step.poll(prompt, now += 10);
  }
  step.end();
  return status;
}

void test_step_counts_thirty_taps() {
  LoopMonitor loop;
  FakeContacts contacts;
  TapPrompt prompt;
  TapQualityStep step("idle-taps", contacts, loop, kTargets, 4, 60000);
  TEST_ASSERT_TRUE(step.needsPerson());
  TEST_ASSERT_TRUE(tapThirtyTimes(step, prompt, contacts, 0, 3) == Status::Pass);
  TEST_ASSERT_EQUAL(30, prompt.shownNumber);
  TEST_ASSERT_EQUAL(0xF, prompt.shownTargets);  // every target appeared
  TEST_ASSERT_EQUAL(27, step.meter().count(TapResult::Click));
  TEST_ASSERT_EQUAL(1, contacts.stops);

  TEST_ASSERT_TRUE(tapThirtyTimes(step, prompt, contacts, 1, 0) == Status::Fail);
  TEST_ASSERT_EQUAL(0, strncmp(step.detail(), "1 lost, 0 scrolled, 0 beside", 28));
  TEST_ASSERT_TRUE(tapThirtyTimes(step, prompt, contacts, 0, 4) == Status::Fail);
}

void test_step_without_panel_or_person() {
  LoopMonitor loop;
  FakeContacts contacts;
  TapPrompt prompt;
  TapQualityStep step("idle-taps", contacts, loop, kTargets, 4, 60000);
  prompt.touchPanel = false;
  TEST_ASSERT_TRUE(step.begin(prompt, 0) == Status::Skip);
  step.end();
  TEST_ASSERT_EQUAL(0, contacts.starts + contacts.stops);
  prompt.touchPanel = true;
  contacts.works = false;
  TEST_ASSERT_TRUE(step.begin(prompt, 0) == Status::Fail);
  contacts.works = true;
  TEST_ASSERT_TRUE(step.begin(prompt, 0) == Status::Running);
  contacts.queue.push_back(tapAt(10));
  prompt.taps.push_back(outcomeAt(20, Kind::Click));
  TEST_ASSERT_TRUE(step.poll(prompt, 100) == Status::Running);
  TEST_ASSERT_EQUAL_STRING("only 1 of 30 taps, 0 lost, 0 scrolled", step.detail());
}

// --- Buffer -----------------------------------------------------------------------------

void expectState(TouchBuffer& buffer, uint32_t now, bool pressed, int x, int y) {
  const TouchState state = buffer.read(now);
  TEST_ASSERT_EQUAL(pressed, state.pressed);
  TEST_ASSERT_EQUAL(x, state.x);
  TEST_ASSERT_EQUAL(y, state.y);
}

void test_buffer_keeps_a_tap_between_two_reads() {
  TouchBuffer buffer;
  TEST_ASSERT_FALSE(buffer.read(0).pressed);
  buffer.sample(true, 50, 60, 10);
  buffer.sample(false, 0, 0, 20);
  buffer.sample(true, 200, 100, 30);  // and a second one right after it
  buffer.sample(false, 0, 0, 40);
  expectState(buffer, 50, true, 50, 60);
  expectState(buffer, 60, false, 50, 60);
  expectState(buffer, 70, true, 200, 100);
  expectState(buffer, 80, false, 200, 100);
  expectState(buffer, 90, false, 200, 100);  // stays released
}

void test_buffer_joins_movements() {
  TouchBuffer buffer;
  buffer.sample(true, 10, 10, 10);
  buffer.sample(true, 10, 10, 20);
  for (int x = 11; x <= 90; ++x) buffer.sample(true, x, 10, 20);
  expectState(buffer, 30, true, 10, 10);  // the target is where the finger came down
  expectState(buffer, 40, true, 90, 10);
  expectState(buffer, 50, true, 90, 10);  // still there
  buffer.sample(false, 0, 0, 60);
  expectState(buffer, 60, false, 90, 10);
}

void test_buffer_never_remains_pressed_when_full() {
  TouchBuffer buffer;
  for (int i = 0; i < 20; ++i) {
    buffer.sample(true, i, 0, 10);
    buffer.sample(true, i, 5, 10);
    buffer.sample(false, 0, 0, 10);
  }
  int begins = 0;
  bool pressed = false;
  for (int i = 0; i < 40; ++i) {
    const TouchState state = buffer.read(20);
    if (state.pressed && !pressed) TEST_ASSERT_EQUAL(begins++, state.x);  // the oldest, in order
    pressed = state.pressed;
  }
  TEST_ASSERT_GREATER_OR_EQUAL(4, begins);
  TEST_ASSERT_FALSE(pressed);
  buffer.sample(true, 7, 7, 30);  // works again
  expectState(buffer, 30, true, 7, 7);
}

void test_buffer_forgets_old_touches() {
  TouchBuffer buffer;
  buffer.sample(true, 50, 60, 0xFFFFFF00);
  buffer.sample(false, 0, 0, 0xFFFFFF20);
  TEST_ASSERT_FALSE(buffer.read(2000).pressed);
  // A finger that has been there all the time does nothing before it is lifted.
  buffer.sample(true, 50, 60, 3000);
  TEST_ASSERT_FALSE(buffer.read(5000).pressed);
  buffer.sample(true, 90, 60, 5010);
  TEST_ASSERT_FALSE(buffer.read(5010).pressed);
  buffer.sample(false, 0, 0, 5020);
  buffer.sample(true, 90, 60, 5100);
  TEST_ASSERT_TRUE(buffer.read(5100).pressed);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_loop_monitor_finds_the_slowest_part);
  RUN_TEST(test_buffer_keeps_a_tap_between_two_reads);
  RUN_TEST(test_buffer_joins_movements);
  RUN_TEST(test_buffer_never_remains_pressed_when_full);
  RUN_TEST(test_buffer_forgets_old_touches);
  RUN_TEST(test_contact_filter);
  RUN_TEST(test_poll_history);
  RUN_TEST(test_meter_judges_each_tap);
  RUN_TEST(test_meter_with_fast_taps);
  RUN_TEST(test_step_counts_thirty_taps);
  RUN_TEST(test_step_without_panel_or_person);
  return UNITY_END();
}
