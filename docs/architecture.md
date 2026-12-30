# Architecture

## Overview

```
   Tablet / browser                         M5Stack (ESP32)                      LEGO
 ┌──────────────────┐   Wi-Fi       ┌───────────────────────────────┐   BLE   ┌──────────────┐
 │ Web interface    │◄────────────► │ net   web server, WebSocket,  │◄──────► │ Train hub    │
 │  (BriCode)       │  HTTP + WS    │       OTA, log stream         │  LWP3   │  motor/light │
 │  children's      │               │ engine  BriCode + adapter     │         │  colour sens.│
 │  editor, settings│               │ devices device registry       │◄──────► │ Remote ctrl. │
 └──────────────────┘               │ ui      touch (LVGL)          │         └──────────────┘
                                    │ storage programs, pairings    │   I²C/GPIO
                                    │ hal     M5Unified             │◄──────► servo, stepper, LED
                                    └───────────────────────────────┘
```

Principles:

1. **Programs run on the device**, not in the browser. The tablet is only editor and
   display; the train keeps driving when the tablet sleeps.
2. **One program format** (JSON) for all levels of the editor. Format, interpreter and
   editor come from the repository BriCode (see below).
3. **Everything is a device with capabilities.** A LEGO train motor and a servo at an M5
   module are alike for the engine ("has the capability *motor*").
4. **Logic can be tested without hardware.** Protocol codec and engine have no Arduino
   dependency and run as host tests.
5. **Offline.** No cloud, no CDN; the web interface comes from the device.

## Repositories

| Repository | Content | Why a repository of its own |
|---|---|---|
| BriSignal | Protocol library: scan, connection, hubs, devices at the hub, remote control | Usable and publishable on its own. The Arduino Library Manager requires one repository per library. Knows neither M5Stack nor display nor Wi-Fi. |
| BriCode | Programming for children: contracts (`spec/`: program format, device manifest, runtime API), interpreter in C++ (engine), editor and simulator for the tablet | Also usable for entirely different projects (E34). Knows neither LEGO nor M5Stack: the device describes itself with a manifest, the editor builds the tiles from it. Format, engine and editor stay **together** there, so that the contract does not drift apart. |
| BriNode (this one) | `firmware/`, `web/` (only icon set and own pages), `docs/` | The concrete device: M5Stack, connection to LEGO, modules, touch interface, Wi-Fi, update. Includes BriSignal by a pinned commit and BriCode as a copy (E39). |

What BriNode contributes to BriCode: an adapter (actions of the engine to the device
registry, events of the registry to the engine), the manifest from the list of devices,
the transport (WebSocket) with a program store, an icon set (train, remote control,
modules) and the own pages of the parent area (pairing, Wi-Fi, update).

### Directory structure

```
docs/                 concepts, contracts in prose, decisions
firmware/
  platformio.ini
  partitions.csv
  scripts/            embed the version, hardware checks from the PC, generate fonts
  src/                assembly (main, app loop), board-dependent
    hal/                M5Unified, LVGL driver
  lib/
    core/             logger, event queue, fixed tick, version – pure C++
    selftest/         self-test procedure and kinds of steps – pure C++, host tests
    engine/           tick and emergency stop for program and devices, scene on the display – pure C++, host tests
    devices/          device registry, capabilities – pure C++ (interfaces)
    lego/             adapter BriSignal → devices
    power/            display, battery warning, switching off, run time – pure C++, host tests
    bridge/           remote control → motor/light – pure C++, host tests
    pairing/          remembered devices and their settings – pure C++, host tests
    bridge_test/      self-test steps for it
    play/             runtime API, programs (adapter to BriCode), manifest – pure C++, host tests
    play_test/        self-test steps for it
    sound/            sound synthesis, speaker as a device – pure C++, host tests
    sound_test/       self-test steps for it
    leds/             built-in LEDs as a device: colours and effects – pure C++, host tests
    leds_test/        self-test steps for it
    setup/            settings from the tablet (x.brinode.*) – pure C++, host tests
    modules/          drivers Servo2, stepper, LED → devices
    ui/               LVGL screens
    net/              Wi-Fi, HTTP, WebSocket, OTA, log stream
    storage/          NVS, device configuration, programs
    bricode/          copy of the engine from BriCode, do not change it here (E39)
  test/               Unity tests (env native; screens: env native-ui)
web/
  app/                name and picture of the page on the home screen
  parent/             own pages in the parent area: pairing and device settings
```

