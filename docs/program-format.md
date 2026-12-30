# Program format

The program format is a contract of the repository
[BriCode](https://github.com/britronic-builds/bricode) (decision E34):
`docs/program-format.md` there, binding as `spec/program.schema.json`. Changes are made
there.

For this repository the following stays fixed:

## Reference to devices

`dev` in a program is a **role ID** (`train1`, `sensor1`, `lamp1`, `servo3`), not the BLE
address. The mapping from role to real device is part of the device configuration of the
firmware (pairings). This keeps a program valid when a hub is exchanged. The firmware
passes the roles and their capabilities on to BriCode in the device manifest
(`docs/device-manifest.md` there).

The device assigns roles when pairing: `train1`, `train2` … for hubs, `remote1` … for
remote controls, the smallest free number each. The role of a hub stands for the hub
together with everything plugged into it: `motor.run` with `train1` means its motor (E28).

## Mapping of the capabilities

| Capability in the firmware | Capability in the manifest |
|---|---|
| `motor`, `light`, `rgb`, `buttons` | same name |
| `colorSensor`, `distanceSensor` | `color-sensor`, `distance-sensor` |
| `servo` | `position` |
| `stepper` | own actions (`custom`) |

Buttons of the remote control are called `a+`, `a-`, `a.stop`, `b+`, `b-`, `b.stop`,
`green` in the manifest. Colours follow the colour numbers of the LEGO protocol. The
firmware reports distances in millimetres; the unit is in the manifest.
