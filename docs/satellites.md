# Several M5Stacks together (main device and satellites)

As of 2026-12-29, planning only. Nothing here has been built or measured. Decisions: E51 to E56 in
[decisions.md](decisions.md). Implementation: [WP-45](workpackages/WP-45-fw-satellite-link.md),
[WP-46](workpackages/WP-46-satellite-setup.md), WP-47 ([roadmap.md](roadmap.md)).

## The goal

- One M5Stack rides on the train, a second one stands at the station, a third one at the gate. The tablet
  still shows one page. Lamps, gate and station display are tiles there, just like the train.
- A picture chain can mix them: train drives, gate closes, wait, gate opens, station lights up.
- "Get on" can appear on the display in the train or on the one at the station.
- The stop button on any of the devices stops everything.

## Roles

| | Main device (master) | Satellite (slave) |
|---|---|---|
| Task | LEGO devices, programs, web page, settings | offers its own devices and carries out commands |
| Number | exactly one per layout | up to 4 |
| Programs | run here | none |
| Bluetooth | on | off until WP-47 |
| Display | as before | name, link to the main device, stop, scenes; options behind the child lock |
| Firmware | the same | the same, switched under "Options" |

Nothing changes without satellites: every device starts out as a main device.

**The main device is the Core2 on the train at first.** The connection to the LEGO hub, the programs and the
address that the tablet knows are already there. The price: if its battery is empty, the station stops
working too. A main device with a power supply at the station is the better solution for several trains.
For that, the Core2 on the train has to be a satellite and pass its motor on, which is WP-47.

## Radio: Wi-Fi with UDP

| Way | Assessment |
|---|---|
| **UDP in the common Wi-Fi** | Chosen. Wi-Fi runs on every device already. Different access points and channels in the house do not matter. One socket without a task of its own, so little internal RAM. |
| ESP-NOW | Both devices must be on the same channel. The house has several access points with the same name (WP-11), so train and station may be on different channels. According to Espressif, receiving beside Bluetooth is stable only in station mode and not supported otherwise; that rules out the main device's own access point. |
| WebSocket or MQTT | TCP buffers per connection from the scarce internal RAM, and MQTT needs a broker. One lost TCP packet holds up all that follow, while we only care about the latest state. |
| Bluetooth | The four connections of the main device are for trains and remote controls. |
| Cable (I²C, RS485) | Possible for fixed parts, not for the train. |

Sources: [RF Coexistence](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-guides/coexist.html),
[ESP-NOW](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/api-reference/network/esp_now.html)
(ESP-IDF 5.5.5, read 2026-12-29).

**Reaction time.** With Bluetooth, the power saving of Wi-Fi must stay on. The access point then holds packets for
the main device back for a short time. Up to a few hundred milliseconds are expected; WP-45 measures it.
That is enough for light, gate and sound. "Stop exactly at the mark" therefore needs a sensor on the train,
not one at the station.

**Without the home network.** The main device opens its own access point, as today. Satellites remember its name and
password as a second network when they are paired. Espressif calls access point mode beside Bluetooth
supported but not stable, so with satellites this is the fallback, not the normal case. The number of allowed
clients must cover tablet and satellites; WP-45 sets it explicitly.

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
| Link lost | devices in the manifest `online: false`, the program goes on, its actions there fail | motors and sounds off, scene closed; light and gate stay |
| Link back | sends the wanted state of light, color, position | carries it out; motors stay off, one-time actions are not made up for |
| Program waits for an event of the satellite (scene, light barrier) | keeps waiting and shows the scene again after the return; stop ends the wait | – |
| Stop at the satellite | emergency stop as at its own display | halts its own motors at once, reports `stop` until confirmed |
| Main device restarts | program is over, everything starts afresh | as "link lost" |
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
- **`lib/play` only knows paired LEGO hubs, one loudspeaker and one display today** (`devicesOf()`,
  `findOnly(Sound)`, `kDisplayRole`). This is extended to roles of any device. Without that change a second
  loudspeaker would already take the sound away from all trains.
- The main device assigns roles when pairing and stores them: `lamp1`, `gate1`, `speaker2`, `display2`. The roles
  of the main device stay, existing chains keep working.
- Sounds: every train belongs to the loudspeaker that rides on it, for now always the one of the main device.
  Diesel or steam is chosen per train (E50), not per loudspeaker.

### Contracts

BriCode needs **no change**. `rgb`, `light`, `position`, `sound`, sensors, custom actions and `online` exist.
"Wait until the train is at the station" works in the picture chain as a custom action with `until` (K55), "when
the train comes, close the gate" needs level 2 (KB-07). Only pictures are missing.

### Memory

Calculated from examples with names of 24 characters and all capabilities, not measured:

| Manifest as JSON | Devices | Size |
|---|---|---|
| 4 trains, no satellite | 5 | 2.6 kB |
| 1 train, 1 satellite (display, lamp, gate, loudspeaker) | 6 | 2.1 kB |
| 1 train, 3 satellites | 14 | 4.3 kB |
| 4 trains, 3 satellites | 17 | 5.9 kB |

The buffer has 4096 bytes today, too little from three satellites on. It grows to 8 kB, as does the one for
outgoing messages, and the working memory of the engine as measured; all of it is in PSRAM. The real limit is
the internal RAM of the main device (its low with LEGO, Wi-Fi and web page was last close to the permitted
15 kB). Goal for WP-45: at most 2 kB more.

## Hardware

| Place | Enough for the start | Later |
|---|---|---|
| Station | The existing second Core2 for AWS alone (E56): LED bar as light or signal, display for getting on and loading. The loudspeaker (bell) comes at no extra effort | LED strip at Port B (WP-42) |
| Gate, points | – | Servo at a unit on Port A (WP-40) or at a [Base X](base-x.md) (WP-48) |
| Detecting the train | – | Light barrier or ToF unit at the track (WP-42) |

A small ESP32 without display (AtomS3 or similar) becomes a satellite with WP-43. Use a power supply: the
battery lasts only a few hours there, too.
