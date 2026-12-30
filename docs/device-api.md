# Device API

Interface between web interface and firmware. HTTP paths, update and diagnostics belong
to this repository. The messages for programs and devices on `/ws` are the runtime API of
[BriCode](https://github.com/britronic-builds/bricode) (`docs/runtime-api.md` there,
decision E34); only the additions are described here.

## Transport

| Path | Purpose |
|---|---|
| `GET /` and static files | web interface from LittleFS (gzip) |
| `WS /ws` | control and state, JSON text messages |
| `WS /ws/log` | log stream (diagnostics): one text message per line, format as in the serial log; begins with the lines that are still stored |
| `GET /api/info` | version, board, uptime, heap – also available without a WebSocket |
| `GET /api/selftest` | report of the last self-test as text |
| `GET /diag` | diagnostics page, part of the firmware |
| `GET /update` | upload page (protected by a password) |
| `POST /update` | firmware or file system image (protected by a password) |

Name resolution by mDNS: `http://<device name>.local`.

### `GET /api/info`

JSON object, at most one second old:

| Field | Content |
|---|---|
| `version`, `commit`, `env`, `board` | state of the firmware and board |
| `name` | device name |
| `bootId` | random number per start; if it changes, the device was restarted |
| `uptimeMs`, `resetReason` | uptime, reason of the last restart |
| `partition` | running app slot (`app0`/`app1`) |
| `lastUpdate` | `none`, `onProbation` (not confirmed yet), `confirmed`, `rolledBack` |
| `updateProgress` | percent while an update is received or installed, otherwise -1 |
| `heapFree`, `heapMinimum`, `heapLargestBlock`, `psramFree` | memory in bytes (heap: internal RAM) |
| `webFiles` | the web interface is present in the file system |
| `wifiMode` | `off`, `connecting`, `client`, `accessPoint` |
| `ssid`, `ip`, `rssi` | Wi-Fi; `rssi` in dBm, only for `client` |
| `bssid`, `channel` | MAC address and channel of the connected access point, only for `client` (otherwise empty or 0) |

### `POST /update`

`multipart/form-data` with one file; login by HTTP Digest (Basic works too), user
`admin`. The device recognises from the content whether it is firmware or a file system
image. Answers as text: 200 (installed, restart follows), 400 (image rejected), 401, 403
(call from a foreign web page), 409 (another update is running). The device aborts when
no data arrives for 20 s or the upload takes longer than 5 min; it then closes the
connection. `?test=rollback` lets the new firmware fail on purpose at its first start;
the hardware acceptance uses that.

## Messages on `/ws`

The basis is the runtime API of BriCode: `hello`, `manifest`, `state`, `run`, `programs`,
`do`, `stop`, `program.*`, `settings.*`. The messages are handled in `lib/play`, which
also provides the program store (LittleFS, `/programs/<id>.json`).

Implemented are levels 0 to 2, still without the building block `ApiSession` of the
engine:

- `maxLevel` in the manifest is 2, and levels 0 to 2 can be chosen (E64). Limits in
  `hello`: 4096 bytes, 16 rules, 256 steps, depth 4, no variables.
- `do` knows `motor.run`, `motor.stop`, `light.set`, `rgb.set`, `stop.all`. During an
  update, a self-test and switching off with an empty battery (E37) it answers `busy`;
  `stop` always works.
- At most 8 stored programs, after that `storage-full`. A new file system image deletes
  them.
- `p1` to `p6` are the places of the picture chain. All stored programs can also be
  started on the display; `run` then names their identifier.
- A program keeps running when the tablet disappears. It ends with `stop`, the emergency
  stop on the display or the green button of the remote control, with an update and a
  self-test, and when what the trains can do changes (motor, light, top speed, speeds).
  If a train is merely not reachable, it keeps running.
- `settings` contains `level` (0 to 2), `lang` and `devices` with `speeds` per train
  (`slow`, `medium`, `fast`, 1 to 100 each, default 30/60/90). Everything is stored, the
  speeds with the remembered train. A new `manifest` follows, and a running program
  ends. Other settings give `bad-field`, also `max`: the top speed is changed by
  `x.brinode.motor`.
- Trains with a colour light have the own action `blink` (`act`, `args.color`, all
  colours except `off`).
- Minimum times (`hold` in the manifest, E48): default 0.5 s, `sound` 2 s, `blink` 1 s.
  `blink` takes turns with the colours (`changes: "rgb"`). While blinking, `state` names
  the colour as for `rgb.set`.
