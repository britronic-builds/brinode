# Status

What is built, what was confirmed on real hardware and what is still open. The hardware
runs below took place before this repository was started, so they have a number instead of a
commit.

## State

| Area | State | Open |
|---|---|---|
| Protocol library (BriSignal, WP-01 to WP-03) | done, confirmed on hardware | A second hub was only tested on the host |
| Firmware skeleton, Wi-Fi, update, log, diagnostics (WP-10, WP-11) | done, confirmed on hardware | – |
| Pairing and testing on the display, remote control drives the train (WP-12, WP-13) | done, confirmed on hardware | Colour sensor 88007 and LED light 88005 only in host tests, no such devices at hand |
| Touch (WP-14) | done, confirmed on hardware | – |
| Trying out from the tablet, level 0 (WP-24) | done, confirmed on hardware | A tablet that drops out of the Wi-Fi without signing off |
| Picture chain, level 1, programs on the display (WP-25, WP-33) | done, confirmed on hardware | – |
| When-then, level 2, with the buttons of the remote control (WP-30) | done, confirmed on hardware | – |
| Train sounds (WP-27), pictures to tap (WP-29), built-in LEDs (WP-26) | done, confirmed on hardware | Power consumption of the LEDs |
| Setting up from the tablet, child lock (WP-28) | done, used on hardware | No automatic check of the page on a real tablet |
| Page on the home screen (E47) | done | By hand on Android and iPad: is the address bar gone, are picture and name right? |
| Minimum times (E48), recording (E58), driving by hand from the programs (E61) | done, used on hardware | During playback the train drives a little further than by hand, cause open |
| Saving power (WP-44) | done, confirmed on hardware in part | Repeat `current-ports` and `wake-touch` without the cable; switching off after 15 min; real run time |
| Web installer (WP-51) | built: workflow *Release files*, page on the web site, Wi-Fi over USB, license file (E66) | Install on a Core2 and a CoreS3 through the browser, and choose the Wi-Fi there (E65) |
| Several M5Stacks (WP-45, WP-46) | written out, not started | Needs a second M5Stack |
| Rest of WP-21 to WP-23, modules (WP-40 to WP-43), Base X (WP-48, WP-49) | not started | |

"Confirmed on hardware" always means: on one Core2 for AWS with one train hub (88009)
with train motor and one remote control (88010). The builds for CoreS3 and Core Basic
only prove that the firmware compiles; nothing was run on those boards.

## Hardware runs

The acceptance commands are described in [firmware/README.md](../firmware/README.md).
Each prints one line `… PASS` or `… FAIL`.

| Run | Date | Result |
|---|---|---|
| 3 | 2026-12-30 | `hwcheck-play` 11 of 11 PASS with a connected remote control, also the step `remote-button`: the button A+ started the program. |
| 2 | 2026-12-30 | `hwcheck-auto` 25 PASS, `hwcheck-net-web-files` PASS, `hwcheck-sound-auto` 4 PASS, `hwcheck-play` 10 of 10 PASS (stop after 390 to 570 ms, lowest free memory 49 kB), `hwcheck-leds` 3 of 3 PASS, `hwcheck-power` 8 of 8 PASS with two steps that say nothing (see below). Free IRAM 2116 bytes. |
| 1 | 2026-12-30 | `hwcheck-auto` 25 PASS, `hwcheck-net-web-files`, `hwcheck-sound-auto` and `hwcheck-leds-auto` PASS, without a connected train. Loading the page with 6 connections: 1.2 s, at least 33.5 kB free. |

After run 1 followed a finer log of the loop stages and the rename to BriNode with BriSignal
and BriCode. That state passed a driving test with the horn by hand. This repository
builds for Core2, CoreS3 and Core Basic (2116 bytes of IRAM free on the Core2), but has **not**
run on a device yet.

Saving power, from run 2: the cable was plugged in again during `current-ports`, so
that step and `wake-touch` are not valid. Valid are the battery currents with a bright,
dimmed and dark display: 95, 81 and 72 mA, extrapolated 5.2, 6.1 and 6.9 h with 500 mAh
without a driving train. Checked by hand and reported as fine: horn without the cable
with a dark display, "boarding" with a dark display.

Values that are estimated or chosen, not measured: warning from 3.5 V, switching off from
3.3 V, 30 s and 60 s until the display is dark, switching off after 15 min without use
and after 60 min with a tablet (E57), speeds 30/60/90 (E40).

Switching off together with train and remote control (E68, commit 4257648, 2026-12-31):
checked by hand on the Core2 and reported as fine. Holding the power button for a second,
on battery and with the cable, switches all three off; both devices connect again by
themselves afterwards; the Core2 stays off when the button is held for 4 s and stays on
when it is held for 2 to 3 s while switching it on. Not checked: the same after 15 min
without use and with an empty battery. The time in the log line `BUTTON hubs off after … ms`
has not been read yet.

