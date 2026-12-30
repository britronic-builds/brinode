# BriNode

**English** | [Deutsch](README.de.md)

Firmware for the M5Stack Core2 and CoreS3 (ESP32) that controls LEGO® Powered Up trains and
models over Bluetooth: by touch on the device, in the browser of a tablet, with the Powered
Up remote control or with programs that children build from pictures (BriCode). Servos,
stepper motors and further lights are planned. BriNode is the firmware of the BriTronic
project.

> LEGO® is a trademark of the LEGO Group, which does not sponsor, authorize or endorse
> this project.

**Status:** early, but in use: driving by touch, tablet and remote control, sounds, light
and picture programs work on a Core2 with a real train. The CoreS3 is only compiled, not
tested. Details: [docs/STATUS.md](docs/STATUS.md). Building and flashing:
[firmware/README.md](firmware/README.md).

## What the system is meant to do

| Milestone | Function |
|---|---|
| M1 | Find, connect and test train hub and remote control on the touch display |
| M2 | Programs run on the device; web interface with a live driver's desk |
| M3 | Program editor for children (picture chain → when-then → Blockly) |
| M4 | M5Stack modules: servos, stepper motors, light, own sensors |
| M5 | Publication (Arduino Library Manager, documentation, examples) |

## Where the M5Stack goes

It does not have to ride on the train. The firmware is the same everywhere:

- **As a control desk or beside the track:** it reaches the LEGO hubs over Bluetooth.
- **On the train:** sound, display and light ride along.
- **Several together (planned):** for example one at the station for gates and lamps and one on
  each of three trains. Every device can be the main device or a satellite; they talk over
  Wi-Fi. Details: [docs/satellites.md](docs/satellites.md).

## Repositories

| Repository | Content |
|---|---|
| `britronic-builds/brinode` (this one) | Overall documentation, firmware, icon set and own pages of the web interface |
| [britronic-builds/brisignal](https://github.com/britronic-builds/brisignal) | BriSignal: stand-alone Arduino library for the LEGO Wireless Protocol 3 |
| [britronic-builds/bricode](https://github.com/britronic-builds/bricode) | BriCode: programming for children for any device: contracts, interpreter, editor, simulator |

Why they are split this way: [docs/architecture.md](docs/architecture.md#repositories).

## Documentation

| Document | Content |
|---|---|
| [CLAUDE.md](CLAUDE.md) | Entry point and rules for everyone who changes the repository |
| [docs/research.md](docs/research.md) | Research results, libraries, sources |
| [docs/architecture.md](docs/architecture.md) | System architecture, repositories, layers |
| [docs/hardware.md](docs/hardware.md) | M5Stack variants, modules, LEGO devices |
| [docs/satellites.md](docs/satellites.md) | Several M5Stacks: main device and satellites (planned) |
| [docs/base-x.md](docs/base-x.md) | M5Stack Base X: findings, not pursued |
| [docs/kids-ui.md](docs/kids-ui.md) | Programming for children: what this repository contributes (the concept is in BriCode) |
| [docs/program-format.md](docs/program-format.md) | Reference to devices and mapping of the capabilities (the program format is in BriCode) |
| [docs/device-api.md](docs/device-api.md) | Interface between web interface and device |
| [docs/roadmap.md](docs/roadmap.md) | Milestones, work packages, dependencies |
| [docs/workpackages/](docs/workpackages/) | One task per implementation session, for packages that are not finished |
| [docs/decisions.md](docs/decisions.md) | Decisions taken and open questions |

License: [GPL-3.0](LICENSE), with an additional permission for the binary libraries of
Espressif. Fonts and libraries keep their own licenses, see [NOTICE](NOTICE).
