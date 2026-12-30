#include <unity.h>

#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#include "core/app_event.h"
#include "core/bounded_queue.h"
#include "core/fixed_ticker.h"
#include "core/log.h"
#include "core/network.h"
#include "core/slow_call.h"
#include "core/version.h"

using namespace lpu;

namespace {

uint32_t fakeMs = 0;
uint32_t fakeClock() { return fakeMs; }

class RecordingSink : public LogSink {
 public:
  void write(const LogRecord& record) override {
    last = record;
    ++count;
  }
  LogRecord last = {};
  int count = 0;
};

LogRecord storage[4];

void resetLogger() {
  fakeMs = 0;
  Logger::instance().begin(storage, 4, fakeClock);
  Logger::instance().setLevel(LogLevel::Info);
}

void test_log_line_format() {
  resetLogger();
  RecordingSink sink;
  TEST_ASSERT_TRUE(Logger::instance().addSink(sink));
  fakeMs = 12345;
  LOG_W("ble", "lost %s after %d ms", "hub", 42);
  Logger::instance().removeSink(sink);

  char line[kLogLineSize];
  const size_t length = formatLogLine(sink.last, line, sizeof(line));
  TEST_ASSERT_EQUAL_STRING("[   12.345] W ble: lost hub after 42 ms", line);
  TEST_ASSERT_EQUAL(strlen(line), length);
}

void test_slow_call_reports_only_long_ones() {
  resetLogger();
  RecordingSink sink;
  Logger::instance().addSink(sink);
  const auto call = [](uint32_t ms) {
    SlowCall watch("web send");
    fakeMs += ms;
  };
  call(SlowCall::kLimitMs - 1);
  TEST_ASSERT_EQUAL(0, sink.count);
  fakeMs = 0xFFFFFF00;  // the clock overflows during the call
  call(1145);
  Logger::instance().removeSink(sink);
  TEST_ASSERT_EQUAL(1, sink.count);
  TEST_ASSERT_TRUE(sink.last.level == LogLevel::Warn);
  TEST_ASSERT_EQUAL_STRING("web send took 1145 ms", sink.last.text);
}

void test_log_level_filters() {
  resetLogger();
  RecordingSink sink;
  Logger::instance().addSink(sink);
  LOG_D("x", "hidden");
  TEST_ASSERT_EQUAL(0, sink.count);
  Logger::instance().setLevel(LogLevel::Debug);
  LOG_D("x", "visible");
  TEST_ASSERT_EQUAL(1, sink.count);
  Logger::instance().removeSink(sink);
  LOG_I("x", "no sink");
  TEST_ASSERT_EQUAL(1, sink.count);
}

void test_log_ring_keeps_newest() {
  resetLogger();
  const uint32_t first = Logger::instance().nextSeq();
  for (int i = 0; i < 6; ++i) LOG_I("ring", "line %d", i);
  TEST_ASSERT_EQUAL_UINT32(first + 2, Logger::instance().oldestSeq());
  TEST_ASSERT_EQUAL_UINT32(first + 6, Logger::instance().nextSeq());

  LogRecord record;
  TEST_ASSERT_FALSE(Logger::instance().read(first + 1, record));
  TEST_ASSERT_FALSE(Logger::instance().read(first + 6, record));
  TEST_ASSERT_TRUE(Logger::instance().read(first + 2, record));
  TEST_ASSERT_EQUAL_STRING("line 2", record.text);
  TEST_ASSERT_TRUE(Logger::instance().read(first + 5, record));
  TEST_ASSERT_EQUAL_STRING("line 5", record.text);
}

void test_log_cuts_long_input() {
  resetLogger();
  char longText[400];
  memset(longText, 'a', sizeof(longText) - 1);
  longText[sizeof(longText) - 1] = '\0';
  LOG_I("averyveryverylongtag", "%s", longText);
  LogRecord record;
  TEST_ASSERT_TRUE(Logger::instance().read(Logger::instance().nextSeq() - 1, record));
  TEST_ASSERT_EQUAL(LogRecord::kTagSize - 1, strlen(record.tag));
  TEST_ASSERT_EQUAL(LogRecord::kTextSize - 1, strlen(record.text));

  char line[16];
  TEST_ASSERT_EQUAL(sizeof(line) - 1, formatLogLine(record, line, sizeof(line)));
  TEST_ASSERT_EQUAL(sizeof(line) - 1, strlen(line));
}

void test_log_sink_limit() {
  resetLogger();
  RecordingSink sinks[Logger::kMaxSinks + 1];
  for (size_t i = 0; i < Logger::kMaxSinks; ++i) {
    TEST_ASSERT_TRUE(Logger::instance().addSink(sinks[i]));
  }
  TEST_ASSERT_TRUE(Logger::instance().addSink(sinks[0]));  // already there
  TEST_ASSERT_FALSE(Logger::instance().addSink(sinks[Logger::kMaxSinks]));
  LOG_I("x", "once");
  TEST_ASSERT_EQUAL(1, sinks[0].count);
  for (RecordingSink& sink : sinks) Logger::instance().removeSink(sink);
}

void test_log_from_many_threads() {
  resetLogger();
  const uint32_t first = Logger::instance().nextSeq();
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([] {
      for (int i = 0; i < 500; ++i) LOG_I("thread", "%d", i);
    });
  }
  for (std::thread& thread : threads) thread.join();
  TEST_ASSERT_EQUAL_UINT32(first + 2000, Logger::instance().nextSeq());
}

