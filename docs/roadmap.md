# Roadmap and work packages

Every work package (WP) is cut for **one** implementation session. A package is written
out in `docs/workpackages/` before it starts; the ones that are not started yet are
outlined here. Finished packages are removed from `docs/workpackages/`; what they
delivered is described by the code, [STATUS.md](STATUS.md) and
[decisions.md](decisions.md).

## Milestones

| | Goal | Acceptance by the project owner |
|---|---|---|
| **M1** | Connect and test hub and remote control on the touch display; update over Wi-Fi | The train drives by display and by remote control; new firmware installed without USB |
| **M2** | Programs on the device (BriCode engine), trying out on the tablet | An example program loaded from the tablet keeps running without the tablet |
| **M3** | Children's editor from BriCode on the device, level 1, later 2 and 3 | A child builds a picture chain itself and starts it on the real train |
| **M4** | M5 modules (servo, stepper, light, sensors) | Switch/barrier set by a program |
| **M4b** | Several M5Stacks, one main device | A picture chain drives the train and switches the light on the second M5Stack |
| **M5** | Publication | Library in the Arduino Library Manager |

## Work packages

Repository **L** = BriSignal, **A** = BriNode. The children's programming itself
(contracts, engine, editor, simulator) is built in the repository BriCode with packages
of its own, KB-01 to KB-09 (`docs/roadmap.md` there); only the packages for embedding it
are listed here.

| WP | Repo | Title | Needs | State |
|---|---|---|---|---|
| WP-01 | L | Repository skeleton and protocol codec | – | done |
| WP-02 | L | BLE transport, scanner, hub | WP-01 | done |
| WP-03 | L | Device classes, remote control, several hubs | WP-02 | done |
| WP-10 | A | Firmware skeleton, boards, LVGL, logger, CI | – | done |
| WP-11 | A | Wi-Fi, OTA update, log stream, diagnostics | WP-10 | done |
| WP-12 | A | Pairing and testing on the touch display | WP-03, WP-10, WP-11 | done |
| WP-13 | A | Remote control drives the train, remember pairings | WP-12 | done |
| WP-14 | A | Make touch operation reliable (measure, no tap lost) | WP-12 | done |
| WP-21 | A | Embed BriCode: adapter engine ↔ device registry, manifest from the list of devices, host tests | KB-02, WP-13 | partly, in WP-25 |
| WP-22 | A | Network API: runtime API over WebSocket, program store, own messages (pairing, settings) | KB-03, WP-11, WP-21 | partly, in WP-25 and WP-28 |
| WP-23 | A | Deliver the editor: web package from BriCode into the file system, icon set for trains, own pages in the parent area | KB-06, WP-22 | partly, in WP-24 and WP-28 |
| WP-24 | A | Trying out from the tablet (level 0): runtime API without programs, web page on the device (E35) | WP-13, KB-04 | done |
| WP-25 | A | Run the picture chain (level 1): embed the engine, store programs (E38) | WP-24, KB-02 | done |
| WP-30 | A | When-then (level 2): buttons of the remote control as triggers (E64) | WP-25, KB-07 | done, hardware check open |
| WP-33 | A | Start and stop programs on the touch display | WP-25 | done |
| WP-26 | A | Built-in LEDs of the M5Stack: colours, blinking, pulsing, running light, rainbow | WP-25 | done |
| WP-27 | A | Train sounds: starting, motor, braking, horn, bell | WP-25, WP-29 | done |
| WP-29 | A | Pictures to tap on the display in the picture chain: boarding, alighting, loading, unloading | WP-25, KB-06 | done |
| WP-28 | A | Set up devices from the tablet, child lock on the display | WP-25 | done |
| WP-40 | A | Module framework and Servo2 | WP-21 | open |
| WP-41 | A | Stepper motor module | WP-40 | open |
| WP-42 | A | RGB light and stationary sensors | WP-40 | open |
| WP-43 | A | If needed: a small ESP32 without a display as a satellite (own build environment without `ui`) | WP-42, WP-45 | open |
| WP-44 | A | Saving power for operation in the train (display off, battery display, low voltage, auto power off) | WP-13 | done |
| [WP-45](workpackages/WP-45-fw-satellite-link.md) | A | Connection to further M5Stacks: light, sound and display at the station ([satellites.md](satellites.md)) | WP-25, WP-27, WP-29, WP-44 | written out, needs a second M5Stack |
| [WP-46](workpackages/WP-46-satellite-setup.md) | A | Set up further M5Stacks on the tablet | WP-28, WP-45 | written out, needs a second M5Stack |
| WP-47 | A | Trains at the satellite: the M5Stack in the train passes hub, motor and speaker on to a stationary main device | WP-46 | open |
| WP-48 | A | [Base X](base-x.md): driver for 4 EV3 motors with encoders and 2 servos | WP-25 | open, needs Base X and EV3 motors |
| WP-49 | A | Vehicle on the Base X: driving and turning as tiles, without a LEGO hub | WP-48 | open, needs Base X and EV3 motors |
| WP-51 | A | Web installer: install the firmware from the project's web site or from GitHub by choosing the serial port in the browser, like WLED does it. Possible basis: ESP Web Tools over Web Serial. To be settled: where the finished firmware and file system images lie (release files), one image per board, and how a new device gets into the Wi-Fi afterwards (today on the display or through its own access point, E19) | WP-50 | open |
| WP-50 | L+A | Publication: documentation, examples, registry, release procedure | everything | open |

## Order

```
Several M5Stacks:     WP-45, then WP-46
                      WP-40, WP-42            barrier, lamps, sensors; also possible before WP-45
                      WP-47                   only with several trains or a stationary main device
Base X:               WP-48, then WP-49       as soon as Base X and EV3 motors are there, independent of WP-45
Rest of WP-21..23:    with KB-03 (ApiSession) and the further levels of the editor
Publication:          WP-50, then WP-51       once the repositories have moved
```

- The packages in BriCode need no hardware.
- Sessions in the same repository work on separate branches; `docs/STATUS.md` is updated
  at the end of every package.

## Starting a session

Text of the task per session (template):

> Read `CLAUDE.md` and implement work package `docs/workpackages/WP-XX-….md` completely.
> Work on branch `wp/XX-…`, open a pull request at the end and update `docs/STATUS.md`.
