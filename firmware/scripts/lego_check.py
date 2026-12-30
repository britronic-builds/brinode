"""Hardware checklist of WP-12: the self-test with train and remote control, and updates over
Wi-Fi while both are connected."""

import http.client
import json
import subprocess

from network_check import CheckError, expect

CONNECT_TIMEOUT_S = 20
RUN_TIMEOUT_S = 440
# A little more than the device waits: kSwitchOnMs and kReadyMs in src/hardware_test.cpp.
SWITCH_ON_TIMEOUT_S = 175
READY_TIMEOUT_S = 270
RESULT_TIMEOUT_S = 15
ABORT_AFTER_BYTES = 300000


class PassedGroups:
    """Remembers which groups of steps have passed, so that a person need not repeat them."""

    # Their steps are the condition for all others. "connect" passes by itself once connected.
    ALWAYS = ("connect",)

    def __init__(self, path):
        self.path = path
        try:
            self.groups = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            self.groups = {}

    def skippable(self):
        return [group for group in self.groups if group not in self.ALWAYS]

    def update(self, steps, finished, commit):
        """`steps`: ID -> (status, detail). To be called after every step: a run that is not
        finished counts up to its last complete group."""
        groups = {}
        for name, (status, detail) in steps.items():
            groups.setdefault(name.split("-")[0], []).append((status, detail))
        names = list(groups)
        before = dict(self.groups)
        for name in names:
            statuses = [status for status, _ in groups[name]]
            if "FAIL" in statuses:
                self.groups.pop(name, None)
            elif all(status == "PASS" for status in statuses) and (finished or name != names[-1]):
                self.groups[name] = commit
        if self.groups != before:
            self.path.write_text(json.dumps(self.groups, indent=2), encoding="utf-8")


def run_lego(link, passed, commit, only_open=False):
    run_suite(link, "lego", passed, commit, only_open)


def run_suite(link, suite, passed, commit, only_open):
    """A self-test with a person. `only_open` leaves out what passed in earlier runs."""
    check = link.check
    if not link.wait_for(lambda: check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
        check.failures.append("serial: no log line with module tag received")
        return
    skipped = passed.skippable() if only_open else []
    for group in skipped:
        link.out(f">>> {group}: passed before with {passed.groups[group]}, left out")
    arguments = suite + (f" skip {','.join(skipped)}" if skipped else "")
    if not link.start_self_test(arguments, CONNECT_TIMEOUT_S):
        check.failures.append("selftest: did not start")
        return
    link.out(">>> Started. Please switch on train and remote control and follow the display.")

    def done():
        passed.update(check.steps, check.result is not None, commit)
        return check.result is not None

    if not link.wait_for(done, RUN_TIMEOUT_S):
        check.failures.append("selftest: no result received")
    check.failures += check.failed_steps()


class LegoNetworkCheck:
    """Updates while hub and remote control are connected. Each check_* method raises an
    exception or returns a short text for the report. Needs USB and Wi-Fi."""

    STEPS = ("motor_stop", "browser_update", "espota_update", "rollback")

    def __init__(self, link, network):
        self.link = link
        self.check = link.check
        self.network = network  # NetworkCheck
        self.out = link.out
        self.failures = []

    def run(self, only=None):
        if not self.link.wait_for(lambda: self.check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
            self.failures.append("serial: no log line with module tag received")
            return
        self.failures += self.check.failures  # another firmware
        self.network.warn_about_signal()
        for step in [only] if only else self.STEPS:
            self.run_step(step)

    def run_step(self, step):
        label = "lego-net-" + step.replace("_", "-")
        self.out(f"... {label}")
        try:
            detail = getattr(self, "check_" + step)()
            self.out(f"PASS {label}: {detail}")
        except (CheckError, OSError, ValueError, KeyError, http.client.HTTPException,
                subprocess.CalledProcessError) as e:
            self.failures.append(f"{label}: {e}")
            self.out(f"FAIL {label}: {e}")

    def start(self, suite):
        expect(self.link.start_self_test(suite, CONNECT_TIMEOUT_S), "self-test did not start")
        self.out(">>> Please switch on train and remote control, see the display. Nothing to do if "
                 "their lights are blinking or lit already.")

    def connect(self):
        """Hub and remote control are connected afterwards."""
        self.start("lego-connect")
        self.link.wait_for(lambda: self.check.result is not None, SWITCH_ON_TIMEOUT_S)
        expect(self.check.result == "PASS",
               "not connected: " + ("; ".join(self.check.failed_steps()) or "no result"))
        self.check.lego = None
        self.link.wait_for(lambda: self.check.lego is not None, CONNECT_TIMEOUT_S, b"lego\n")
        state = self.check.lego or {}
        expect(state.get("hub") == state.get("remote") == "connected", f"not connected: {state}")

    def with_connection(self, update):
        """Runs a step of NetworkCheck. The device log arrives by USB meanwhile."""
        self.connect()
        self.check.motors_stopped_ms = None
        with self.link.background():
            detail = update()
        self.link.wait_for(lambda: self.check.motors_stopped_ms is not None, 3)
        expect(self.check.motors_stopped_ms is not None,
               "the device did not confirm that the motors were stopped")
        return f"{detail}, hub and remote control were connected"

    def check_motor_stop(self):
        """An update that starts while the motor is running stops it. The upload is given up
        halfway, so the firmware stays and the hub remains connected."""
        self.start("lego-update")
        self.link.wait_for(lambda: self.check.ready or self.check.result is not None,
                           READY_TIMEOUT_S)
        expect(self.check.ready,
               "motor not started: " + ("; ".join(self.check.failed_steps()) or "no answer"))
        network = self.network
        before = network.client.info()
        self.check.motors_stopped_ms = None
        with self.link.background():
            network.client.upload(network.firmware(), network.password,
                                  stop_after=ABORT_AFTER_BYTES)
        self.link.wait_for(lambda: self.check.result is not None, RESULT_TIMEOUT_S)
        expect(self.check.result == "PASS",
               "; ".join(self.check.failed_steps()) or "no result from the self-test")
        expect(self.check.motors_stopped_ms is not None,
               "the device did not confirm that the motors were stopped")
        after = network.ready()
        expect(after["bootId"] == before["bootId"], "device restarted")
        return (f"{self.check.steps['update-stop'][1]}, confirmed by the hub after "
                f"{self.check.motors_stopped_ms} ms")

    def check_browser_update(self):
        return self.with_connection(self.network.check_browser_update)

    def check_espota_update(self):
        return self.with_connection(self.network.check_espota_update)

    def check_rollback(self):
        return self.with_connection(self.network.check_rollback)