void test_queue_order_and_overflow() {
  static BoundedQueue<int, 4> queue;
  int value = 0;
  TEST_ASSERT_FALSE(queue.pop(value));
  for (int round = 0; round < 3; ++round) {  // wrap around several times
    for (int i = 0; i < 4; ++i) TEST_ASSERT_TRUE(queue.push(i));
    TEST_ASSERT_FALSE(queue.push(99));
    for (int i = 0; i < 4; ++i) {
      TEST_ASSERT_TRUE(queue.pop(value));
      TEST_ASSERT_EQUAL(i, value);
    }
    TEST_ASSERT_FALSE(queue.pop(value));
  }
  TEST_ASSERT_EQUAL_UINT32(3, queue.dropped());
}

void test_queue_many_producers() {
  static AppEventQueue queue;
  constexpr int kProducers = 4;
  constexpr uint32_t kPerProducer = 20000;
  std::vector<std::thread> producers;
  for (int p = 0; p < kProducers; ++p) {
    producers.emplace_back([p] {
      for (uint32_t i = 0; i < kPerProducer; ++i) {
        AppEvent event;
        event.code = static_cast<uint16_t>(p);
        event.value = i;
        while (!queue.push(event)) std::this_thread::yield();
      }
    });
  }
  uint32_t next[kProducers] = {};
  uint32_t received = 0;
  bool inOrder = true;
  while (received < kProducers * kPerProducer) {
    AppEvent event;
    if (!queue.pop(event)) {
      std::this_thread::yield();
      continue;
    }
    inOrder = inOrder && event.value == next[event.code]++;
    ++received;
  }
  for (std::thread& producer : producers) producer.join();
  TEST_ASSERT_TRUE(inOrder);
}

void test_ticker_fixed_rate_and_catch_up() {
  FixedTicker ticker(10, 5);
  ticker.begin(1000);
  uint32_t tick = 0;
  TEST_ASSERT_FALSE(ticker.next(1009, tick));
  TEST_ASSERT_EQUAL_UINT32(1, ticker.remaining(1009));
  TEST_ASSERT_TRUE(ticker.next(1010, tick));
  TEST_ASSERT_EQUAL_UINT32(1010, tick);
  TEST_ASSERT_FALSE(ticker.next(1010, tick));

  // 33 ms late: three ticks at their nominal times.
  for (uint32_t expected : {1020u, 1030u, 1040u}) {
    TEST_ASSERT_TRUE(ticker.next(1043, tick));
    TEST_ASSERT_EQUAL_UINT32(expected, tick);
  }
  TEST_ASSERT_FALSE(ticker.next(1043, tick));
  TEST_ASSERT_EQUAL_UINT32(0, ticker.dropped());
  TEST_ASSERT_EQUAL_UINT32(23, ticker.maxLatenessMs());
}

