# WP-47 – Trains at satellites

**Repo:** `BriNode` · **Needs:** WP-45, WP-46 · **Hardware:** checklist

## Read

`docs/satellites.md` (all of it), `docs/architecture.md` (device model, safety), `firmware/lib/bridge`,
`firmware/lib/pairing`, `firmware/lib/sound`.

## Goal

Several trains drive at the same time, each with an M5Stack of its own, controlled from one main device that
can stand at the station. Example: gates and lamps at the station, three trains with sound and display.

## Scope

1. A satellite starts Bluetooth and connects to its own LEGO hubs and remote controls, with search and
   reconnection as the main device has them today. Pairing at first at its own display, with the existing screen.
2. `DeviceServer` offers `motor`, `light`, `rgb`, `battery` and `buttons` of LEGO devices. The stand-ins in the main
   device keep the ID `lego-…`, so role, name, speeds and top speed stay when a hub moves from one M5Stack to
   another.
3. `pairing`: the main device adds a train that a satellite reports to its remembered devices, with the next free
   role if it is new. It does not search for a hub that a satellite has.
4. `bridge` stays at the main device and also takes the buttons of remote controls at satellites, including stop.
5. The emergency stop at the main device reaches the hubs of all satellites; a satellite repeats the stop to its hub
   until the hub confirms it, as today.
6. `sound`: a train sounds from the M5Stack its hub is connected to. The satellite calculates the driving sound from
   its own motor; the kind of locomotive comes with the wanted state.
7. Update of a satellite: stops its trains first, as today.
8. The page "More M5Stacks" (WP-46) shows at which M5Stack a train is.
9. `scripts/satellite_check.py` also plays a satellite with a train and a remote control.

## Out of scope

Driving by hand at the display of a satellite, pairing LEGO devices of a satellite from the tablet, handing a hub
over while the train drives, choosing a main device automatically, stopping at a mark with a sensor.

## Acceptance

- Host test with one main device and three satellites, each with a simulated train: all three drive at the same time with
  different speeds, a chain moves one of them, the others keep their speed.
- Loss of the link: the train of that satellite stops after 2 s, the others keep driving. After the return it stands
  still until somebody drives it.
- Loss of the main device: all trains at satellites stop after 2 s.
- Emergency stop at each of the four devices stops all motors, also with lost packets.
- A remote control at any device drives and stops a train at any device.
- A stored chain with `train1` runs unchanged before and after the train moves to a satellite.
- Without satellites, behaviour and manifest are as before.
- Builds for `core2`, `cores3`, `core-basic`.

## Hardware checklist (project owner)

Two M5Stacks and one train are enough for 1 to 3; the PC plays the missing satellites.

| No. | Command in `firmware/` | Person | Assessment |
|---|---|---|---|
| 1 | `hwcheck-auto` at the satellite | – | low of the internal RAM ≥ 15 kB with Bluetooth, Wi-Fi and sound |
| 2 | `hwcheck-satellite-train`, main device beside the track, satellite with the train | switch the train on | drive, stop, emergency stop from both devices, link lost; reaction time as mean, 95 % and longest |
| 3 | the same, the PC plays two more trains | – | reaction time and memory do not get worse beyond the limits set in WP-45 |
| 4 | – | drive with the remote control and with the tablet | Does the train follow quickly enough, and does it sound from the train? |
