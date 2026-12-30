# M5Stack Base X: motors and servos without a LEGO hub

**Not pursued (E67 in [decisions.md](decisions.md)).** This page keeps the findings. Nothing was built or
measured.

- The Base X drives LEGO EV3 motors, which are hardly available any more. Train motors and all other
  Powered Up motors do not plug in.
- M5Stack advises against putting a Core2 on a base of this kind, because the vibration motor of the
  Core2 collides with it ([Core2 for AWS](https://docs.m5stack.com/en/core/Core2_For_AWS)).
- For gates and points a servo unit at Port A is enough (WP-40).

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

## Two more catches

1. **The motors we have do not plug in.** The ports are for EV3 motors with the telephone-like plug. The
   train motor 88011 and all other Powered Up motors have a different plug. An adapter cable is
   conceivable, but the motor voltage of the Base X is not documented and would have to be measured first.
   LEGO trains therefore stay on their Bluetooth hub.
2. **The Base X replaces the bottom of the Core2 for AWS.** The LED bar and the battery are in that bottom
   ([hardware.md](hardware.md)).
