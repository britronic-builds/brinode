"""Adds the hardware checks as targets, see hw_check.py:

pio run -e core2 -t hwcheck          self-test on the device, over USB
pio run -e core2 -t hwcheck-auto     the same without the steps that need a person
pio run -e core2 -t hwcheck-net      network and updates, over Wi-Fi
pio run -e core2 -t hwcheck-net-<step>   one step of it, e.g. hwcheck-net-browser-update
pio run -e core2 -t hwcheck-lego     self-test with train and remote control, over USB
pio run -e core2 -t hwcheck-lego-open    the same without what has passed before
pio run -e core2 -t hwcheck-lego-net     updates while both are connected, USB and Wi-Fi
pio run -e core2 -t hwcheck-lego-net-<step>  one step of it
pio run -e core2 -t hwcheck-remote   the remote control drives the train, over USB
pio run -e core2 -t hwcheck-remote-open      the same without what has passed before
pio run -e core2 -t hwcheck-remote-restart   both come back after a restart
pio run -e core2 -t hwcheck-play     this PC drives the train like a tablet, USB and Wi-Fi
pio run -e core2 -t hwcheck-touch    counts lost taps, needs a person, over USB
pio run -e core2 -t hwcheck-touch-open   the same without what has passed with this firmware
pio run -e core2 -t hwcheck-touch-battery    on battery, results over Wi-Fi
pio run -e core2 -t hwcheck-sound    horn and driving noise, a person listens, over USB
pio run -e core2 -t hwcheck-sound-auto   the same without the questions
pio run -e core2 -t hwcheck-power    cable detection and current, results over Wi-Fi
pio run -e core2 -t hwcheck-power-runtime    how long the battery lasted, after it ran empty
pio run -e core2 -t hwcheck-leds     built-in lamps, a person looks at them, over USB
pio run -e core2 -t hwcheck-leds-auto    the same without the question
"""

import sys
from pathlib import Path

Import("env")  # noqa: F821  (provided by PlatformIO)

env = env  # noqa: F821
sys.path.insert(0, str(Path(env.subst("$PROJECT_DIR")) / "scripts"))
from lego_check import LegoNetworkCheck  # noqa: E402
from network_check import NetworkCheck  # noqa: E402

SCRIPT = '"$PYTHONEXE" "$PROJECT_DIR/scripts/hw_check.py" '


def add(name, arguments, description):
    env.AddCustomTarget(
        name=name,
        dependencies="$BUILD_DIR/${PROGNAME}.bin",  # installed again over the air
        actions=SCRIPT + arguments,
        title=name,
        description=description,
    )


# Not for the -ota environments: they contain the same firmware.
if not env.subst("$PIOENV").endswith("-ota"):
    device = 'device --env $PIOENV --port "$UPLOAD_PORT"'
    add("hwcheck", device, "Run the self-test on the connected device and judge the result")
    add("hwcheck-auto", device + " --skip-manual", "Self-test without the manual steps")
    add("hwcheck-net", "network --env $PIOENV", "Check network and updates over Wi-Fi")
    for step in NetworkCheck.STEPS:
        add("hwcheck-net-" + step.replace("_", "-"), f"network --env $PIOENV --only {step}",
            f"Only this step: {step}")
    lego = 'lego --env $PIOENV --port "$UPLOAD_PORT"'
    add("hwcheck-lego", lego, "Self-test with train and remote control")
    add("hwcheck-lego-open", lego + " --only-open", "Only what has not passed before")
    lego = 'lego-network --env $PIOENV --port "$UPLOAD_PORT"'
    add("hwcheck-lego-net", lego, "Updates while train and remote control are connected")
    for step in LegoNetworkCheck.STEPS:
        add("hwcheck-lego-net-" + step.replace("_", "-"), f"{lego} --only {step}",
            f"Only this step: {step}")
    remote = 'remote --env $PIOENV --port "$UPLOAD_PORT"'
    add("hwcheck-remote", remote, "The remote control drives the train")
    add("hwcheck-remote-open", remote + " --only-open", "Only what has not passed before")
    add("hwcheck-remote-restart", 'remote-restart --env $PIOENV --port "$UPLOAD_PORT"',
        "Train and remote control come back after a restart")
    add("hwcheck-play", 'play --env $PIOENV --port "$UPLOAD_PORT"',
        "This PC drives the train like a tablet")
    touch = 'touch --env $PIOENV --port "$UPLOAD_PORT"'
    add("hwcheck-touch", touch, "Count lost taps, at rest and during a search")
    add("hwcheck-touch-open", touch + " --only-open", "Only what has not passed before")
    add("hwcheck-touch-battery", 'touch-battery --env $PIOENV --port "$UPLOAD_PORT"',
        "Count lost taps without USB cable")
    sound = 'sound --env $PIOENV --port "$UPLOAD_PORT"'
    add("hwcheck-sound", sound, "Play horn and driving noise, a person listens")
    add("hwcheck-sound-auto", sound + " --skip-manual", "The same without the questions")
    add("hwcheck-power", 'power --env $PIOENV --port "$UPLOAD_PORT"',
        "Cable detection and current from the battery")
    add("hwcheck-power-runtime", 'power-runtime --env $PIOENV --port "$UPLOAD_PORT"',
        "How long the battery lasted, after it ran empty")
    leds = 'leds --env $PIOENV --port "$UPLOAD_PORT"'
    add("hwcheck-leds", leds, "Show colors and effects on the lamps, a person looks")
    add("hwcheck-leds-auto", leds + " --skip-manual", "The same without the question")