### Dependency rules

```
ui ──┐
net ─┼─► engine ─► devices ◄─ lego ─► (BriSignal)
     │                     ◄─ modules
     └─► storage
ui ─► pairing ─► bridge ─► engine, devices
         └─────► storage, devices
play ─► pairing, engine, devices, storage, (BriCode), (ArduinoJson)
setup ─► pairing, engine, devices, storage, (ArduinoJson)
```

- `engine`, `devices`, `core` and `selftest` must include **nothing** from Arduino,
  M5Unified, NimBLE or LVGL. The environment `native` does not contain these headers; a
  violation breaks the host tests.
- `core` may be used by all modules, `selftest` by `ui`, `lego`, `bridge_test` and `src`.
- `bridge` and `pairing` do not know LEGO, only devices and capabilities. `bridge_test`
  may also use `lego/lego_self_test.h` and goes away together with `bridge` (E31).
- `sound` knows only `core`, `devices`, `storage` and the scenes from `engine/scene.h`.
  The output through M5Unified is in `src/hal`.
- `leds` knows only `core` and `devices`. The output is in `src/hal`.
- `setup` sits between `net` and `play` and knows neither: what does not begin with
  `x.brinode.` it passes on unchanged to the next `MessageListener`.
- `play` and `net` do not know each other; messages go through `core/message_channel.h`.
  `play_test` may also use `lego/lego_self_test.h`.
- `ui` and `net` do not know each other; state and operation of the Wi-Fi go through the
  interface `core/network.h`.
- `power` uses only `storage`. It decides; `src` operates power chip and display.
- ESP32 code in `net` and `storage` stands behind `#if defined(ESP_PLATFORM)`; the rest of
  these libraries runs as a host test.
- `ui` includes only LVGL, no Arduino and no M5 – this way the screens also run as a host
  test.
- `ui` and `net` never talk to BriSignal directly, always through `devices`. Searching,
  connecting and disconnecting go through the interface `devices/device_discovery.h`.
- Only `lego` includes BriSignal; `lego/lego_adapter.h` for `src` gets by without its
  headers.
- Only `play` includes BriCode (E38).
- BriSignal and BriCode know nothing from this repository.

## Device model

Every device has a stable ID, a type, a picture and a list of capabilities:

| Capability | Commands | Events / values |
|---|---|---|
| `motor` | `setSpeed(-100..100)`, `stop()` | speed requested last |
| `light` | `setBrightness(0..100)` | brightness requested last |
| `rgb` | `setColor(color)` | – |
| `colorSensor` | – | `color`, event "colour recognised" |
| `distanceSensor` | – | `distance` in mm, event "near/far" |
| `buttons` | – | event "button pressed/released" |
| `servo` | `setAngle(0..180)` | – |
| `stepper` | `moveSteps(n)`, `home()` | event "done" |
| `battery` | – | `level` |
| `sound` | `play(name)`, `stop()` | – |
| `lightShow` | `show(effect, color)`, `freeze()` | – |

A LEGO hub appears as a **composite device**: the hub itself (rgb, battery, buttons) plus
one child device per occupied port, created automatically from the "Attached I/O"
messages. Its ID is the BLE address (`lego-001122334455`), that of the children also has
the port (`…-p1`). The remote control is a single device (rgb, battery, buttons); its
buttons have the names of the program format (`a+`, `a.stop`, …).

If the connection breaks, hub and children stay in the registry with
`connected() == false` and are searched for automatically. After their return they are
the same devices, and all motors stand still. Only "disconnect" removes them.

Every hub and every remote control that was connected once is remembered
(`storage/device_config.h`): ID with BLE address, kind, role, name, symbol, assignment of
the remote control, diesel or steam locomotive and top speed per motor. After the start
they come into the registry as "disconnected" and are searched for. Only "delete pairing"
forgets them. Every remembered hub occupies one of the four connections.

## Concurrency on the ESP32

| Task | Job | Note |
|---|---|---|
| NimBLE host, `lwp3` | BLE events, connecting | Own queue in BriSignal; its `update()` in the app loop calls all callbacks |
| App loop | update of `devices`, engine tick (every 10 ms), LVGL | The only place where engine and UI change state |
| AsyncTCP (core 0) | HTTP/WebSocket, writing of browser uploads | Incoming messages into a queue, processed in the app loop |

