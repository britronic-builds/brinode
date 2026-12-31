# Firmware

PlatformIO project (Arduino framework) for M5Stack Core2 and CoreS3. The Core Basic is
optional: it has no touch and is operated with its three buttons.

## Build

Install [PlatformIO](https://platformio.org/install/cli) (or
`pip install -r requirements.txt`), then in this directory:

| Command | Purpose |
|---|---|
| `pio run` | Build for all target boards |
| `pio run -e core2` | Build for one board: `core2`, `cores3`, `core-basic` |
| `pio test -e native` | Host tests of the hardware-independent libraries |
| `pio test -e native-ui` | Host tests of the screens, rendered by LVGL into memory |
| `pio run -e core2 -t buildfs` | Build the file system image (`data/`) |
| `python -m unittest discover scripts` | Tests of the host scripts |

**LEGO library.** `platformio.ini` pins [BriSignal](https://github.com/britronic-builds/brisignal)
to a commit, and PlatformIO downloads it with Git, also for `native`.

The host tests need GCC or Clang on the PC. With `LPU_SCREENSHOT_DIR=<directory>`,
`native-ui` writes every screen as an image (PPM).

## Flash and check

Connect the board by USB, then:

```
pio run -e core2 -t upload     # flash
pio run -e core2 -t hwcheck      # guided self-test, ends with HARDWARE CHECK PASS or FAIL
pio run -e core2 -t hwcheck-net  # updates and logs over Wi-Fi, ends with NETWORK CHECK PASS or FAIL
pio run -e core2 -t hwcheck-lego      # train and remote control, ends with LEGO CHECK PASS or FAIL
pio run -e core2 -t hwcheck-lego-net  # updates while both are connected, LEGO NETWORK CHECK …
pio run -e core2 -t hwcheck-remote    # the remote control drives the train, REMOTE CHECK …
pio run -e core2 -t hwcheck-remote-restart  # both come back after a restart, REMOTE RESTART CHECK …
pio run -e core2 -t hwcheck-play      # the PC drives the train like a tablet, PLAY CHECK …
pio run -e core2 -t hwcheck-touch     # counts lost taps, ends with TOUCH CHECK PASS or FAIL
pio run -e core2 -t hwcheck-sound     # horn and driving noise, ends with SOUND CHECK PASS or FAIL
pio run -e core2 -t hwcheck-power     # cable detection and current, ends with POWER CHECK PASS or FAIL
pio run -e core2 -t hwcheck-power-runtime  # how long the battery lasted, after it ran empty
pio run -e core2 -t hwcheck-leds      # built-in lamps, ends with LEDS CHECK PASS or FAIL
pio device monitor             # serial log, 115200 baud
```

All print `PASS` or `FAIL` for every step and end after at most 7.5 minutes. The first build takes
several minutes; run `pio run -e core2` and `pio run -e core2-ota` once
beforehand. `hwcheck` needs USB:

1. Compares version and commit on the device with your sources and checks the log format.
2. Waits until the device is in your Wi-Fi network, then asks for it as the web installer does. The first time, choose it on the
   display: hold the lock for three seconds, then *Optionen* → *WLAN* → *Netz wählen*.
3. Creates `secrets.ini` with name and update password of the device (see below).
4. Starts the self-test on the device. The display asks for one look at the picture and
   seven taps; everything else is judged automatically. The first question waits five
   minutes for you. `-t hwcheck-auto` leaves the manual steps out.

`hwcheck-net` needs only Wi-Fi and `secrets.ini`. It checks `<name>.local`, `/diag`,
Telnet, a rejected wrong password, an update by browser upload and one by espota, and that
a firmware that fails on purpose is replaced by the previous one. The file system image is
installed only if the device has none yet. Single steps have their own targets, for example
`-t hwcheck-net-browser-update`; `pio run -e core2 --list-targets` shows them all. Each
stays below eight minutes, even if an update fails; build `core2-ota` once beforehand,
because the espota step otherwise compiles it.

`hwcheck-lego` needs USB, a train hub with motor, a remote control and about three minutes of
a person. The display says what to do; the device judges the rest by the motor current and the
messages of the devices:

| Group | What the person does | What is judged |
|---|---|---|
| `connect` | Switch on both (green button) | Found, connected, motor recognized, free memory |
| `motor` | Hold the train, confirm. At the end: did the wheels turn as asked? | Current rises and falls for forwards, backwards, change of speed, emergency stop |
| `light` | Answer: hub green, remote control red? | – |
| `keys` | Press the seven buttons as shown | Right button reported, pressed and released |
| `touch` | Tap four squares, best with the finger of a child | Hits at the places of the buttons of the hub test |
| `off` | Switch the hub on again when asked | Loss is noticed, hub and motor come back by themselves |

`-t hwcheck-lego-open` leaves out the groups that have passed before, whatever the firmware was;
delete `.pio/hwcheck/lego-passed.json` to start over.

`hwcheck-remote` needs the same. The person holds the train and presses the buttons that the display
shows, 22 times with the default settings; the device judges by the speed and the motor current:

| Group | Button | What is judged |
|---|---|---|
| `connect`, `hold` | – | As above; both run every time |
| `plus` | 5 x plus | 50 %, the current rises |
| `minus` | 5 x minus, twice | From 50 % to a standstill; from there to -50 % |
| `wheels` | Question | Did the wheels turn forwards, then backwards? |
| `red`, `green` | Once each | Standstill within 1.5 s |
| `limit` | 5 x plus | Stays at a top speed of 30 %; the current rises once the limit is gone |
| `color` | Question | Same color on train and remote control |

A wrong button or one press too many starts a step again, up to three times. `-t hwcheck-remote-open`
leaves out the groups that have passed before (`.pio/hwcheck/remote-passed.json`).

`hwcheck-remote-restart` restarts the device. Train and remote control, which must have been
connected before, have to come back without a touch, with assignment and top speed as before. After
40 seconds the display asks for their green buttons, because they switch themselves off after a while;
the result says so.

`hwcheck-play` needs USB, Wi-Fi and a train that is paired already, but no remote control; with one connected there is one step more. The person
holds the train and confirms. Then the PC takes the place of a tablet: it starts the motor over the
WebSocket `/ws` and stops it, a second time it just closes the connection, and a third time it sends
a program that stops the motor at its end. For the fourth time it only stores that program (`hwcheck`,
deleted afterwards), and the device starts it by itself. The device judges all of them by the motor current.
If a remote control is connected, the PC then sends a program whose row begins with its button A+, and
the display asks to press it (step `remote-button`, otherwise `SKIP`).
At the end the display shows people who want to get on the train: tap the picture once.

`hwcheck-lego-net` needs USB, Wi-Fi and `secrets.ini`. Before each step it waits until train and
remote control are connected:

| Step (`-t hwcheck-lego-net-…`) | Purpose |
|---|---|
| `motor-stop` | Starts the motor (hold the train and confirm), then an update that is given up halfway: the motor must stop, the firmware stays |
| `browser-update`, `espota-update`, `rollback` | The steps of `hwcheck-net` while both are connected |

`hwcheck-touch` needs USB and two minutes of a person, who taps 30 times at rest and 30 times while
the device searches for LEGO devices. The device compares the signal of the touch controller with
what the user interface made of it: lost taps, taps taken for scrolling, time until the button
reacts, longest pause of the app loop. `-t hwcheck-touch-open` leaves out what has passed with the
same firmware. `-t hwcheck-touch-battery` does it without the cable and reads the result over Wi-Fi;
it only records the numbers. The file name contains the commit, to compare different firmware.

`hwcheck-sound` needs USB and one minute of a person, but no train. The device plays the horn and a
ride and checks that the output takes them in real time and without gaps; then the display asks
whether it sounded right. `-t hwcheck-sound-auto` leaves out the questions.

`hwcheck-power` needs USB, Wi-Fi and two minutes of a person, who pulls out the cable, taps once when
the display is dark, and plugs the cable in again. The device judges whether it notices the cable, and
measures the current from the battery with a bright, dim and dark display. For
`hwcheck-power-runtime`, first charge the device, pull out the cable and use it until its battery is
empty. If it switches itself off before, because nobody used it, switch it on again without the cable:
the time adds up. Then plug it in, without installing anything new, and run the check: it shows how long that took.
`hwcheck-leds` is the same for the built-in lamps: colors, a running light and a rainbow, and the question
whether both sides looked right. No train is needed.

Everything is also written to `.pio/hwcheck/`, together with the log of the device. After a
failure its last lines are shown as well. A signal weaker than -80 dBm causes a warning:
updates are then slow or fail.

If several serial ports exist, add `--upload-port <port>`. Close the serial monitor first.
The PC must be in the same network, and its firewall must let Python accept connections:
with espota the device connects back to the PC.

Without a PC: hold the lock on the display for three seconds, then tap *Optionen* → *Selbsttest* or *LEGO-Test*. The report of the last run also
appears on `/diag` until the next restart. Serial commands for any terminal: `info`, `battery` (last run on battery), `network`,
`lego` (state of the LEGO devices), `restart`, `selftest`, `selftest auto` (without manual steps),
`selftest lego`, `selftest lego skip motor,keys` (without these groups), `selftest touch-quality`, and `credentials`, which
prints the update password.

The first flash replaces the partition table, so anything stored on the board is lost.
CI builds are attached to each workflow run; write them with
`esptool.py write_flash 0x1000 bootloader.bin 0x8000 partitions.bin 0x10000 firmware-<board>.bin`
(CoreS3: bootloader at `0x0`).

## Files of a release

*Actions → Release files → Run workflow* builds the firmware of an existing release for
Core2 and CoreS3 and attaches the files to it. The build runs on GitHub, without any
`secrets.ini`. `manifest-<board>.json` names the files and their addresses for
[ESP Web Tools](https://esphome.github.io/esp-web-tools/), the web installer on
<https://britronic.com>. `third-party-licenses.txt` holds the licenses of everything
linked into the images and has to accompany them wherever they are offered. To write them by hand (CoreS3: bootloader at `0x0`):

```
esptool.py write_flash 0x1000 bootloader-core2.bin 0x8000 partitions-core2.bin 0xe000 boot_app0-core2.bin 0x10000 firmware-core2.bin 0xc10000 littlefs-core2.bin
```

This replaces the programs stored on the device. Wi-Fi access and pairings stay unless the
flash is erased first.

## Installing a change

| Way | How | When |
|---|---|---|
| USB | `pio run -e core2 -t upload` | First time, or if the device is no longer reachable |
| Wi-Fi from PlatformIO (espota) | `pio run -e core2-ota -t upload` | Everyday development |
| Browser | `http://<name>.local/update`, user `admin` | Without PlatformIO, e.g. a CI build `firmware-core2.bin` |

**Access.** Name, address and update password are on the display under *Optionen* →
*WLAN*. The device creates the passwords itself at its first start; they are not in the
repository. PlatformIO reads them from `secrets.ini`, which Git ignores: `hwcheck` creates
it, or copy `secrets.example.ini` and fill it in.

A device that never got a name by hand is called `brinode-xxxx`. If its firmware is older
than the rename to BriNode, the update changes the name from `legopowerup-xxxx`: change
`device_name` in an existing `secrets.ini`, the passwords stay.

**File system.** `pio run -e core2-ota -t uploadfs`, or `littlefs-core2.bin` on the same
browser page. This replaces everything stored in the file system. Wi-Fi access and
passwords are stored elsewhere and stay.

**If a new firmware does not work,** the device goes back to the previous one by itself: when
the new one crashes at the start, or is not back in the network within two minutes. It is
kept after ten seconds in the network. Do not switch off in between. `/diag` shows the
result under *app slot*. An update by USB has no such safety net.

**While an update runs,** programs and motors are stopped, no motor can be started, and the
display shows the progress. The update begins only after the hubs have confirmed the stop, or after
1.5 seconds. LEGO devices stay connected until the restart; afterwards they are searched and
connected again. An update that stops for 20 seconds or takes longer than five minutes is given up,
and the device goes on as before.

**Wi-Fi over USB.** The web installer offers to choose the Wi-Fi right after installing. The device
answers it on the serial port with [Improv](https://www.improv-wifi.com/serial/) (`lib/net/src/net/improv.h`).
Name and password go from the browser through the cable to the device, not over the internet.

**Without a known network** the device opens its own: name and password are on the
display, the address is `http://192.168.4.1/diag`. It looks for the known network again
every minute, as long as nobody is connected.

## Sounds

Boards with PSRAM and a speaker (Core2, CoreS3) sound like a diesel train: starting, running and
squealing brakes follow the motor, whoever drives it, and stop a few seconds after the train. Tablets
get tiles for horn and bell, also for programs. An emergency stop ends these at once, but the brakes
are still heard; an update is quiet. All sounds are calculated on the device (`lib/sound`), there
are no recordings. With `LPU_SOUND_DIR=<directory>`, the host test `test_sound` writes them as WAV
files.

## Built-in lamps

The Core2 for AWS has five lamps on each side; an M5GO Bottom2 brings them to the other Core2. Tablets get
tiles for colors, blinking, pulsing, a running light and a rainbow, also for programs, as soon as there
is a train. Stop ends the movement, the light stays on. The firmware cannot tell whether the lamps are
there, so every Core2 offers them. The 5 V supply is only on while they shine, and they never get
brighter than a quarter (`kLedLimit` in `lib/leds`).

## Remote control and remembered devices

Hubs and remote controls that were connected once are remembered and connected again as soon as they
are switched on. The home screen shows how many are there (`1/2` next to the Bluetooth symbol). A new
remote control operates the first motor with its side A and the next motor or light with side B:
plus and minus change the speed by 10 %, red stops, green stops everything. Remote control and hub
shine in the same color.

*Geräte* → pen: name, picture, top speed of each motor, what each side operates, step size, whether
the green button stops everything, and forgetting the device. If the remote control disappears, the
motors it has set stop.

If the device goes off without warning, hub and remote control connect to each other and cannot be found
any more. Switch both off, switch the train on, wait until it is connected, then the remote control. To
avoid that, hold the power button for a second: the device then switches both off before itself. To drive
with the remote control alone, switch both on again while the device is off.

## On battery

Without a touch the display gets dim after 30 seconds and turns off after a minute; train and remote
control go on. The touch that wakes it presses nothing. The screens with stop buttons only get dim. With
the cable plugged in the display always stays on.

A small red battery in the corner means: charge soon (below 3.5 V). At 3.3 V the motors stop, a big red
battery appears, and the device switches itself off after ten seconds, unless the cable is plugged in.
It also switches itself off after 15 minutes without use, or 60 while a tablet has the page open.
The Core Basic cannot tell whether it runs on battery, so nothing of this happens there.

On boards with AXP192 (Core2 for AWS, Core2 v1.0) the ports have no 5 V, to save power. A driver that
needs them calls `hal::setPortSupply(true)`.

## Reading the log

| Way | How |
|---|---|
| Browser | `http://<name>.local/diag`: live log, version, memory, Wi-Fi, reason of the last restart, self-test report |
| Telnet | `pio device monitor --port socket://<name>.local:23`, or any Telnet client |
| WebSocket | `ws://<name>.local/ws/log`, one line per message |
| USB | `pio device monitor` |

Every viewer first gets the lines that are still in memory. The log is readable for
everyone in the network, so never log passwords.

## Structure

| Path | Content | May use |
|---|---|---|
| `src/` | Assembly, app loop, board access (`hal/`), hardware self-test | everything |
| `data/www/` | Web interface, built from `britronic-builds/bricode` and `../web/` with `scripts/update_web.py`; `version.txt` names the commit and a checksum of our own pages | – |
| `../web/` | Our own pages in the parent area; name and picture for the home screen of a tablet (`app/`). After a change: `python scripts/update_web.py --own-pages` | `bricode.js` |
| `lib/core` | Logger, event queue, fixed tick, version, network state for the screens | C++ only |
| `lib/devices` | Device, capabilities, registry | C++ only |
| `lib/engine` | Program interpreter (interface only) | `devices` |
| `lib/selftest` | Self-test runner and step types | `core` |
| `lib/lego` | LEGO hubs and remote controls as devices, their self-test steps | BriSignal, `devices`, `selftest`, `core` |
| `lib/bridge` | Remote controls operate motors and lights | `devices`, `engine`, `core` |
| `lib/pairing` | Remembered devices and their settings | `bridge`, `devices`, `storage`, `core` |
| `lib/power` | Display brightness, battery warning, switching off, record of the time on battery | `storage` |
| `lib/bridge_test` | Self-test steps for both | additionally `lego/lego_self_test.h`, `selftest` |
| `lib/play` | A tablet operates motors and lights directly: messages on `/ws`, device manifest | `pairing`, `bridge`, `engine`, `devices`, `storage`, `core`, ArduinoJson |
| `lib/play_test` | Self-test steps for it | additionally `lego/lego_self_test.h`, `selftest` |
| `lib/leds` | Built-in lamps as a device: colors and effects. The output is in `src/hal/leds.cpp` | `devices`, `core` |
| `lib/leds_test` | Self-test steps for it | `leds`, `selftest` |
| `lib/setup` | Settings on the tablet: messages `x.brinode.*` | `pairing`, `bridge`, `engine`, `devices`, `storage`, `core`, ArduinoJson |
| `lib/ui` | Screens and texts | LVGL, `core`, `devices`, `engine`, `pairing`, `selftest`, `storage` |
| `lib/net` | Settings, Wi-Fi procedure, Wi-Fi over USB, update supervision, log streams; tested on the host | `core`, `storage`, sockets |
| `lib/net/src/net/esp32` | Web server, Wi-Fi driver, updates | additionally the Arduino core |
| `lib/storage` | Key-value store in the NVS, format of the remembered devices | `nvs.h` |
| `lib/modules` | Interface only, see the work packages | see `docs/architecture.md` |

The `native` environment has no Arduino, M5 or LVGL headers, so a forbidden include in
`core`, `devices`, `engine` or `selftest` breaks the tests.

## Conventions

- **State changes only in the app loop** (`App::tick`, every 10 ms). Callbacks of other
  tasks push an `AppEvent` into the queue and return.
- **Logging:** `LOG_I("ui", "tile %d", n)`, also `LOG_E`, `LOG_W`, `LOG_D`. Output looks
  like `[   12.345] I ui: tile 1`. New outputs implement `LogSink`.
- **Version:** `VERSION` holds the semantic version; the Git commit is added at build time
  (`-dirty` if files below `firmware/` were modified).
- **New hardware checks:** add steps to `src/hardware_test.cpp`; what needs a second device
  in the network goes into `scripts/network_check.py`. The part of a step ID before the first
  hyphen is its group, which can be left out in a repeated run.
- **Internal RAM** is needed by Wi-Fi, Bluetooth and task stacks. Put big data into PSRAM with
  `core/large_buffer.h`, never atomics or stacks. The log lines `MEMORY <where>: …` and the
  self-test steps `memory` and `stacks` show what is left.
- **Touch:** nothing in the app loop may block for longer than 30 ms, or short taps are missed. Longer
  passes are in the log as `PAUSE <ms>, <part> <ms>`. Screens that update themselves must not replace
  objects while `isTouched()` (`ui/touch_input.h`). Create buttons with `addButton()` and scrolling
  pages with `addScrollArea()`: only then a touch slightly beside a button counts for the closest one.
- **Header names** must differ from those of the downloaded libraries in more than upper and lower
  case, because Windows and macOS ignore that. Every build checks it
  (`scripts/include_check.py`).
- **Instruction RAM** of the ESP32 is almost full with Wi-Fi, Bluetooth and PSRAM.
  `scripts/linker_script.py` moves parts of the C library to flash. If the linker reports that
  `iram0_0_seg` overflowed, that is the place to look at.
- **ESP32 code in `lib/`** is wrapped in `#if defined(ESP_PLATFORM)`, so that the host tests
  can compile the same library.
- **Fonts:** `scripts/generate_fonts.sh`; new icons must be listed there. Montserrat and
  Font Awesome 5 Free are under the SIL Open Font License 1.1.
- **Third-party licenses:** ESPAsyncWebServer and AsyncTCP are under the LGPL 3.0.
