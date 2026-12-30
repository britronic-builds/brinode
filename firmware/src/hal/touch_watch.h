// Watches the touch panel independently of the app loop, for the self-test only.
#pragma once

#include "selftest/tap_quality.h"

namespace lpu {
namespace hal {

// Where the touch controller has a signal line, a task samples it, so that contacts are
// noticed while the app loop is busy. Otherwise only what the app loop sees is counted.
selftest::ContactSource& touchWatch();

// Called by the app loop after it has read the panel.
void touchWatchOnPoll(bool touched);

}  // namespace hal
}  // namespace lpu