- If there is a train, the manifest also names the display as `display1` with the own
  actions `board`, `alight`, `load`, `unload` and the event `tapped`. In a program the
  action ends with the event (`until`), and driving trains stand still for that long
  (E45). With `do` the picture appears for trying out, 8 s at most, and no train halts.
  A rule can only begin with `tapped` from level 3 on, because the display can only be
  tapped while it shows a picture (E64).
- If there is a train, the manifest names every remembered remote control as `remote1`,
  `remote2`, … with the capability `buttons`: `a-plus`, `a-stop`, `a-minus`, `b-plus`,
  `b-stop`, `b-minus`. The green button is missing, it is the emergency stop. Every press
  is reported as `state` with `key: "button"` and the name as `value`, also without a
  program.
- While a program runs that waits for a plus or minus button anywhere (`when` or
  `wait.until`), this button does not change the speed. The red buttons always stop,
  and start their rule in addition (E64). Forgetting or pairing a remote control ends a
  running program; one that is merely not reachable does not.
- If the board has LEDs and there is a train, the manifest names them as `leds1` with
  `rgb` and the own actions `blink`, `pulse`, `chase` (each with `args.color`) and
  `rainbow` (without `args`). All have `changes: "rgb"`, `hold` 1 s, for `pulse` and
  `rainbow` 2 s. During the rainbow `state` names the value `none` for `rgb`. `rgb.set`
  and `blink` without `dev` are then ambiguous (`ambiguous-role`) if the train has a
  colour light as well (E60).
- Messages from the device are at most 5248 bytes long; the longest is the manifest.
- Messages to the device are at most 4224 bytes long. Above 256 bytes it accepts only
  one at a time, from all tablets together. What does not fit is not discarded silently:
  the device closes the connection and halts everything, also a running program, because
  the lost message could be `stop`.
- If the connection ends, the motors that this browser set last stop (E35).
- At most four connections. Calls from foreign web pages (`Origin`) are rejected.

Own messages of this project carry the prefix `x.brinode.`:

| `t` | Content | Effect |
|---|---|---|
| `x.brinode.get` | – | answer `x.brinode.state`, see below |
| `x.brinode.search` | `on`: `true`/`false` | start the search (ends by itself after 15 s) or end it |
| `x.brinode.connect` | `index`, `name` from `found` | connect and remember; the progress is in `found[].state` |
| `x.brinode.device` | `device`, plus any of `name`, `symbol`, for remote controls `step` (1–100), `greenStops`, `side` (0 = A, 1 = B) with `target` (identifier or `null`), for trains `locomotive` (`diesel`, `steam`; `bad-field` if the firmware makes no sounds) | change a remembered device, all or nothing; `locomotive` plays the horn of this train as a sample |
| `x.brinode.motor` | `motor`, `max` (10–100) | top speed, takes effect at once |
| `x.brinode.volume` | `volume` (0 off, 1 quiet, 2 loud) | only if the firmware makes sounds |
| `x.brinode.forget` | `device` | delete pairing and settings |

All go from the browser to the device and are answered with `ok` or `error`
(`lib/setup`). During an update and a self-test the device answers `busy`. Own error
codes: `x.running` (searching and connecting while a motor or program runs), `x.no-room`
(no free connection).

`x.brinode.state` contains `busy`, `searching`, `volume` (missing without sounds) and:

| Field | Content per entry |
|---|---|
| `found` | `name`, `kind` (`hub`, `remote`, `unknown`), `state` (`found`, `connecting`, `connected`, `failed`) |
| `devices` | remembered devices: `id`, `kind`, `role`, `name`, `symbol`, `online`, `battery` (if known); trains with `motors` (`id`, `port`, `max`) and `locomotive` (missing without sounds), remote controls with `step`, `greenStops`, `sides` (`target`, `owner`; empty = nothing) |
| `targets` | what a remote control can operate: `id`, `kind` (`motor`, `light`), `port`, `owner` |

`symbol` is `train`, `remote`, `car`, `truck`, `ship`, `plane`, `rocket` or `robot`. The
device does not report changes by itself: the page asks as long as it is open. Wi-Fi and
device name exist only on the display.

## Rules

- Several browsers at the same time are allowed; all receive the same state messages.
- If the list of devices changes (paired, connected, disconnected), the firmware sends a
  new `manifest`.
- The emergency stop (`stop`) sets, in addition to the safe state of the engine, all
  motors of all connected hubs to 0, also the ones without a role.
