# Research results

As of 2026-12-28. Versions and repository states were read directly from the Git
repositories on that day. Protocol details that concern only the library are kept in
`docs/research.md` of BriSignal.

## 1. The protocol

LEGO Powered Up uses **Bluetooth Low Energy** with a single GATT service and a single
characteristic (write + notify). The protocol is called *LEGO Wireless Protocol* (LWP) and
is documented officially.

| Item | Value |
|---|---|
| Official documentation | <https://lego.github.io/lego-ble-wireless-protocol-docs/> (source: `github.com/LEGO/lego-ble-wireless-protocol-docs`, MIT licence) |
| Current version | **LWP 3.1.00**, published 2026-12-08 |
| Service UUID | `00001623-1212-EFDE-1623-785FEABCD123` |
| Characteristic UUID | `00001624-1212-EFDE-1623-785FEABCD123` |
| Manufacturer ID in the advertising | `0x0397` |

New in 3.1.00 compared with 3.0.00, which was valid for a long time: additional hub
properties (battery, charging, speaker), new hub actions and alerts, motor direction
reversal/PID/stall, error code `0x02` now means NACK instead of MACK. The core is
unchanged for our train functions.

### Recognising devices by their advertising

Byte 5 of the manufacturer data ("System Type and Device Number") identifies the device:

| Value | Device |
|---|---|
| `0x20` | DUPLO train (2018 and 2024) |
| `0x40` | Boost Move Hub |
| `0x41` | 2-port hub (City hub 88009, the train hub) |
| `0x42` | 2-port handset (remote control 88010) |
| `0x43`–`0x45` | Mario / Luigi / Peach |
| `0x80` | Technic Hub |
| `0x81`–`0x84` | SPIKE Prime, MINDSTORMS, SPIKE Essential, Technic Move Hub |

Byte 4 contains the state of the hub button, which makes "press the button on the hub to
pair" possible.

### Device types relevant for trains (IO Type ID)

| ID | Device |
|---|---|
| `0x0002` | Train motor 88011 |
| `0x0008` | LED light 88005 |
| `0x0014` / `0x0015` | Voltage / current (inside the hub) |
| `0x0017` | Hub LED (RGB) |
| `0x0025` | Colour and distance sensor 88007 |
| `0x0029`–`0x002C` | DUPLO train: motor, speaker, colour sensor, speedometer |
| `0x0037` / `0x0038` | Remote control: buttons / RSSI |

These values come from Legoino (`Lpf2HubConst.h`) and are checked against the official
documentation (section 3.7.4) in the library.

## 2. Important correction: the train motor has no sensor

The Powered Up train motor **88011 only delivers power**. It has neither a rotary encoder
nor a speed sensor. Only the **DUPLO train base** (10874/10875 and successors) has a
built-in speedometer and colour sensor.

What this means for sensors on a City train:

| Wish | Solution |
|---|---|
| Recognise a colour in the track | Colour/distance sensor 88007 at port B of the hub, pointing down. Note: LEGO lists 88007 as retiring/discontinued, so second-hand or remaining stock. |
| Speed/position | Derive it from colour marks in the track (time between two marks), or stationary sensors at the M5Stack (light barrier, Hall, ToF unit) |
| "The train has arrived" | Colour mark at the stopping place or a stationary sensor |

Only two ports are free on the City hub: motor at A, which leaves B for **either** a
sensor **or** a light.

## 3. Existing libraries

