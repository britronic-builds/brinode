// Display, battery warning and switching off, and the record of the time on battery.
#include <unity.h>

#include "../test_storage/memory_store.h"
#include "power/battery_run.h"
#include "power/power_manager.h"

using namespace lpu;

namespace {

using Need = PowerManager::Need;
using Source = PowerReading::Source;

PowerReading reading(Source source, int millivolts, int level = 50) {
  PowerReading result;
  result.source = source;
  result.millivolts = millivolts;
  result.level = level;
  return result;
}

struct Bench {
  PowerManager power;
  uint32_t now = 0xFFFFF000;  // survives the overflow of millis()

  explicit Bench(Source source = Source::Battery) { read(source, 3900); }
  void read(Source source, int millivolts, int times = 1) {
    for (int i = 0; i < times; ++i) power.onReading(reading(source, millivolts), now);
  }
  DisplayState after(uint32_t ms, Need need = Need::Normal) {
    now += ms;
    power.update(now, need);
    return power.display();
  }
  bool touch(bool touched) { return power.onTouch(touched, now); }
};

void assertDisplay(DisplayState expected, DisplayState actual) {
  TEST_ASSERT_EQUAL_STRING(displayStateName(expected), displayStateName(actual));
}

void test_display_saves_power_on_battery() {
  Bench bench;
  assertDisplay(DisplayState::Bright, bench.after(29000));
  assertDisplay(DisplayState::Dim, bench.after(1000));
  assertDisplay(DisplayState::Dim, bench.after(29000));
  assertDisplay(DisplayState::Off, bench.after(1000));
}

void test_display_stays_bright_with_a_cable() {
  Bench cable(Source::External);
  assertDisplay(DisplayState::Bright, cable.after(3600000));
  Bench unknown(Source::Unknown);
  assertDisplay(DisplayState::Bright, unknown.after(3600000));
  // The time starts when the cable is pulled out.
  cable.read(Source::Battery, 3900);
  assertDisplay(DisplayState::Bright, cable.after(29000));
  assertDisplay(DisplayState::Off, cable.after(31000));
  cable.read(Source::External, 3900);
  assertDisplay(DisplayState::Bright, cable.after(10));
}

void test_screens_can_ask_for_light() {
  Bench bench;
  assertDisplay(DisplayState::Dim, bench.after(100000, Need::Visible));
  assertDisplay(DisplayState::Bright, bench.after(100000, Need::Bright));
  assertDisplay(DisplayState::Bright, bench.after(29000));  // counts from there
}

void test_touch_that_wakes_presses_nothing() {
  Bench bench;
  bench.after(60000);
  TEST_ASSERT_FALSE(bench.touch(true));
  assertDisplay(DisplayState::Bright, bench.after(10));
  TEST_ASSERT_FALSE(bench.touch(true));  // still the same finger
  TEST_ASSERT_TRUE(bench.touch(false));
  TEST_ASSERT_TRUE(bench.touch(true));  // the next one counts
  bench.touch(false);
  // A dim display can be read, so there a touch counts at once.
  assertDisplay(DisplayState::Dim, bench.after(30000));
  TEST_ASSERT_TRUE(bench.touch(true));
  assertDisplay(DisplayState::Bright, bench.after(10));
}

void test_a_resting_finger_keeps_the_display_on() {
  Bench bench;
  for (int i = 0; i < 20; ++i) {
    TEST_ASSERT_TRUE(bench.touch(true));
    assertDisplay(DisplayState::Bright, bench.after(10000));
  }
}

void test_touch_newer_than_the_tick() {
  Bench bench;
  bench.power.onTouch(true, bench.now + 5);
  assertDisplay(DisplayState::Bright, bench.after(0));
}

void test_low_battery_warns_and_wakes() {
  Bench bench;
  bench.after(60000);
  bench.read(Source::Battery, 3500, 3);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Ok);
  bench.read(Source::Battery, 3510);  // only a dip
  bench.read(Source::Battery, 3500, 3);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Ok);
  assertDisplay(DisplayState::Off, bench.after(10));
  bench.read(Source::Battery, 3500);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Low);
  assertDisplay(DisplayState::Bright, bench.after(10));
  assertDisplay(DisplayState::Off, bench.after(60000));  // once, not for good
  bench.read(Source::Battery, 3590, 10);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Low);
  bench.read(Source::Battery, 3600);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Ok);
}

void test_empty_battery() {
  Bench bench;
  bench.read(Source::Battery, 3300, 3);
  bench.read(Source::Battery, 3350);
  bench.read(Source::Battery, 3300, 3);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Low);
  bench.read(Source::Battery, 3290);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Empty);
  // Without its load the battery recovers a little. That does not help.
  bench.read(Source::Battery, 3700, 10);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Empty);
  bench.read(Source::External, 3700);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Ok);
}

