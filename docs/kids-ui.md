# Programming for children

Concept, age levels, editor and simulator live in the repository
[BriCode](https://github.com/britronic-builds/bricode) (decision E34), so that other
projects can use them too:

- Concept and levels: `docs/concept.md` there
- Structure and embedding: `docs/architecture.md` there

This document only describes what BriNode contributes.

## Icon set

`web/iconset/`: pictures for train, hub, remote control with a marked button, modules
(servo, stepper motor, light) and for own actions. SVG, the same set as on the touch
display. The manifest assigns a picture to every paired device; parents can choose it
when pairing.

## Own pages in the parent area

`web/parent/`, hooked into the parent area of BriCode: pair and name devices, assign a
picture, top speed per train, assign a remote control, volume, diesel or steam locomotive
per train; links to update and diagnostics. Wi-Fi and device name exist only on the
display. The page uses the messages `x.brinode.*` from [device-api.md](device-api.md).

## What a child sees with a train

| Level | Content with train hub and remote control |
|---|---|
| 0 Trying out | train back · stop · forward, colour of the hub LED |
| 1 Picture chain | train drives (turtle · dog · hare), stop, wait, colour, sound on the M5Stack, repeat |
| 2 When-then | several rows, each with a trigger in front: start, button of the remote control (not the green one, E64). Later: colour (with a colour sensor module), button on the display |
| 3 Blocks | in addition numbers, variables, comparisons |

Size: the editor is served gzip-compressed from LittleFS (below 300 kB without Blockly,
below 1.2 MB with Blockly); the file system partition of the Core2 has room for it.
