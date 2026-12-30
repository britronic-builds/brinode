#include "selftest/self_test.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace lpu {
namespace selftest {

namespace {
constexpr char kTag[] = "selftest";
}

const char* statusName(Status status) {
  switch (status) {
    case Status::Running:
      return "OPEN";
    case Status::Pass:
      return "PASS";
    case Status::Fail:
      return "FAIL";
    case Status::Skip:
      return "SKIP";
  }
  return "?";
}

void Step::setDetail(const char* format, ...) {
  va_list args;
  va_start(args, format);
  vsnprintf(detail_, sizeof(detail_), format, args);
  va_end(args);
}

Status CheckStep::begin(Prompt&, uint32_t) { return check_(*this); }
Status CheckStep::poll(Prompt&, uint32_t) { return Status::Fail; }

Status TouchTargetStep::begin(Prompt& prompt, uint32_t) {
  misses_ = 0;
  if (!prompt.hasTouch()) {
    setDetail("no touch panel");
    return Status::Skip;
  }
  Point stale;
  prompt.takeTouch(stale);  // a touch from the previous step does not count
  prompt.showTarget(target_);
  return Status::Running;
}

Status TouchTargetStep::poll(Prompt& prompt, uint32_t) {
  Point point;
  if (!prompt.takeTouch(point)) return Status::Running;
  const bool hit = target_.contains(point.x, point.y);
  setDetail("touched %d,%d target %d,%d %dx%d misses %d", point.x, point.y, target_.x, target_.y,
            target_.w, target_.h, hit ? misses_ : misses_ + 1);
  if (hit) return Status::Pass;
  LOG_I(kTag, "MISS %s: %s", id(), detail());
  return ++misses_ > kMaxMisses ? Status::Fail : Status::Running;
}

Status QuestionStep::begin(Prompt& prompt, uint32_t) {
  prompt.takeAnswer();
  prompt.showQuestion(question_);
  return Status::Running;
}

Status QuestionStep::poll(Prompt& prompt, uint32_t) {
  switch (prompt.takeAnswer()) {
    case Answer::Yes:
      setDetail("answered yes");
      return Status::Pass;
    case Answer::No:
      setDetail("answered no");
      return Status::Fail;
    case Answer::None:
      break;
  }
  return Status::Running;
}

Runner::Runner(const Suite* suites, size_t suiteCount, Prompt& prompt)
    : suites_(suites), suiteCount_(suiteCount), prompt_(prompt) {}

size_t Runner::findSuite(const char* name) const {
  size_t index = 0;
  while (index < suiteCount_ && strcmp(suites_[index].name, name) != 0) ++index;
  return index;
}

void Runner::start(uint32_t nowMs, const RunOptions& options) {
  if (options.suite >= suiteCount_) return;
  if (running_ && stepActive_) steps_[current_]->end();
  options_ = options;
  const Suite& suite = suites_[options.suite];
  steps_ = suite.steps;
  count_ = suite.count < kMaxSteps ? suite.count : kMaxSteps;
  for (Status& status : status_) status = Status::Running;
  current_ = 0;
  passCount_ = failCount_ = skipCount_ = 0;
  running_ = true;
  finished_ = false;
  stepActive_ = false;
  abortRequested_ = false;
  stepStartMs_ = nowMs;
  LOG_I(kTag, "START %s, %u steps", suite.name, static_cast<unsigned>(count_));
}

bool Runner::isSkipped(const Step& step) const {
  const size_t length = strcspn(step.id(), "-");
  for (const char* group = options_.skipGroups; *group;) {
    const size_t groupLength = strcspn(group, ",");
    if (groupLength == length && strncmp(group, step.id(), length) == 0) return true;
    group += groupLength;
    if (*group == ',') ++group;
  }
  return false;
}

void Runner::beginStep(uint32_t nowMs) {
  Step& step = *steps_[current_];
  step.setDetail("%s", "");
  stepStartMs_ = nowMs;
  const bool skipped = isSkipped(step);
  if (skipped || (options_.skipManual && step.needsPerson())) {
    step.setDetail(skipped ? "passed before" : "needs a person");
    finishStep(Status::Skip);
    return;
  }
  stepActive_ = true;
  const Status status = step.begin(prompt_, nowMs);
  if (status != Status::Running) {
    finishStep(status);
  } else {
    LOG_I(kTag, "WAIT %s", step.id());
  }
}

void Runner::finishStep(Status status) {
  Step& step = *steps_[current_];
  status_[current_] = status;
  if (stepActive_) step.end();
  stepActive_ = false;
  if (status == Status::Pass) ++passCount_;
  if (status == Status::Fail) ++failCount_;
  if (status == Status::Skip) ++skipCount_;
  if (status == Status::Fail) {
    LOG_E(kTag, "FAIL %s: %s", step.id(), step.detail());
  } else {
    LOG_I(kTag, "%s %s: %s", statusName(status), step.id(), step.detail());
  }
  prompt_.clear();
  ++current_;
}

void Runner::abortSteps() {
  abortRequested_ = false;
  for (bool first = true; current_ < count_; first = false) {
    steps_[current_]->setDetail(first ? "stopped by a person" : "run was stopped");
    finishStep(first ? Status::Fail : Status::Skip);
  }
}

void Runner::tick(uint32_t nowMs) {
  if (!running_) return;
  if (abortRequested_) abortSteps();
  if (current_ >= count_) {
    running_ = false;
    finished_ = true;
    LOG_I(kTag, "RESULT %s pass=%u fail=%u skip=%u", passed() ? "PASS" : "FAIL",
          static_cast<unsigned>(passCount_), static_cast<unsigned>(failCount_),
          static_cast<unsigned>(skipCount_));
    return;
  }
  if (!stepActive_) {
    beginStep(nowMs);  // one step per tick keeps the display responsive
    return;
  }
  Step& step = *steps_[current_];
  Status status = step.poll(prompt_, nowMs);
  if (status == Status::Running && nowMs - stepStartMs_ >= step.timeoutMs()) {
    if (step.detail()[0] == '\0') step.setDetail("timeout");
    if (step.needsPerson()) options_.skipManual = true;  // nobody there, do not wait again
    status = Status::Fail;
  }
  if (status != Status::Running) finishStep(status);
}

size_t Runner::report(char* out, size_t outSize) const {
  if (outSize == 0) return 0;
  size_t used = 0;
  out[0] = '\0';
  auto append = [&](int length) {
    if (length < 0) return;
    used += static_cast<size_t>(length);
    if (used >= outSize) used = outSize - 1;
  };
  for (size_t i = 0; i < count_; ++i) {
    append(snprintf(out + used, outSize - used, "%s %s: %s\n", statusName(status_[i]),
                    steps_[i]->id(), status_[i] == Status::Running ? "" : steps_[i]->detail()));
  }
  append(snprintf(out + used, outSize - used, "RESULT %s pass=%u fail=%u skip=%u\n",
                  !finished_ ? "OPEN"
                  : passed() ? "PASS"
                             : "FAIL",
                  static_cast<unsigned>(passCount_), static_cast<unsigned>(failCount_),
                  static_cast<unsigned>(skipCount_)));
  return used;
}

}  // namespace selftest
}  // namespace lpu