| Project | Licence | State | Assessment |
|---|---|---|---|
| [corneliusmunz/legoino](https://github.com/corneliusmunz/legoino) | MIT | v1.1.0, last commit 10/2022 | The original. Not compatible with NimBLE-Arduino 2.x ([issue #87](https://github.com/corneliusmunz/legoino/issues/87) open since 03/2025). Effectively unmaintained. |
| [pink0D/legoino](https://github.com/pink0D/legoino) | MIT | v2.0.0, last commit 2026-12-23 | Active fork, NimBLE-Arduino ≥ 2.6.0, in addition BTstack/Bluepad32. Contains a transport abstraction. One maintainer, focus on gamepad control. |
| [rbel12b/Lpf2](https://github.com/rbel12b/Lpf2) | **AGPL-3.0** | v2.8.1, 10/2026 | Technically the most extensive (BLE, UART ports, hub and device emulation, device manager). AGPL, however, would force our whole firmware under AGPL. |
| [lemio/esp32_PoweredUp](https://github.com/lemio/esp32_PoweredUp) | – | small | WeDo 2.0 + Powered Up, small scope. |
| [Pybricks](https://pybricks.com) | MIT | active | Replaces the hub firmware. For us only a source of knowledge (`pybricks/technical-info`). |
| node-poweredup | MIT | – | JavaScript (Node/Web Bluetooth). Good reference for device modes. |

**Conclusion:** none of the libraries fits as a direct basis for a library of our own
that can be published – they are unmaintained, tailored to another purpose or unsuitable
because of their licence. We build our own library (BriSignal) on the basis of the
official documentation and use Legoino (MIT) as a reference. Reasons in
[decisions.md](decisions.md) (E1).

Known weaknesses of Legoino that we avoid: hard-wired port numbers, blocking `delay()`
calls, global state, no tests, protocol logic and BLE stack mixed.

## 4. Platform and dependencies

| Building block | Choice | Version on 2026-12-28 |
|---|---|---|
| Build | PlatformIO, framework Arduino | platform `platformio/espressif32@8.0.0` (Arduino core 3.3.12), see E15 |
| BLE | [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) | 2.6.1 |
| Board abstraction | [M5Unified](https://github.com/m5stack/M5Unified) + M5GFX | 0.3.2 |
| Touch UI | [LVGL](https://github.com/lvgl/lvgl) | 9.6.1 |
| Web server | [ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) (ESP32Async organisation) | 3.12.1 |
| JSON | [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | 7.4.3 |
| Block editor | [Blockly](https://github.com/google/blockly) (with the Raspberry Pi Foundation since 11/2025) | current npm version |

Arduino as the framework is right for publication: the library can go into the Arduino
Library Manager and the PlatformIO registry. NimBLE instead of the Bluedroid stack saves
a lot of RAM and flash, which is necessary beside Wi-Fi and LVGL.

The exact versions are pinned in `firmware/platformio.ini`.

## 5. Block programming for children

- **Blockly** has no ready-made horizontal mode without text. The renderer "Zelos"
  imitates the look of Scratch 3 but stays vertical and oriented towards text. A
  horizontal layout requires a renderer of its own (documented, but laborious).
- **ScratchJr** (from the age of 5) is the model for children who cannot read yet:
  picture tiles that are joined from left to right, parameters as a number below the tile.
- LEGO's own apps (Powered Up, DUPLO train) also use horizontal picture tiles; the DUPLO
  action bricks in the track show that five-year-olds understand the principle "mark →
  action".

The level concept in BriCode follows from this ([kids-ui.md](kids-ui.md)): an own, light
tile surface for the youngest, Blockly only as the top level. All levels produce the same
program format.

## 6. M5Stack

See [hardware.md](hardware.md). Key points: touch needs a **Core2** or **CoreS3**; the
classic Core (Basic/Gray/Fire) has three buttons and no touch. By default the Servo2
module (PCA9685) also occupies the I²C address `0x70`, which the stepper motor module
uses as well – that has to be switched off when both are used together.

## Sources

- [LEGO Wireless Protocol 3.1.00](https://lego.github.io/lego-ble-wireless-protocol-docs/) · [source repository](https://github.com/LEGO/lego-ble-wireless-protocol-docs)
- [corneliusmunz/legoino](https://github.com/corneliusmunz/legoino) · [issue #87 NimBLE 2.x](https://github.com/corneliusmunz/legoino/issues/87)
- [pink0D/legoino](https://github.com/pink0D/legoino)
- [rbel12b/Lpf2](https://github.com/rbel12b/Lpf2)
- [lemio/esp32_PoweredUp](https://github.com/lemio/esp32_PoweredUp)
- [h2zero/NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino)
- [Pybricks technical-info (UART protocol)](https://github.com/pybricks/technical-info/blob/master/uart-protocol.md)
- [Racingbrick: Powered Up overview](https://racingbrick.com/lego-powered-up-summary/)
- [RC Brick: motors and sensors](https://rcbrick.com/motors-compatible-with-lego-powered-up-app/)
- [Blockly: custom renderers](https://docs.blockly.com/guides/create-custom-blocks/renderers/create-custom-renderers/basic-implementation/) · [Blockly forum: horizontal layout](https://groups.google.com/g/blockly/c/egmsRNkaUNk)
- [M5Stack Core2 v1.1](https://docs.m5stack.com/en/core/Core2_v1.1) · [CoreS3 SE](https://docs.m5stack.com/en/core/CoreS3-SE) · [Module13.2 Servo2](https://docs.m5stack.com/en/module/Module13.2_Servo2)
