"""Hardware check from the PC, in parts that can run on their own.

device   Over USB: serial log format, version and commit of the running firmware, then the
         self-test on the device. Waits until the device is in the Wi-Fi network and
         creates secrets.ini.
network  Over Wi-Fi, no USB needed: log streams and updates over the air
         (network_check.py). Uses secrets.ini; --only runs a single step.
lego     Over USB: the self-test with train and remote control, needs a person. --only-open
         leaves out what passed before.
lego-network  Over USB and Wi-Fi: updates while train and remote control are connected
         (lego_check.py).
remote   Over USB: the remote control drives the train, needs a person. --only-open as above.
remote-restart  Over USB: restarts the device; train and remote control have to come back by
         themselves (remote_check.py).
play     Over USB and Wi-Fi: this PC drives the train like a tablet, a person holds it
         (play_check.py).
touch    Over USB: a person taps 60 times, the device counts lost taps (touch_check.py).
touch-battery  The same without the cable, results over Wi-Fi. Only recorded.
sound    Over USB: plays horn and driving noise; a person says whether they are right
         (sound_check.py). --skip-manual leaves out the questions.
power    Over USB, then Wi-Fi: cable detection, current with bright, dim and dark display
         (power_check.py). Needs a person.
power-runtime  Over USB: how long the last run on battery was; it must have ended empty.
leds     Over USB: colors and effects of the built-in lamps, likewise (leds_check.py).

Every part ends within eight minutes with a line that says PASS or FAIL. Output also goes to
.pio/hwcheck/<part>[-<step>].log, together with the device log.
Exit code 0 only if everything passed.

Usage:  pio run -e core2 -t hwcheck          (-t hwcheck-auto: without manual steps)
        pio run -e core2 -t hwcheck-net      (-t hwcheck-net-browser-update: one step)
        pio run -e core2 -t hwcheck-lego     (-t hwcheck-lego-open: only what has not passed)
        pio run -e core2 -t hwcheck-lego-net (-t hwcheck-lego-net-motor-stop: one step)
        pio run -e core2 -t hwcheck-remote   (-t hwcheck-remote-open: only what has not passed)
        pio run -e core2 -t hwcheck-remote-restart
        pio run -e core2 -t hwcheck-play
        pio run -e core2 -t hwcheck-touch    (-t hwcheck-touch-battery: on battery)
        pio run -e core2 -t hwcheck-sound    (-t hwcheck-sound-auto: without the questions)
        pio run -e core2 -t hwcheck-power    (-t hwcheck-power-runtime: after it ran empty)
        pio run -e core2 -t hwcheck-leds     (-t hwcheck-leds-auto: without the question)
        python scripts/hw_check.py device --env core2 [--port COM5] [--skip-manual]
        python scripts/hw_check.py network --env core2 [--only browser_update]
        python scripts/hw_check.py lego --env core2 [--port COM5] [--only-open]
        python scripts/hw_check.py lego-network --env core2 [--port COM5] [--only motor_stop]
        python scripts/hw_check.py remote --env core2 [--port COM5] [--only-open]
        python scripts/hw_check.py remote-restart --env core2 [--port COM5]
        python scripts/hw_check.py play --env core2 [--port COM5]
"""

import argparse
import configparser
import contextlib
import json
import os
import socket
import sys
import threading
import time
import traceback

import build_info
from device_client import LogRecorder
from leds_check import run_leds
from lego_check import LegoNetworkCheck, PassedGroups, run_lego
from network_check import NetworkCheck, stop_running
from play_check import run_play
from power_check import run_power, run_runtime
from remote_check import PassedDriveGroups, run_remote, run_restart
from serial_link import IMPROV_REQUEST, Check, SerialLink
from sound_check import run_sound
from touch_check import run_battery, run_touch

REPORT_DIR = build_info.FIRMWARE_DIR / ".pio" / "hwcheck"
CONNECT_TIMEOUT_S = 20
WIFI_TIMEOUT_S = 300  # a person types the Wi-Fi password
RUN_TIMEOUT_S = 420  # longer than the sum of all step timeouts
# Every command ends after this time, clearly below eight minutes, with PASS or FAIL.
TIME_LIMIT_S = 450


