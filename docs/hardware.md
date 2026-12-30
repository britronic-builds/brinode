# Hardware

## M5Stack controllers

| | Core Basic v2.7 | Core2 v1.1 | CoreS3 / CoreS3 SE |
|---|---|---|---|
| SoC | ESP32 | ESP32-D0WDQ6-V3 | ESP32-S3 |
| Flash / PSRAM | 16 MB / – | 16 MB / 8 MB | 16 MB / 8 MB |
| Display | 2.0" 320×240 | 2.0" 320×240 | 2.0" 320×240 |
| Operation | 3 buttons, **no touch** | capacitive touch | capacitive touch |
| Bluetooth | Classic + BLE | Classic + BLE | BLE only |
| USB | serial (CH9102) | serial | native, USB-JTAG built in |
| Power | IP5306 | AXP2101 | AXP2101 |
| Role in the project | optional, operated with buttons | **target board**, the one the hardware acceptance runs on | target board, build only |

### The device used for acceptance: Core2 for AWS (IoT EduKit)

A variant of the Core2 with a fixed bottom. Differences from the normal Core2:

| Item | Core2 for AWS | What it means for us |
|---|---|---|
| Power | AXP192 (like Core2 v1.0) | M5Unified detects that itself |
| Battery | 500 mAh in the bottom | Somewhat longer run time in the train |
| LED bar | 10 × SK6812 on the sides (GPIO 25) | Usable at once as light/signal without an extra module; status display during the self-test |
| Connectors | Port A (I²C), Port B (GPIO 26/36), Port C (UART 13/14) in the bottom | Port A for a colour sensor unit, Port B for a light barrier or similar |
| Other | security chip ATECC608, IMU, microphone | IMU later for "the train is moving"; the security chip is unused |
| Stacking | The bottom is screwed on; M5 modules (Servo2, Stepper) can only be stacked after removing the bottom, and then battery and LED bar are missing | For servos plan units at Port A (for example the 8Servos unit) rather than stacked modules |