Touch: the app loop reads the touch in every pass and in addition between the parts of
drawing a picture. `core/touch_buffer.h` holds the beginning and end of every touch until
LVGL fetches them (every 10 ms). A short tap is therefore not lost as long as no single
call blocks the app loop for longer than the tap lasts (about 35 ms).
`core/loop_monitor.h` reports passes of more than 30 ms in the log.

Rule: state is changed only in the app loop. BLE and network callbacks pass messages on
through queues. That avoids locks and makes the engine deterministic.

BLE and Wi-Fi share the antenna. Scanning and Wi-Fi traffic at the same time slow each
other down; a BLE scan therefore runs only on request (pairing screen) and for a limited
time, plus short searches for lost and remembered devices (5 s, then pauses of 0.5 to
15 s). There is no searching during an update; connections stay. NimBLE is configured for
4 simultaneous connections (`firmware/include/nimble_connections.h`).

## Several M5Stacks (planned)

A main device runs programs, satellites provide their devices over Wi-Fi. In the device
registry of the main device they appear like devices of its own. Concept, protocol and
behaviour in case of faults: [satellites.md](satellites.md) (E51 to E54, E56, E64 to E66,
WP-45 to WP-47). Every device can be main device or satellite with the same firmware.

## Safety in operation

- **Child lock** on the display (E44): without releasing it, only programs and the
  emergency stop can be reached.
- **Emergency stop**: at any time on the display, in the web interface and (can be
  switched off) with the green button of the remote control. Stops all programs and all
  motors. The red buttons only stop the device of their side.
- **Before an update** all motors stop, and the device waits up to 1.5 s for the
  confirmation of the hubs. No motor can be started until the update has ended.
- Stop commands are repeated until the hub confirms them.
- Leaving the hub test stops its motors: without the buttons nobody could halt them.
- If the remote control disappears, the motors it set last stop (E32).
- The same applies to a tablet that drives directly (E35). If it does not sign off, the
  device notices through unanswered pings, by calculation after about 10 s.
- Loss of the connection to a hub: programs that use this device are halted. The hub
  itself switches its outputs off when the connection is lost.
- The top speed can be set per motor (edit device), so that "fast" does not lead to
  derailing. It applies to everyone who controls the motor (E30).

## Firmware update and remote maintenance

Goal: install changes without a USB cable and see errors without a serial connection.

| Function | Implementation |
|---|---|
| Partitions | Two app slots (OTA A/B) + LittleFS for web interface and programs. With 16 MB flash 2 × 6 MB app, 3.9 MB LittleFS, 64 kB for core dumps (`firmware/partitions.csv`). |
| Push update from development | `ArduinoOTA`; in PlatformIO `upload_protocol = espota`, `upload_port = <device name>.local`. `pio run -t upload` and `-t uploadfs` then go over Wi-Fi. |
| Update by browser | Page `/update`: upload the firmware `.bin` and the LittleFS image. Also for the web interface alone. |
| Rollback | New firmware confirms itself only once it has run in the Wi-Fi for 10 s (`esp_ota_mark_app_valid_cancel_rollback`). If it crashes before that or is not in the network after 2 min, the bootloader starts the old one (E20). |
| Pull update (later) | The device loads a CI build from a fixed URL (for example a GitHub release). See [decisions.md](decisions.md) O4. |
| Log stream | One logger with levels, output on serial and into a ring buffer. Every viewer reads from the ring buffer with a position of its own: WebSocket (`/ws/log`, shown on `/diag`) and Telnet (port 23) for `pio device monitor --port socket://<device>:23`. |
| Crash diagnostics | The reset reason is on `/diag`. Later: last part of the log before the crash, core dump in a flash partition. |
| Diagnostics page | Firmware version, Git commit, uptime, free heap, Wi-Fi RSSI, connected BLE devices. |
| Protection | OTA and `/update` only with a password (stored in the device, not in the repository). |

Restrictions worth knowing:

- Real debugging with breakpoints does not work over Wi-Fi. USB remains for that: the
  CoreS3 has USB-JTAG built in, the Core2 would need an external JTAG adapter.
- Cloud sessions do not reach the device in a home network. Installing is done from a
  computer in the same network – or later by pull update from a CI build.
- Wi-Fi credentials are entered on the touch display and stored in the NVS. Without a
  known Wi-Fi the device opens an access point of its own.