void test_ticker_drops_after_stall() {
  FixedTicker ticker(10, 5);
  ticker.begin(0);
  uint32_t tick = 0;
  uint32_t count = 0;
  while (ticker.next(1000, tick)) ++count;
  TEST_ASSERT_EQUAL_UINT32(6, count);  // the due tick plus five caught up
  TEST_ASSERT_EQUAL_UINT32(1000, tick);
  TEST_ASSERT_EQUAL_UINT32(94, ticker.dropped());
}

// As in App::loop(): the display gets its turn although every tick takes longer than its period.
void test_ticker_lets_the_pass_end_when_ticks_are_slow() {
  FixedTicker ticker(10, 5);
  ticker.begin(0);
  uint32_t now = 10;
  for (int pass = 0; pass < 20; ++pass) {
    const uint32_t passMs = now;
    uint32_t tick = 0;
    int count = 0;
    while (ticker.next(passMs, tick)) {
      now += 15;
      TEST_ASSERT_LESS_OR_EQUAL_INT(6, ++count);
    }
  }
  TEST_ASSERT_GREATER_THAN_UINT32(0, ticker.dropped());
}

void test_ticker_survives_millis_overflow() {
  FixedTicker ticker(10, 5);
  ticker.begin(0xFFFFFFFBu);
  uint32_t tick = 0;
  TEST_ASSERT_FALSE(ticker.next(0xFFFFFFFFu, tick));
  TEST_ASSERT_TRUE(ticker.next(5, tick));
  TEST_ASSERT_EQUAL_UINT32(5, tick);
}

void test_network_list_sorts_and_merges() {
  WifiNetworkList list;
  list.add("Weak", -80, true);
  list.add("Home", -70, true);
  list.add("Strong", -40, false);
  list.add("", -10, true);  // hidden
  list.add("Home", -30, true);
  list.add("Home", -60, true);
  TEST_ASSERT_EQUAL(3, list.count());
  TEST_ASSERT_EQUAL_STRING("Home", list.at(0).ssid);
  TEST_ASSERT_EQUAL(-30, list.at(0).rssi);
  TEST_ASSERT_EQUAL_STRING("Strong", list.at(1).ssid);
  TEST_ASSERT_FALSE(list.at(1).secured);
  TEST_ASSERT_EQUAL_STRING("Weak", list.at(2).ssid);

  char name[8];
  for (int i = 0; i < 20; ++i) {
    snprintf(name, sizeof(name), "n%d", i);
    list.add(name, static_cast<int8_t>(-90 + i), true);
  }
  TEST_ASSERT_EQUAL(WifiNetworkList::kCapacity, list.count());
  TEST_ASSERT_EQUAL_STRING("Home", list.at(0).ssid);
  for (size_t i = 1; i < list.count(); ++i) {
    TEST_ASSERT_LESS_OR_EQUAL(list.at(i - 1).rssi, list.at(i).rssi);
  }
}

void test_version_is_embedded() {
  const Version& version = firmwareVersion();
  TEST_ASSERT_NOT_NULL(strchr(version.semver, '.'));
  TEST_ASSERT_TRUE(strlen(version.commit) >= 7);
  TEST_ASSERT_EQUAL_STRING("native", version.env);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_log_line_format);
  RUN_TEST(test_slow_call_reports_only_long_ones);
  RUN_TEST(test_log_level_filters);
  RUN_TEST(test_log_ring_keeps_newest);
  RUN_TEST(test_log_cuts_long_input);
  RUN_TEST(test_log_sink_limit);
  RUN_TEST(test_log_from_many_threads);
  RUN_TEST(test_queue_order_and_overflow);
  RUN_TEST(test_queue_many_producers);
  RUN_TEST(test_ticker_fixed_rate_and_catch_up);
  RUN_TEST(test_ticker_drops_after_stall);
  RUN_TEST(test_ticker_lets_the_pass_end_when_ticks_are_slow);
  RUN_TEST(test_ticker_survives_millis_overflow);
  RUN_TEST(test_network_list_sorts_and_merges);
  RUN_TEST(test_version_is_embedded);
  return UNITY_END();
}
