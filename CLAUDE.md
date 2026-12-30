# Working rules for this repository (BriNode)

BriNode is the firmware of the BriTronic project: it controls LEGO trains and models with
an M5Stack. It uses the protocol library BriSignal and the children's programming
BriCode, which live in repositories of their own.

These rules apply to everyone who changes the repository, people and coding agents alike.
Larger pieces of work are cut into work packages (`docs/roadmap.md`); one session
implements exactly one package.

## Read first

1. This file.
2. Your work package `docs/workpackages/WP-*.md`, if there is one: goal, scope,
   acceptance.
3. `docs/architecture.md`: layers and dependency rules.
4. Only the further documents your task names.

## Ground rules

- **Keep to the scope.** Build only what the task says. If you notice something outside
  it, note it in `docs/STATUS.md` under "Observations" instead of building it.
- **Do not change contracts silently.** `docs/device-api.md`, the public API of BriSignal
  and the contracts of BriCode (`spec/`: program format, device manifest, runtime API)
  are contracts. The contracts of BriCode are only changed there. A change needs an entry
  in `docs/decisions.md` and the update of all affected documents in the same commit.
- **Assume that no hardware is available.**
  - Logic belongs into hardware-independent code with host tests (`pio test -e native`).
  - Hardware-related code has to **compile** for all target boards (`pio run`).
  - What can only be checked on a real device becomes a step of a hardware check
    (`firmware/README.md`). Never claim that something was tested on a device unless a
    report of such a check shows it.
- **Automate the hardware acceptance.** A person should check as little as possible by
  hand. Every change that needs a device adds steps to a self-test that runs the steps
  itself, evaluates them itself (for example: the motor current rises, the hub answers)
  and prints `PASS`/`FAIL` per step – on serial, on the display and in `/diag`. By hand
  only what a person has to see or do stays (switch a device on, "does the train
  drive?"), as a yes/no question on the display.
- **Protection that a real device needed stays.** Emergency stop, stopping motors when a
  connection is lost, the memory placement (PSRAM, IRAM) and the watchdog-related code
  were found on hardware. Check `docs/decisions.md` and `docs/STATUS.md` before removing
  something that looks unlikely.
- **Prove protocol knowledge.** Byte values of the LEGO protocol come from the official
  documentation (see `docs/research.md`), not from memory. State the section number as a
  comment in the code. Never hard-wire port numbers; read them from the "Hub Attached
  I/O" messages of the hub.
- **Generated copies.** `firmware/data/www` and `firmware/lib/bricode` are copies from
  BriCode (`firmware/scripts/update_web.py`, `update_engine.py`). Do not edit them here.
- **Third-party code.** Legoino (MIT) may be used as a reference and copied with
  attribution. `rbel12b/Lpf2` is AGPL-3.0: reading is fine, copying code is not.
- **No personal data.** No real names, e-mail addresses, Bluetooth or MAC addresses, host
  names, network names, passwords or paths of a developer machine in code, tests,
  fixtures or documentation. `firmware/secrets.ini` is never committed.

## Conventions

| Topic | Rule |
|---|---|
| Language | English everywhere: code, comments, documentation, commit messages. Texts on the display and in the parent area in German and English; the children's surface as free of text as possible. |
| Build | PlatformIO, framework Arduino (ESP32). |
| C++ | C++17, no exceptions, no RTTI, no dynamic allocation in callbacks/ISRs. No `delay()` in library or engine code. |
| Code style | As clean as possible: no fallbacks for cases that are very unlikely and make the code complicated. Explain what is not obvious in a comment. |
| Formatting | `clang-format` (configuration in the repository). |
| Tests | Unity (PlatformIO `native` and `native-ui`) for C++, `unittest` for the scripts. |
| Branches | `wp/<number>-<short-name>`, one pull request per work package. |
| Commits | Imperative, prefixed with the area: `lego: repeat a stop until the hub confirms it`. |

## Before a pull request

1. All acceptance criteria are met, tests and builds are green.
2. `docs/STATUS.md` is updated: state, what was delivered, what stayed open, which
   hardware checks are still to be run.
3. Documents that the change makes outdated are corrected in the same pull request.
4. The description says what was built, what was tested (and how), and what was **not**
   tested.
