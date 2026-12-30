#include <Arduino.h>

#include "app.h"

static_assert(__cplusplus == 201703L, "The project is C++17, see scripts/pre_build.py");

// LVGL renders on the stack of the loop task; the default of 8 kB is tight. Measured on the
// Core2: 4.3 kB in use during the self-test, whose step "stacks" watches the reserve. Loading a
// program may take 5 kB on its own, as estimated in docs/STATUS.md of BriCode.
SET_LOOP_TASK_STACK_SIZE(12 * 1024);

namespace {
lpu::App app;
}

void setup() { app.begin(); }

void loop() { app.loop(); }