CoreS3 SE according to the [M5Stack documentation](https://docs.m5stack.com/en/core/CoreS3-SE)
(checked 2026-12-28): 16 MB flash, 8 MB PSRAM (quad), AXP2101, touch FT6336U. Of the PSRAM
of the Core2 the ESP32 can address at most 4 MB directly.

We only need BLE, so all three are suitable. The touch screen that is wanted requires a
Core2 or CoreS3. M5Unified abstracts display, touch, power and the I²C buses
(`M5.In_I2C`, `M5.Ex_I2C`), so that one firmware can be built for all boards; pins are
never named directly in application code.

Notes:

- Core2 and CoreS3 have a power management chip. If a module is powered externally
  (Servo2 through the DC socket), the bus supply has to be configured as an input
  (`cfg.output_power = false`).
- On the Core2 v1.1 the built-in vibration motor can collide mechanically with base
  modules; to stack modules the battery bottom has to be removed.

### Touch of the Core2

Measured on the Core2 for AWS at the USB cable:

- Short taps last only 36 to 54 ms. The controller reports them reliably; they got lost
  in the firmware. Interruptions during a touch did not occur with the conspicuous taps.
- The touch reaches 40 rows below the picture (printed buttons). Touches up to 10 rows
  below count for the lower edge of the picture.

**On battery and without a hand on the device:** on battery and lying freely on the
table, 30 of 30 taps were recognised, with the same reaction time as at the USB cable. No
limit of the hardware showed. One device with one person was measured; the surface is not
recorded. On metal, with damp or very small fingers it can be different.

Recommendation for installation: according to this measurement no special grounding is
needed. Do not cover the display with a pane and leave some room around it, because
fingers at the edge often hit beside the button. Repeat `hwcheck-touch-battery` after
installing it in the wagon.

### Power supply of the Core2 with AXP192

Read from the source code of M5Unified 0.3.2 and M5Core2, confirmed on the device only in
part (`hwcheck-power`):

- The USB socket is connected to the input **ACIN** of the power chip. The input **VBUS**
  is the 5 V line of the ports (M-Bus). The device's own 5 V output feeds this line.
- That explains an earlier observation: `getVBUSVoltage()` showed 5.07 V without a cable,
  namely the device's own output. Whether the cable is plugged in is told by ACIN.
  Confirmed on the Core2: 5134 mV with and 379 mV without the cable.
- The 5 V output is off (E36). Units at Port A to C and the LED bar then have no 5 V
  until a driver calls `hal::setPortSupply(true)`.

## M5Stack modules and units (milestone 4)

| Building block | Chip / bus | Capability | Note |
|---|---|---|---|
| Module13.2 Servo2 | PCA9685, I²C `0x40`–`0x47` (DIP) | 16 × `servo` | External supply needed. The PCA9685 also listens to ALLCALL `0x70` – switch that off with bit 0 of MODE1. |
| Module13.2 Stepmotor Driver / GRBL | I²C (GRBL module `0x70`/`0x71`) | `stepper` | Mind the address conflict with the ALLCALL of Servo2. Fix the exact module variant before implementing. |
| Built-in LED bar (Core2 for AWS) | 10 × SK6812, GPIO 25 | `rgb`, `lightShow` | Implemented. It hangs on the 5 V output, which is only on while something is lit. At most a quarter of the brightness |
| Unit RGB / NeoPixel strip | GPIO (Port B) | `rgb` | For signals, lighting of houses |
| Unit ToF / light barrier / Hall | I²C / GPIO | `distanceSensor`, event | Stationary train detection at the track |
| [Base X](base-x.md) (not pursued, E67) | STM32F030, I²C `0x22` | 4 × `motor` with encoder, 2 × `servo` | For EV3 motors, not Powered Up. Does not fit under a Core2 |
| Unit 8Servos / 8Angle and similar | I²C | various | As needed |

### Own colour sensor module (instead of LEGO 88007)

No LEGO colour sensor is at hand. A replacement on the basis of M5Stack, in three forms:

| Form | Setup | Assessment |
|---|---|---|
| **At the track** | Colour sensor unit (TCS3472x, I²C) at the signal-box M5Stack, recognises coloured wagons/marks on the passing train | Simple, no battery in the train. Recognises "the train is here", not "the train sees a mark". |
| **In the train, at the Core2** | The Core2 rides along, colour sensor unit pointing down at Port A | Corresponds to the LEGO sensor, no second firmware. Preferred, see "Core2 in the train". |
| **In the train, satellite** | Small ESP32 (for example AtomS3 Lite) with a colour sensor unit and its own battery, reports colours to the main device over Wi-Fi ([satellites.md](satellites.md)) | Only needed if the Core2 does not ride along. Build without a display (WP-43). |

All of them appear in the device registry with the capability `colorSensor`. Order:
colour sensor unit at the Core2 (WP-42, applies to track and train), satellite only if
needed (WP-43).

Every building block gets a driver in `firmware/lib/modules/` that registers itself in
the device registry. Which modules are present is chosen in the settings (there is no
safe automatic detection by the I²C address alone).

## LEGO devices

| Device | No. | Role | Protocol details |
|---|---|---|---|
| Hub (City/train) | 88009 | 2 ports (A, B), 6 × AAA | system type `0x41`; built in: RGB LED, button, voltage, current |
| Remote control | 88010 | 2 × 3 buttons + green button | system type `0x42`; buttons as device type `0x37` on two ports; own RGB LED |
| Train motor | 88011 | drive | type `0x02`; **no sensor**; power −100…100 only |
| LED light | 88005 | lighting | type `0x08`; brightness 0…100 |
| Colour/distance sensor | 88007 | sensors | type `0x25`; modes include colour, proximity, RGB, combined |
| DUPLO train base | 10874 and others | complete train | system type `0x20`; motor, speaker, colour sensor, speedometer built in |
| Technic Hub | 88012 | 4 ports | system type `0x80`; motors with rotary encoder |

Button values of the remote control (mode 0): `+` = 1, red/stop = 127, `−` = 255 (−1),
released = 0.

The first stage supports 88009, 88010, 88011, 88005, 88007. DUPLO train and Technic Hub
follow; the library is designed for that from the start (devices are recognised by type
IDs, not by assumptions about the hub).

## Ways of setting it up

All variants are equal and use the same firmware. The M5Stack does not have to ride on a train.

| Variant | Description |
|---|---|
| **Control desk or signal box** | The M5Stack stands beside the layout, connects to hubs and remote controls, and controls stationary actuators (switch servos, signals, barriers). Mains supply. |
| **In the train** | The Core2 rides in the train. It connects by BLE to the LEGO hub in the same train and to the remote control, and carries sensors (colour sensor unit pointing down at Port A) and light directly. Tablet and update over Wi-Fi. |
| **In the model** | A smaller ESP32 (for example AtomS3/StampS3) in buildings or narrow vehicles, controls servos/light directly. |

The variants can be combined: one M5Stack is the main device, further ones are satellites,
for example one at the station and one on each train ([satellites.md](satellites.md), planned with WP-45 to WP-47).

### Core2 in the train – what to consider

| Item | State |
|---|---|
| Size | The Core2 is 54 × 54 × 16 mm. A wagon 6 studs wide measures 48 mm – the Core2 therefore sticks out or needs a wagon 8 studs wide. Fixed with a holder/adapter plate. |
| Power | Battery of the Core2 for AWS: 500 mAh. On battery the display goes dark after a minute; when the battery is empty the train halts and the device switches itself off. The self-test `hwcheck-power` measures the run time. For longer operation: supply through USB-C from a small power bank in the wagon. |
| Colour sensor | With the Core2 in the train the colour sensor unit hangs directly on the Core2. A separate radio satellite is then not needed. |
| Operation | The display rides along. Pairing and testing happen at a standstill; during the ride the remote control and the tablet are used. |
| Stage "without a LEGO hub" | The train motor 88011 is a simple DC motor. The M5Stack could drive it directly through an H-bridge module and replace the hub. Needed for that: an adapter cable for the LEGO plug and a 7–9 V supply. Later, not part of M1–M4. |

The firmware stays the same as in the signal box; the place of installation only changes
which modules are connected. In a model without a display only `ui` is left out.
