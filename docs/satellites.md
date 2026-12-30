# Several M5Stacks together (main device and satellites)

As of 2026-12-30, planning only. Nothing here has been built or measured. Decisions: E51 to E54, E56 and
E64 to E66 in [decisions.md](decisions.md). Implementation: [WP-45](workpackages/WP-45-fw-satellite-link.md),
[WP-46](workpackages/WP-46-satellite-setup.md), [WP-47](workpackages/WP-47-trains-at-satellites.md).

## Where an M5Stack can be

An M5Stack does not have to ride on a train. All of these are equal, and the firmware is the same:

| Setup | M5Stacks | Available |
|---|---|---|
| **Control desk or device beside the track.** It reaches the LEGO hubs and remote controls over Bluetooth, up to 4 together | 1 | today; more than one hub was only tested on the host |
| **On the train.** Sound, display and LED bar ride along | 1 | today |
| **Control desk plus station.** One M5Stack has the trains, another one lamps, gate and station display | 2 | WP-45, WP-46 |
| **Station plus one on every train.** For example gates and lamps at the station, and three trains with sound and display of their own | 4 | WP-47 |

A single M5Stack is the normal case and needs no satellites. Several trains do not need them either.
Satellites are an option for more places: a gate far from the desk, or sound and display on each train.

## The goal

- The tablet shows one page. Trains, lamps, gate and station display are tiles there, no matter which
  M5Stack they belong to.
- A picture chain can mix them: train drives, gate closes, wait, gate opens, station lights up.
- Several trains drive at the same time, each with the sound of its own M5Stack.
- "Get on" can appear on the display in the train or on the one at the station.
- The stop button on any of the devices stops everything.

## Roles

| | Main device (master) | Satellite (slave) |
|---|---|---|
| Task | programs, web page, settings, and devices of its own | offers its own devices and carries out commands |
| Number | exactly one per group | up to 4 |
| Place | anywhere: desk, station, train | anywhere: station, gate, train |
| Programs | run here | none |
| LEGO over Bluetooth | up to 4 hubs and remote controls | WP-45: off. From WP-47 up to 4 of its own |
| Display | as before | name, link to the main device, stop, scenes; options behind the child lock |
| Firmware | the same | the same |

- **Every device can be either.** The role is chosen under "Options" and takes effect after a restart. Every
  device starts out as a main device, so nothing changes without satellites.
- The change can be undone at any time. Pairings and programs of a device stay stored while it is a
  satellite, so a train can be used on its own again.
- The role is chosen by a person and never changes by itself. If the main device is missing, no satellite
  takes over: two devices that both think they are in charge would be worse than a train that stands still.
- Two main devices in the same Wi-Fi are two independent groups. A satellite belongs to exactly one.

**Which one should be the main device?** The one that is always on. With one train that can be the M5Stack on
the train. With several trains it is better a stationary one with a power supply: if the battery of the main
device is empty, everything stops.

### Example: station and three trains

```
 Tablet ──Wi-Fi──► Station (main device): programs, web page, gates, lamps, bell
                     │ Wi-Fi
                     ├──► M5Stack on train 1 ──Bluetooth──► LEGO hub 1
                     ├──► M5Stack on train 2 ──Bluetooth──► LEGO hub 2
                     └──► M5Stack on train 3 ──Bluetooth──► LEGO hub 3
```

This uses three of the four satellites. The limit of 4 comes from the memory of the main device and from
keeping the traffic small; it is a constant and can grow once it has been measured.

## Radio: Wi-Fi with UDP

Between M5Stacks, Wi-Fi is easier than Bluetooth:

- Wi-Fi with a connection to the house runs on every device already. For Bluetooth each satellite would
  need a second, new role as a peripheral, and that code needs instruction RAM, of which about 2 kB are free.
- The main device has 4 Bluetooth connections. Three satellites, a train and a remote control would be 5.
- The access points of the house cover the whole layout; the main device alone may not reach every room.

Bluetooth stays for what needs it: LEGO hubs and remote controls.

