# M5Stack Base X: motors and servos without a LEGO hub

As of 2026-12-29, planning only. Nothing here has been built or measured, and no Base X is available
yet. The project owner finds it very interesting (O9 in [decisions.md](decisions.md)).

## What it is

A base that goes under an M5Stack instead of the original bottom. Facts from the
[M5Stack documentation](https://docs.m5stack.com/en/base/Base_X) (SKU K037, read 2026-12-29):

| Item | Value |
|---|---|
| Motors | 4 ports for **LEGO EV3** motors, position and speed are read back. 2 A in total |
| Servos | 2 ports, 2 A in total |
| Battery | 950 mAh, charged through the USB-C port of the M5Stack. Voltage not stated |
| External supply | 9 to 12 V jack, for the motors only, does not charge |
| Control | Own microcontroller (STM32F030), I²C address `0x22` |
| Registers | Servo angle `0x00`, pulse `0x10`; motor duty `0x20` to `0x23` (-127 to 127); encoder `0x30` to `0x3C`; speed `0x40` to `0x43`; mode and control parameters from `0x50` |
| Also on board | Port B (26/36), Port C (16/17), microphone, plate with LEGO holes |
| Size | 54 × 54 × 26 mm, 59 g |
| Price | 19.95 USD without motors ([M5Stack shop](https://shop.m5stack.com/collections/all/products/basex)) |

## Two catches

1. **The motors we have do not plug in.** The ports are for EV3 motors with the telephone-like plug. The
   train motor 88011 and all other Powered Up motors have a different plug. An adapter cable is
   conceivable, but the motor voltage of the Base X is not documented and would have to be measured first.
   LEGO trains therefore stay on their Bluetooth hub.
2. **The Base X replaces the bottom of the Core2 for AWS.** The LED bar and the battery are in that bottom
   ([hardware.md](hardware.md)). The second Core2 is planned as a station with exactly that LED bar (E56).
   It can be a station or a vehicle, and changing over needs a screwdriver.

## What it is good for

| Use | Gain | Needs |
|---|---|---|
| **Vehicle of its own** (car, crane, robot) | Drives without a LEGO hub and without satellites: this M5Stack is its own main device, with web page, picture chain and display. Encoders allow "one length forward" and "quarter turn", which a train motor cannot do | WP-48, WP-49 |
| **Satellite at the layout** | Gate or points on the servo ports, turntable, crane or lift on the motor ports, all from one battery-powered or mains-powered box. Saves the servo unit of WP-40 | WP-45, WP-46, WP-48, motors over the link |
| **Vehicle as satellite** | Train and car in one picture chain: the car brings the freight, the train leaves | all of the above |

Recommendation: vehicle of its own first. It is independent of the link between M5Stacks, and it is the
use that a train hub cannot cover.

## How it fits into the firmware

- A driver in `firmware/lib/modules` (`ModuleDriver`) registers up to four devices with `motor` and two with
  `servo`. Which ports are used, their names and pictures are chosen in the settings; the Base X cannot
  tell whether a servo is plugged in.
- Registers are only accessed from the app loop, because the touch panel and the power chip are on the same
  I²C bus (E33). Read encoders at a limited rate and check the pauses of the app loop.
- `lib/play` must accept motors that do not belong to a LEGO hub. WP-45 plans exactly this change; whichever
  package comes first makes it.
- **A vehicle is one device, not two motors.** A child wants "forward" and "turn left". A small device in
  front of the two drive motors offers `motor` for driving straight and the custom actions `turn-left` and
  `turn-right`, and later `step`. They last until the encoders report arrival (`until`, K55), so level 1 can
  do it and the contracts of BriCode stay as they are.
- New pictures: car, turn left, turn right, crane.

## Safety

- **The Base X has a microcontroller of its own.** Whether its motors stop when the M5Stack crashes or
  restarts is not documented. Until measured, assume that they keep running. The driver sets everything
  to 0 as the first step after every start, before Wi-Fi, and before updates.
- As a satellite, the rule of E54 applies: motors stop after 2 s without the main device.
- The encoders show a blocked motor (duty without movement). The driver switches such a motor off.
- Emergency stop, low battery and update stop these motors like all others.

## To check at the device

| Question | Why |
|---|---|
| Does it fit the Core2 for AWS electrically, and how must the DIP switches be set? | The documentation speaks of "different main controllers" but names none; the switches concern the lines of the loudspeaker |
| Do the motors stop when the M5Stack restarts or crashes? | See safety |
| How long does the battery last with Wi-Fi and two motors? | 950 mAh for both |
| Does WP-44 measure and switch off correctly with this battery? | Its thresholds are for the battery of the Core2 for AWS |
| Do gate servos disturb the supply? | Servos draw short peaks |

## Work packages

- **WP-48, driver:** motors, encoders, servos, stall detection, stop at start, self-test
  `hwcheck-basex` (each motor turns, the encoder follows, stop is measured). Host tests against a simulated
  register map.
- **WP-49, vehicle:** driving and turning as one device, tiles and pictures, calibration of "one length"
  and "quarter turn" in the parents' area.

Both are only outlined. They are worked out once a Base X and motors are available.

## Later: the "M5 Brick"

The project owner also mentioned an "M5 Brick" (name not certain). It is to be looked at later; nothing has
been researched.
