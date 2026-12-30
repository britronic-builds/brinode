# WP-45 – Firmware: link to more M5Stacks

**Repo:** `BriNode` · **Needs:** WP-25, WP-27, WP-29, WP-44 · **Hardware:** checklist

## Read

`docs/satellites.md` (all of it), `docs/architecture.md` (dependency rules, concurrency),
`docs/hardware.md` (Core2 for AWS).

## Goal

The main device controls light, sound and display of further M5Stacks, from the tablet and from the picture chain.
Every device can be main device or satellite with the same firmware, and it does not matter which of them stands
beside the track and which rides on a train.
A second Core2 for AWS is enough, without modules. LED bar and display come first (E56).

## Scope

1. `core/datagram_channel.h` and its implementation in `lib/net`: one UDP socket, not blocking, no task. Set the
   number of clients of the device's own access point explicitly.
2. `lib/satellite`: messages, repetition, signs of life, `RemoteDevices` (main device) and `DeviceServer`
   (satellite) as in `satellites.md`. Plain C++, clock and channel from outside.
3. Mode main device or satellite in NVS, switched under "Options" in both directions, then restart. Pairings and
   programs stay stored. A satellite does not start `bridge` and programs, and until WP-47 no Bluetooth. `GET /` redirects to the main device; `/diag` and `/update`
   stay.
4. Pairing with confirmation at the display of the satellite; started by a check command for now, the page on the
   tablet is WP-46.
5. `lib/play`: roles for any device instead of LEGO hubs only. Manifest with `rgb`, `light`, `position`, `sound` and
   scenes of the satellites, buffer 12 kB, registry for 48 devices. Trains keep the loudspeaker of the main device.
6. The LED bar exists as a device (E60); `leds1` stays the one of the main device, those of the satellites follow as
   `leds2` and so on. Watch the free IRAM (about 2 kB, see STATUS).
7. Screen of the satellite: name, link, stop. Scenes as on the main device.
8. `scripts/satellite_check.py`: the PC plays the satellite, so that the main device can be checked with a single
   Core2. The other way round it plays the main device for the satellite.

## Out of scope

Page on the tablet (WP-46), motors and LEGO hubs at the satellite (WP-47), servo, LED strips and sensors (WP-40,
WP-42), updating satellites through the main device.

## Acceptance

- Host tests with both halves on a simulated channel that loses, doubles, reorders and delays packets: the final
  state is right, sounds and events arrive exactly once.
- Every row of the table "When something fails" has a test.
- Existing chains and roles (`train1`, `display1`) stay valid; without satellites the manifest is the same as
  before.
- With 4 satellites on one channel, losing one leaves the others undisturbed.
- Two groups on the same network do not influence each other.
- A device that was a satellite and becomes a main device again has its pairings and programs.
- A manifest with 4 trains and 4 satellites is valid against `bricode/spec/manifest.schema.json`.
- Builds for `core2`, `cores3`, `core-basic`.

## Hardware checklist (project owner)

| No. | Command in `firmware/` | Person | Assessment |
|---|---|---|---|
| 1 | `hwcheck-auto` at the main device | – | Memory: at most 2 kB less internal RAM than before, low ≥ 15 kB |
| 2 | `hwcheck-satellite` with one Core2, the PC plays the satellite | switch the train on | light, sound, scene, stop, loss of the link; travel time of packets as mean, 95 % and longest |
| 3 | `hwcheck-satellite-pair` with two M5Stacks | tap "Yes" on the second one | the same steps; the main device drives the train and serves the web page meanwhile |
| 4 | the same with swapped roles | tap "Yes" on the other one | shows that each device can be either |
| 5 | – | Switch the second M5Stack off while a chain runs | Does the train go on, and does the station come back by itself after switching on? |