| Way | Assessment |
|---|---|
| **UDP in the common Wi-Fi** | Chosen. Different access points and channels in the house do not matter. One socket without a task of its own, so little internal RAM. |
| Bluetooth | See above. |
| ESP-NOW | Both devices must be on the same channel. With several access points in a house, train and station may be on different channels. According to Espressif, receiving beside Bluetooth is stable only in station mode and not supported otherwise; that rules out the main device's own access point. |
| WebSocket or MQTT | TCP buffers per connection from the scarce internal RAM, and MQTT needs a broker. One lost TCP packet holds up all that follow, while we only care about the latest state. |
| Cable (I²C, RS485) | Possible for fixed parts, not for the train. |

Sources: [RF Coexistence](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-guides/coexist.html),
[ESP-NOW](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/api-reference/network/esp_now.html)
(ESP-IDF 5.5.5, read 2026-12-29).

**Reaction time.** With Bluetooth, the power saving of Wi-Fi must stay on. The access point then holds packets for
such a device back for a short time. Up to a few hundred milliseconds are expected; WP-45 measures it.
That is enough for light, gate, sound and driving. "Stop exactly at the mark" needs a sensor on the train
that its own M5Stack evaluates, not one at the station.

**Without the home network.** The main device opens its own access point, as today. Satellites remember its name and
password as a second network when they are paired. Espressif calls access point mode beside Bluetooth
supported but not stable, so with satellites this is the fallback, not the normal case. A main device without
LEGO devices of its own does not have that problem. The number of allowed clients must cover tablet and
satellites; WP-45 sets it explicitly.

## Protocol

JSON in UDP, at most 1200 bytes per packet (no fragmentation), port 4210. Every message carries `v` (1), `t`,
`from` (ID made from the MAC address) and `boot` (random number per start).

What is sent is always the **complete wanted state**, not single commands. A lost packet does no harm, the next
one contains everything.

| `t` | Direction | Content |
|---|---|---|
| `search` | main → all | who is there? Only during a search from the tablet |
| `here` | satellite → all, then only to the main device | name, board, firmware, main device it belongs to. After the start every 2 s until the main device answers |
| `join`, `leave` | main → satellite | pair, to be confirmed at the display of the satellite; end the pairing |
| `devices` | satellite → main | its devices: ID, capability, name, picture, choices; with `rev`, again after every change |
| `want` | main → satellite | `rev`, wanted state of all devices, counters for one-time actions (sound, scene) |
| `is` | satellite → main | confirmed `rev`, measured values, counters for events (button, tapped, light barrier, stop) |

- After a change the packet goes out at once and is repeated after 50, 100, 200 ms until the other side
  confirms the `rev`. Otherwise every 500 ms as a sign of life.
- Counters instead of "honk now": a repeated packet does not honk twice, a lost one is made up for.
- If nothing arrives for 2 s, the other side counts as disconnected.
- Packets with an older `rev` or from another main device are dropped. With another major version `v` the
  satellite appears on the tablet as "update needed" and is not controlled.
- **No protection against strangers in the Wi-Fi.** This equals `/ws`, which anyone in the home network can use
  today. The confirmation at the display only prevents pairing by accident.

## When something fails

| Case | Main device | Satellite |
|---|---|---|
| Link to one satellite lost | its devices in the manifest `online: false`, the program goes on, its actions there fail. Other satellites and trains are not affected | motors and sounds off, scene closed; light and gate stay |
| Link back | sends the wanted state of light, color, position | carries it out; motors stay off, one-time actions are not made up for |
| Program waits for an event of the satellite (scene, light barrier) | keeps waiting and shows the scene again after the return; stop ends the wait | – |
| Stop at the satellite | emergency stop as at its own display | halts its own motors at once, reports `stop` until confirmed |
| Main device restarts or its battery is empty | program is over, everything starts afresh | as "link lost", so all trains at satellites stop |
| LEGO hub of a satellite lost | its train `online: false`, as with a hub of its own | searches for it, as the main device does today |
| Update of the main device | as today, with an emergency stop for all before | as stop |

## In the firmware

```
play, setup, ui ─► devices ◄─ satellite ─► core/datagram_channel.h ◄─ net (UDP)
```