def find_port():
    from serial.tools import list_ports

    ports = [p.device for p in list_ports.comports() if p.vid is not None]
    if len(ports) != 1:
        found = ", ".join(ports) or "none"
        sys.exit(f"Expected exactly one USB serial port, found: {found}. Use --port.")
    return ports[0]


def run(port, check, out=print, skip_manual=False):
    """Self-test of the device itself. `port` is a serial.Serial with a short read timeout."""
    link = SerialLink(port, check, out)
    if not link.wait_for(lambda: check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
        check.failures.append("serial: no log line with module tag received")
        return
    if not link.wait_for(lambda: check.network is not None, CONNECT_TIMEOUT_S, b"network\n"):
        check.failures.append("network: no state received")
        return
    # Right after the start the device may still be connecting.
    link.wait_for(lambda: check.network["mode"] != "connecting", 25, b"network\n")
    if not check.online():
        out(">>> Please choose your Wi-Fi on the display: hold the lock, then Optionen > WLAN > Netz wählen")
        if not link.wait_for(check.online, WIFI_TIMEOUT_S, b"network\n"):
            check.failures.append("network: device is not in a Wi-Fi network")
            return
    if not link.wait_for(lambda: check.improv_online, CONNECT_TIMEOUT_S, IMPROV_REQUEST):
        check.failures.append("improv: no answer for the web installer")
        return
    if not link.wait_for(lambda: check.password is not None, CONNECT_TIMEOUT_S,
                         b"credentials\n"):
        check.failures.append("network: no credentials received")
        return
    if not link.start_self_test("auto" if skip_manual else "", CONNECT_TIMEOUT_S):
        check.failures.append("selftest: did not start")
        return
    if skip_manual:
        out(">>> Self-test started without the steps that need a person.")
    else:
        out(">>> Self-test started, please follow the instructions on the display. "
            "The first question waits five minutes.")
    if not link.wait_for(lambda: check.result is not None, RUN_TIMEOUT_S):
        check.failures.append("selftest: no result received")


def update_secrets(path, name, password):
    """Creates secrets.ini. An existing file is compared, never changed."""
    if not path.exists():
        path.write_text(
            "; Created by scripts/hw_check.py, see secrets.example.ini\n"
            f"[secrets]\ndevice_name = {name}\nupdate_password = {password}\n",
            encoding="utf-8",
        )
        return None
    config = configparser.ConfigParser(inline_comment_prefixes=(";", "#"))
    config.read(path, encoding="utf-8")
    stored = config.get("secrets", "device_name", fallback=None)
    if stored != name:
        # Also after the rename of the project: the device took a new default name.
        return (f'{path.name} names the device "{stored}", this one is "{name}"; '
                "change device_name there if it is the same device, or delete the file")
    if config.get("secrets", "update_password", fallback=None) != password:
        return f"{path.name} has another password than the device; delete it and run again"
    return None


def read_secrets(path):
    config = configparser.ConfigParser(inline_comment_prefixes=(";", "#"))
    config.read(path, encoding="utf-8")
    try:
        return config["secrets"]["device_name"], config["secrets"]["update_password"]
    except KeyError:
        sys.exit(f"{path.name} is missing or incomplete; run -t hwcheck first")


class Report:
    """Prints lines and writes them to a file, each with the time since the start."""

    def __init__(self, name):
        REPORT_DIR.mkdir(parents=True, exist_ok=True)
        self.path = REPORT_DIR / f"{name}.log"
        self.file = self.path.open("w", encoding="utf-8")
        self.start = time.monotonic()

    def out(self, line=""):
        print(line, flush=True)
        self.log_only(line)

    def log_only(self, line):
        self.file.write(f"{time.monotonic() - self.start:7.1f}  {line}\n")
        self.file.flush()


def finish(report, title, failures, passed):
    report.out()
    for failure in failures:
        report.out(f"FAIL {failure}")
    report.out(f"Log: {report.path}")
    report.out(f"{title} {'PASS' if passed else 'FAIL'}")
    return 0 if passed else 1


def judged(report, title, work, limit_s=TIME_LIMIT_S, stop=os._exit):
    """Calls `work`, which returns the failures and whether everything passed. Whatever
    happens, the last line says PASS or FAIL, at the latest after `limit_s`."""
    ending = threading.Lock()  # never released: only one of the two may end the report

    def time_is_up():
        if ending.acquire(blocking=False):
            stop_running()
            stop(finish(report, title, [f"time: not finished within {limit_s} s, what passed is "
                                        "listed above; continue with the single steps, or with "
                                        "-t hwcheck-lego-open or -t hwcheck-remote-open"], False))

    timer = threading.Timer(limit_s, time_is_up)
    timer.daemon = True
    timer.start()
    try:
        failures, passed = work()
    except SystemExit as e:
        failures, passed = [str(e)], False
    except Exception as e:  # e.g. serial.SerialException: port in use or unplugged
        report.log_only(traceback.format_exc())
        failures, passed = [f"{type(e).__name__}: {e}"], False
    if not ending.acquire(blocking=False):
        threading.Event().wait()  # the timer is ending the process
    timer.cancel()
    return finish(report, title, failures, passed)


def open_port(args):
    import serial

    port = serial.Serial(baudrate=115200, timeout=0.2)
    port.port = args.port or find_port()
    port.dtr = port.rts = False  # do not hold the ESP32 in reset
    port.open()
    return port


def expected_firmware(args):
    return {"version": build_info.semver(), "commit": build_info.git_commit(), "env": args.env}


def check_device(args):
    report = Report("device")

    def work():
        check = Check(**expected_firmware(args))
        with open_port(args) as port:
            run(port, check, report.out, args.skip_manual)
        if check.online() and check.password:
            # In case the PC cannot resolve the name.
            (REPORT_DIR / "device.json").write_text(json.dumps(check.network), encoding="utf-8")
            problem = update_secrets(
                build_info.FIRMWARE_DIR / "secrets.ini", check.network["name"], check.password)
            if problem:
                check.failures.append(problem)
        return check.failures, check.passed()

    return judged(report, "HARDWARE CHECK", work)


def check_lego(args):
    report = Report("lego" + ("-open" if args.only_open else ""))

    def work():
        check = Check(**expected_firmware(args))
        passed = PassedGroups(REPORT_DIR / "lego-passed.json")
        with open_port(args) as port:
            run_lego(SerialLink(port, check, report.out), passed, build_info.git_commit(),
                     args.only_open)
        return check.failures, check.passed()

    return judged(report, "LEGO CHECK", work)


def check_remote(args):
    report = Report("remote" + ("-open" if args.only_open else ""))

    def work():
        check = Check(**expected_firmware(args))
        passed = PassedDriveGroups(REPORT_DIR / "remote-passed.json")
        with open_port(args) as port:
            run_remote(SerialLink(port, check, report.out), passed, build_info.git_commit(),
                       args.only_open)
        return check.failures, check.passed()

    return judged(report, "REMOTE CHECK", work)


def check_remote_restart(args):
    report = Report("remote-restart")

    def work():
        check = Check(**expected_firmware(args))
        with open_port(args) as port:
            run_restart(SerialLink(port, check, report.out))
        return check.failures, check.passed()

    return judged(report, "REMOTE RESTART CHECK", work)


def check_play(args):
    report = Report("play")

    def work():
        check = Check(**expected_firmware(args))
        with open_port(args) as port:
            run_play(SerialLink(port, check, report.out))
        return check.failures, check.passed()

    return judged(report, "PLAY CHECK", work)


def device_address(name):
    try:
        return socket.gethostbyname(name + ".local")
    except OSError:
        pass
    try:
        device = json.loads((REPORT_DIR / "device.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        device = {}
    if device.get("name") != name:
        sys.exit(f"{name}.local not found; run -t hwcheck first, it also learns the address")
    return device["ip"]


def network_check(args, report):
    name, password = read_secrets(build_info.FIRMWARE_DIR / "secrets.ini")
    ip = device_address(name)
    recorder = LogRecorder(ip, out=lambda line: report.log_only("device: " + line))
    return NetworkCheck(expected_firmware(args), name, ip, password, out=report.out,
                        recorder=recorder)


def check_network(args):
    report = Report("network" + (f"-{args.only}" if args.only else ""))

    def work():
        check = network_check(args, report)
        check.run(args.only)
        return check.failures, not check.failures

    return judged(report, "NETWORK CHECK", work)


def check_lego_network(args):
    report = Report("lego-network" + (f"-{args.only}" if args.only else ""))

    def work():
        network = network_check(args, report)
        with open_port(args) as port:
            link = SerialLink(port, Check(**expected_firmware(args)), report.out)
            check = LegoNetworkCheck(link, network)
            check.run(args.only)
        return check.failures, not check.failures

    return judged(report, "LEGO NETWORK CHECK", work)


def check_touch(args):
    commit = build_info.git_commit()
    report = Report(f"touch-{commit}")  # to be compared with other firmware

    def work():
        check = Check(**expected_firmware(args))
        passed = PassedGroups(REPORT_DIR / "touch-passed.json")
        with open_port(args) as port:
            run_touch(SerialLink(port, check, report.out), passed, commit, args.only_open)
        return check.failures, check.passed()

    return judged(report, "TOUCH CHECK", work)


def check_touch_battery(args):
    report = Report(f"touch-battery-{build_info.git_commit()}")

    def work():
        check = Check(**expected_firmware(args))
        port = open_port(args)
        try:
            passed = run_battery(SerialLink(port, check, report.out), LogRecorder)
        finally:
            with contextlib.suppress(OSError):  # the cable is out
                port.close()
        return check.failures, passed

    return judged(report, "TOUCH BATTERY CHECK", work)


def check_sound(args):
    return check_suite(args, "sound", run_sound, "SOUND CHECK")


def check_leds(args):
    return check_suite(args, "leds", run_leds, "LEDS CHECK")


def check_suite(args, name, run, title):
    report = Report(name)

    def work():
        check = Check(**expected_firmware(args))
        with open_port(args) as port:
            run(SerialLink(port, check, report.out), args.skip_manual)
        return check.failures, check.passed()

    return judged(report, title, work)


def check_power(args):
    report = Report("power")

    def work():
        check = Check(**expected_firmware(args))
        port = open_port(args)
        try:
            run_power(SerialLink(port, check, report.out), LogRecorder)
        finally:
            with contextlib.suppress(OSError):  # the cable was out
                port.close()
        return check.failures, check.passed()

    return judged(report, "POWER CHECK", work)


def check_power_runtime(args):
    report = Report("power-runtime")

    def work():
        check = Check(**expected_firmware(args))
        with open_port(args) as port:
            run_runtime(SerialLink(port, check, report.out))
        return check.failures, not check.failures

    return judged(report, "POWER RUNTIME CHECK", work)


PARTS = {"device": check_device, "network": check_network, "lego": check_lego,
         "lego-network": check_lego_network, "remote": check_remote,
         "remote-restart": check_remote_restart, "play": check_play, "touch": check_touch,
         "touch-battery": check_touch_battery, "sound": check_sound, "leds": check_leds,
         "power": check_power, "power-runtime": check_power_runtime}
STEPS = {"network": NetworkCheck.STEPS, "lego-network": LegoNetworkCheck.STEPS}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("part", choices=PARTS)
    parser.add_argument("--env", default="core2")
    parser.add_argument("--port", default="", help="serial port (not for network)")
    parser.add_argument("--skip-manual", action="store_true",
                        help="nobody is there (device, sound, leds)")
    parser.add_argument("--only-open", action="store_true",
                        help="leave out what passed in earlier runs (lego, remote, touch)")
    parser.add_argument("--only", help="a single step (network, lego-network)")
    args = parser.parse_args()
    if args.only and args.only not in STEPS.get(args.part, ()):
        parser.error(f"--only: choose from {', '.join(STEPS.get(args.part, ())) or 'nothing'}")
    sys.stdout.reconfigure(errors="replace")  # device names may not fit the code page
    return PARTS[args.part](args)


if __name__ == "__main__":
    sys.exit(main())