void test_failed_readings_do_not_switch_off() {
  Bench bench(Source::External);
  bench.read(Source::Battery, 0, 20);  // the power chip does not answer
  bench.read(Source::Battery, -1, 20);
  TEST_ASSERT_FALSE(bench.power.onBattery());
  bench.read(Source::External, 0, 20);  // battery taken off
  bench.read(Source::Unknown, 3000, 20);
  TEST_ASSERT_TRUE(bench.power.battery() == BatteryState::Ok);
  assertDisplay(DisplayState::Bright, bench.after(3600000));
}

void test_self_test_decides_about_the_display() {
  Bench bench;
  bench.power.force(DisplayState::Off, false);
  assertDisplay(DisplayState::Off, bench.after(10, Need::Bright));
  TEST_ASSERT_FALSE(bench.touch(true));
  bench.touch(false);
  assertDisplay(DisplayState::Off, bench.after(10, Need::Bright));
  bench.power.release();
  assertDisplay(DisplayState::Bright, bench.after(10, Need::Bright));

  bench.power.force(DisplayState::Off, true);
  assertDisplay(DisplayState::Off, bench.after(5000, Need::Bright));
  TEST_ASSERT_FALSE(bench.touch(true));
  assertDisplay(DisplayState::Bright, bench.after(10, Need::Bright));
}

void test_unused_device_switches_off() {
  Bench bench;
  constexpr uint32_t kUnused = PowerManager::kUnusedMs;
  const auto unused = [&](bool tablet = false) { return bench.power.unused(bench.now, tablet); };
  bench.after(kUnused - 1);
  TEST_ASSERT_FALSE(unused());
  bench.after(1);
  TEST_ASSERT_TRUE(unused());
  TEST_ASSERT_FALSE(unused(true));  // somebody may be building a program
  bench.after(PowerManager::kUnusedConnectedMs - kUnused);
  TEST_ASSERT_TRUE(unused(true));

  // A running train counts, but does not light up the display.
  bench.power.onUse(bench.now);
  assertDisplay(DisplayState::Off, bench.after(10));
  TEST_ASSERT_FALSE(unused());
  bench.after(kUnused);
  TEST_ASSERT_TRUE(unused());
  bench.touch(true);
  TEST_ASSERT_FALSE(unused());
  bench.now -= 5;  // the touch is newer than the tick
  TEST_ASSERT_FALSE(unused());
  bench.touch(false);

  // A picture that waits for a tap, an update, a self-test with a dark display.
  bench.after(kUnused, Need::Bright);
  TEST_ASSERT_FALSE(unused());
  bench.power.force(DisplayState::Off, false);
  bench.after(kUnused, Need::Bright);
  TEST_ASSERT_FALSE(unused());
}

void test_cable_keeps_an_unused_device_on() {
  for (const Source source : {Source::External, Source::Unknown}) {
    Bench bench(source);
    bench.after(10 * PowerManager::kUnusedMs);
    TEST_ASSERT_FALSE(bench.power.unused(bench.now, false));
    bench.read(Source::Battery, 3900);
    bench.after(PowerManager::kUnusedMs - 1);
    TEST_ASSERT_FALSE(bench.power.unused(bench.now, false));
  }
}

// --- Record -----------------------------------------------------------------------------

constexpr uint32_t kMinute = 60000;

void test_run_until_empty() {
  MemoryStore store;
  BatteryRunRecord record;
  {
    BatteryRun run(store);
    TEST_ASSERT_FALSE(run.load(record));
    uint32_t now = 0xFFFF0000;
    run.onReading(reading(Source::External, 4150, 100), now);
    TEST_ASSERT_EQUAL(0, run.minutes(now));
    for (int i = 0; i <= 187; ++i, now += kMinute) {
      run.onReading(reading(Source::Battery, 4100 - 4 * i, 98 - i / 2), now);
    }
    now -= kMinute;
    TEST_ASSERT_EQUAL(187, run.minutes(now));
    TEST_ASSERT_TRUE(run.load(record));  // if it were switched off by hand now
    TEST_ASSERT_EQUAL(185, record.minutes);
    TEST_ASSERT_TRUE(record.end == BatteryRunRecord::End::Open);
    run.finishEmpty(now);
  }
  BatteryRun afterRestart(store);
  afterRestart.onReading(reading(Source::External, 3500, 20), 1000);
  TEST_ASSERT_TRUE(afterRestart.load(record));
  TEST_ASSERT_EQUAL(187, record.minutes);
  TEST_ASSERT_EQUAL(4100, record.startMv);
  TEST_ASSERT_EQUAL(98, record.startLevel);
  TEST_ASSERT_EQUAL(4100 - 4 * 187, record.endMv);
  TEST_ASSERT_EQUAL(5, record.endLevel);
  TEST_ASSERT_EQUAL_STRING("empty", endName(record.end));
}