- `lib/satellite`, plain C++ with host tests, has two halves. In the main device, `RemoteDevices` adds a stand-in
  to the device registry for every reported device (`sat-<mac>-<n>`). In the satellite, `DeviceServer`
  applies the wanted state to its own devices. The rest of the firmware does not notice whether a lamp
  is here or at the station.
- The UDP socket is in `net`, does not block and is read in every tick. No new task.
- Through the stand-ins, `DeviceRegistry::stopAll()` also reaches the satellites; their packet goes out at once.
- **`lib/play` only knows paired LEGO hubs, one loudspeaker, one display and one LED bar today**
  (`devicesOf()`, `findOnly()`, `kDisplayRole`, `kLedsRole`). This is
  extended to roles of any device. Without that change a second loudspeaker would already take the sound
  away from all trains.
- The main device assigns roles when pairing and stores them: `lamp1`, `gate1`, `speaker2`, `display2`, `leds2`. The roles
  of the main device stay, existing chains keep working.
- Sounds: a train sounds from the M5Stack that its LEGO hub is connected to (E66). For a train of the main
  device that is the main device, as today. Diesel or steam is chosen per train (E50), not per loudspeaker.
- The registry has room for 32 devices. Four satellites with up to 8 devices each need more; WP-45 raises it
  to 48.

### Trains at satellites (WP-47)

- **A train stays the same train wherever its hub is connected.** The stand-in of a LEGO device keeps the ID
  with the address of the hub (`lego-…`) instead of `sat-…`. Role, name, speeds and kind of locomotive
  belong to that ID, so chains with `train1` keep working when the train gets an M5Stack of its own or
  loses it.
- While a satellite has a hub, the main device does not search for it.
- Each satellite connects to its own hub, so it does not use up a connection of the main device.
- **Remote controls are evaluated only at the main device.** A remote control may be connected to any of the
  M5Stacks; a satellite passes its buttons on. So one remote control can drive any train, and "someone
  drives by hand" ends a program as it does today. Stopping by remote control also takes this way; if the
  link is broken, the motors stop by themselves after 2 s. Stop on the display of a satellite acts at once.
- The sound of driving is calculated on the satellite from the speed of its own motor. Nothing but the
  wanted speed goes over Wi-Fi.

### Contracts

BriCode needs **no change**: `rgb`, `light`, `position`, `sound`, sensors, custom actions and `online` exist,
and its engine takes up to 32 devices.
"Wait until the train is at the station" works in the picture chain as a custom action with `until` (K55), "when
the train comes, close the gate" needs level 2 (KB-07). Only pictures are missing.

### Memory

Calculated from examples with names of 24 characters, display and LED bar on every M5Stack, not measured:

| Manifest as JSON | Devices | Size |
|---|---|---|
| 1 train, no satellite | 3 | 1.8 kB |
| 1 train, station with lamp, gate and bell | 8 | 3.4 kB |
| station with lamp, 2 gates and bell, 3 trains with an M5Stack each | 15 | 6.9 kB |
| the same with 4 trains | 18 | 8.6 kB |

The buffer has 4096 bytes today, too little from the second satellite on. It grows to 12 kB, as does the one for
outgoing messages, and the working memory of the engine as measured; all of it is in PSRAM. The real limit is
the internal RAM of the main device (its low with LEGO, Wi-Fi and web page was last close to the permitted
15 kB). Goal for WP-45: at most 2 kB more. A satellite in a train has Bluetooth, Wi-Fi and sound, but neither web
page nor programs, so it needs less than a main device does today.

## Hardware

| Place | Enough for the start | Later |
|---|---|---|
| Station or control desk | One Core2 for AWS alone (E56): LED bar as light or signal, display for getting on and loading. The loudspeaker (bell) comes at no extra effort | LED strip at Port B (WP-42) |
| Gate, points | – | Servo at a unit on Port A (WP-40) |
| Train | A Core2 on every train that shall have sound and display of its own; other trains need none | Colour sensor at Port A (WP-42) |
| Detecting the train | – | Light barrier or ToF unit at the track (WP-42) |

A small ESP32 without display (AtomS3 or similar) becomes a satellite with WP-43. Use a power supply for
stationary devices: the battery lasts only a few hours.
