// The engine: loads a manifest and a program and executes it.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model.h"
#include "types.h"

namespace bricode {

// Not safe for use from several tasks or from interrupts: call everything from one loop.
class Engine {
 public:
  // The memory holds manifest and program and has to live as long as the engine. How much is
  // needed depends on both; memoryUsed() tells.
  Engine(Host& host, void* memory, size_t size);
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Both check first. If the document is rejected, everything stays as it was and a running
  // program goes on. Otherwise a running program is stopped. The JSON text is not needed
  // afterwards. Only these two allocate memory, and give it back before they return.
  //
  // A new manifest also drops the program and what the sensors reported before.
  LoadResult setManifest(const char* json, size_t length);
  LoadResult load(const char* json, size_t length);

  // Starts from the beginning at the next tick; a running program is stopped first. Does
  // nothing if no program is loaded.
  void start();
  // Ends all rules and puts every actuator into its safe state, also if nothing runs.
  void stop();
  // Call often, at least every 10 to 20 ms. `nowMs` may overflow.
  void tick(uint32_t nowMs);
  // Takes note of an event; rules react in the next tick. Unknown names are ignored. At most
  // kMaxPendingEvents changes per tick start rules, further ones only update the sensor state.
  void notify(const Event& event);
  // Carries out an action at once, also while a program runs. Values may be symbols; they
  // are checked like those of a program. Failed: the host could not do it.
  ErrorCode perform(const Action& action);

  RunState runState() const { return RunState(*this); }

  // Bytes used by manifest and program, including up to 15 bytes for alignment.
  size_t memoryUsed() const;

  static constexpr uint8_t kMaxPendingEvents = 16;

 private:
  friend class RunState;

  void halt();
  void cancelStart();
  void begin(uint8_t rule);
  void run(uint8_t rule);
  bool nextPass(detail::RuleState& state);
  bool mustHold(uint8_t rule, const detail::Step* next) const;
  void hold(uint8_t rule, uint16_t number);
  void release(uint8_t rule);
  void handle(const detail::Signal& signal);
  void apply(const detail::Signal& signal);
  uint16_t endingEvent(const detail::Step& step) const;
  bool matches(detail::TriggerType type, uint8_t device, uint16_t index,
               const detail::Signal& signal) const;
  void enqueue(const detail::Signal& signal);
  void dropEvents();
  void finishIfDone();
  bool execute(const detail::Step& step, const int32_t* args, uint8_t rule, uint16_t number);
  bool deliver(const detail::Step& step, const int32_t* args);
  void succeeded(uint8_t device, uint32_t generation);
  void clearFailure(uint8_t device);
  void publish();
  uint16_t activeStep(uint8_t rule) const;
  StepPath pathOf(uint8_t rule, uint16_t step) const;

  Host& host_;
  uint8_t* memory_;
  size_t size_;
  size_t padding_;
  size_t manifestEnd_ = 0;
  size_t programEnd_ = 0;
  detail::Manifest manifest_;
  detail::Program program_;

  uint32_t now_ = 0;
  uint32_t generation_ = 0;  // changes with every start and stop
  detail::Signal events_[kMaxPendingEvents];
  uint8_t firstEvent_ = 0;
  uint8_t eventCount_ = 0;
  uint8_t depth_ = 0;  // > 0 while the engine or a callback is working
  bool running_ = false;
  bool startPending_ = false;
  bool halting_ = false;
  bool missedEvents_ = false;
  bool changed_ = false;
};

}  // namespace bricode