void test_short_run_keeps_the_record() {
  MemoryStore store;
  BatteryRun run(store);
  BatteryRunRecord record;
  run.onReading(reading(Source::Battery, 4000), 0);
  run.onReading(reading(Source::Battery, 3900), 10 * kMinute);
  run.onReading(reading(Source::External, 3900), 12 * kMinute);
  TEST_ASSERT_TRUE(run.load(record));
  TEST_ASSERT_EQUAL(12, record.minutes);
  TEST_ASSERT_EQUAL_STRING("cable", endName(record.end));
  // Unplugged to carry it across the room.
  run.onReading(reading(Source::Battery, 3950), 20 * kMinute);
  run.onReading(reading(Source::External, 3950), 22 * kMinute);
  // Switched on again with an empty battery.
  run.onReading(reading(Source::Battery, 3300), 30 * kMinute);
  run.finishEmpty(31 * kMinute);
  TEST_ASSERT_TRUE(run.load(record));
  TEST_ASSERT_EQUAL(12, record.minutes);
}

// Leaves behind a run of 20 minutes, from 4000 to 3900 mV.
void runUntilUnused(MemoryStore& store) {
  BatteryRun run(store);
  run.onReading(reading(Source::Battery, 4000), 0);
  run.onReading(reading(Source::Battery, 3900), 20 * kMinute);
  run.finishUnused(20 * kMinute);
}

void test_run_goes_on_after_an_unused_pause() {
  MemoryStore store;
  runUntilUnused(store);
  BatteryRunRecord record;
  BatteryRun run(store);
  TEST_ASSERT_TRUE(run.load(record));
  TEST_ASSERT_EQUAL_STRING("unused", endName(record.end));
  run.onReading(reading(Source::Battery, 3950), 1000);
  TEST_ASSERT_EQUAL(20, run.minutes(1000));
  run.onReading(reading(Source::Battery, 3300), 1000 + 10 * kMinute);
  run.finishEmpty(1000 + 10 * kMinute);
  TEST_ASSERT_TRUE(run.load(record));
  TEST_ASSERT_EQUAL(30, record.minutes);
  TEST_ASSERT_EQUAL(4000, record.startMv);
  TEST_ASSERT_EQUAL_STRING("empty", endName(record.end));
  // The next run starts from zero.
  run.onReading(reading(Source::External, 4100), 60 * kMinute);
  run.onReading(reading(Source::Battery, 4100), 70 * kMinute);
  TEST_ASSERT_EQUAL(1, run.minutes(71 * kMinute));
}

void test_charging_ends_an_unused_run() {
  MemoryStore store;
  BatteryRunRecord record;
  runUntilUnused(store);
  {
    BatteryRun plugged(store);
    plugged.onReading(reading(Source::External, 3900), 1000);
    plugged.onReading(reading(Source::Battery, 3900), 2000);
    TEST_ASSERT_EQUAL(0, plugged.minutes(2000));
  }
  TEST_ASSERT_TRUE(BatteryRun(store).load(record));
  TEST_ASSERT_EQUAL(20, record.minutes);
  TEST_ASSERT_EQUAL_STRING("cable", endName(record.end));

  runUntilUnused(store);
  BatteryRun charged(store);  // while it was off
  charged.onReading(reading(Source::Battery, 4100), 1000);
  TEST_ASSERT_EQUAL(0, charged.minutes(1000));
  TEST_ASSERT_TRUE(charged.load(record));
  TEST_ASSERT_EQUAL_STRING("cable", endName(record.end));
}

void test_damaged_record() {
  MemoryStore store;
  BatteryRun run(store);
  BatteryRunRecord record;
  store.putString("battery_run", "12 4000 90");
  TEST_ASSERT_FALSE(run.load(record));
  store.putString("battery_run", "12 4000 90 3900 80 other");
  TEST_ASSERT_FALSE(run.load(record));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_display_saves_power_on_battery);
  RUN_TEST(test_display_stays_bright_with_a_cable);
  RUN_TEST(test_screens_can_ask_for_light);
  RUN_TEST(test_touch_that_wakes_presses_nothing);
  RUN_TEST(test_a_resting_finger_keeps_the_display_on);
  RUN_TEST(test_touch_newer_than_the_tick);
  RUN_TEST(test_low_battery_warns_and_wakes);
  RUN_TEST(test_empty_battery);
  RUN_TEST(test_failed_readings_do_not_switch_off);
  RUN_TEST(test_self_test_decides_about_the_display);
  RUN_TEST(test_unused_device_switches_off);
  RUN_TEST(test_cable_keeps_an_unused_device_on);
  RUN_TEST(test_run_until_empty);
  RUN_TEST(test_short_run_keeps_the_record);
  RUN_TEST(test_run_goes_on_after_an_unused_pause);
  RUN_TEST(test_charging_ends_an_unused_run);
  RUN_TEST(test_damaged_record);
  return UNITY_END();
}