## Limits to keep in mind

- **Instruction RAM (IRAM).** With Wi-Fi, Bluetooth and PSRAM only 2116 bytes are free on
  the Core2. New drivers with interrupt code can exceed it; then further parts of the C
  library have to move (`firmware/scripts/linker_script.py`, E25).
  `M5.Power.powerOff()` alone costs almost 2 kB.
- **Internal RAM.** The lowest free value while loading the page was about 15 kB with 12
  connections. Buffers belong into PSRAM (`core/large_buffer.h`, E27, E41).
- **Core Basic** has no PSRAM. With Wi-Fi and Bluetooth its internal RAM is probably not
  enough; only the build is checked.
- **A new file system image deletes the stored programs** (`hwcheck-net-web-files`,
  `uploadfs`). Pairings and settings are in the NVS and stay (E29).
- **Updates are slower with Bluetooth connected**, because the power saving of Wi-Fi has
  to stay on.

## Observations

Things that sessions noticed outside their task and that are still open.

### Firmware

- The app loop stalled three times for 1.2 to 1.3 s while playing on battery (2026-12-30).
  Cause: `synth::sine()` kept its table as a static variable inside the function, for which
  the compiler takes a mutex at every call. Fixed and confirmed on the Core2:
  the sound takes at most 10 ms per pass instead of 50 to 69 ms for the horn alone, and the
  longest pause in about three minutes of driving was 173 ms. That one came from storing a
  program in the flash (153 ms, others 77 to 83 ms), during which the app loop waits. If a
  longer pause shows up, the lines `PAUSE` and `slow:` of the log name the part of the loop
  and the call.
- Starting the Bluetooth search blocks the app loop for about 50 ms. The call waits for
  the Bluetooth stack and would have to change in the library.
- If the light blinks while driving, a motor command, also a stop, can wait up to about
  100 ms for the answer to the last colour (E49). For that the library would have to send
  commands for different ports without waiting for the other's answer.
- A program with a row that begins with a button never ends by itself. As long as the
  train is connected it counts as use (E57), so the device does not switch itself off.
- Storing a program stopped the app loop for 105 to 244 ms, and 3 ticks were lost once
  (run 3). With a driving train that can shift the timing of a program a little.
- After a restart the device knows motor and light of a train only once it is connected.
  Until then the manifest shows only its colour, as not reachable.
- If the tablet sets the colour of the train, it no longer matches the remote control
  until the remote control sets its colours again.
- While a remembered device is switched off, the search continues permanently (5 s
  search, up to 15 s pause). Whether that noticeably loads Wi-Fi or battery is not
  measured.
- The device does not change the access point while running. If the Core2 rides in the
  train, it stays at the previous access point until the connection breaks.
- The language (de/en) can be switched on the display but is not stored.
- Without touch (Core Basic) no Wi-Fi password can be entered; the device then works as
  an access point.
- `/diag` does not show the connected BLE devices yet.
- The battery level of the train hub warns nobody yet.
- That a program runs is shown on the display only on the screen "Programs".
- Only one finger is evaluated. If the thumb rests on the display while holding the
  device, a second finger probably does not count.
- New screens that refresh themselves have to ask `isTouched()` first
  (`ui/touch_input.h`), otherwise a tap gets lost while the list is rebuilt.

- If the device goes off without warning, hub and remote control connect to each other. The
  protocol connects them by themselves only if their network IDs are equal (LWP 6.3, hub
  property `0x0C`). Giving the hub another ID could prevent that; whether the devices accept it,
  and whether both green buttons still pair them, is only known after a trial.

### Third-party code

- AsyncTCP 3.6.1 (also 3.5.0) can close a healthy connection under load, because the
  receive timeout compares two timestamps from different tasks. For uploads the timeout
  is therefore off and replaced by TCP keep-alive.
- ArduinoOTA checks the password in the app loop, also a wrong one; the interface stalls
  briefly meanwhile.
- ESPAsyncWebServer and AsyncTCP are under LGPL 3.0.
- BriSignal puts its headers under general paths (`devices/Device.h`, `hub/Hub.h`). On
  Windows and macOS that collided with a header of ours; every build now fails on paths
  that are equal ignoring case (`firmware/scripts/include_check.py`). A prefix in the
  library would be cleaner but is a change of its contract.

### Ideas

- A number or a second lock if holding the lock for 3 seconds does not keep children out.
- Changing Wi-Fi and device name from the tablet, at least in the device's own access
  point for the first setup.
- Lowering the CPU clock while the display is off. Try only with a device: the change
  switches the clock source while Wi-Fi and Bluetooth run.
- A step of 10 % of the remote control is probably too little for starting: the train
  motor may only run from 20 or 30 %. Not measured; the step can be set per remote
  control.
