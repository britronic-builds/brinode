"""Hardware checklist of WP-14: how reliably taps are recognized. A person taps, the device
compares the signal of the touch controller with what the user interface made of it."""

import re
import time

CONNECT_TIMEOUT_S = 20
RUN_TIMEOUT_S = 420
UPTIME = re.compile(r"^\[ *(\d+\.\d{3})\]")
MEASURED = re.compile(r"\d+ lost, \d+ scrolled, \d+ beside; ")
SUITE = "touch-quality"
BATTERY_SUITE = "touch-battery"


def uptime(line):
    match = UPTIME.match(line)
    return float(match[1]) if match else None


def run_touch(link, passed, commit, only_open=False):
    """`only_open` leaves out what passed before with this very firmware: the numbers of
    another one say nothing about it."""
    check = link.check
    if not link.wait_for(lambda: check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
        check.failures.append("serial: no log line with module tag received")
        return
    skipped = [group for group in passed.groups if passed.groups[group] == commit
               ] if only_open else []
    for group in skipped:
        link.out(f">>> {group}: passed before with this firmware, left out")
    arguments = SUITE + (f" skip {','.join(skipped)}" if skipped else "")
    if not link.start_self_test(arguments, CONNECT_TIMEOUT_S):
        check.failures.append("selftest: did not start")
        return
    link.out(">>> Started. Please tap the blue field on the display 30 times, wherever it "
             "appears, twice in a row: first at rest, then while the device searches.")

    def done():
        passed.update(check.steps, check.result is not None, commit)
        return check.result is not None

    if not link.wait_for(done, RUN_TIMEOUT_S):
        check.failures.append("selftest: no result received")
    check.failures += check.failed_steps()


def run_without_cable(link, new_recorder, suite, request, timeout=RUN_TIMEOUT_S):
    """Starts over USB; the rest comes over Wi-Fi, because the cable is pulled out.
    `new_recorder(ip)` returns a LogRecorder. True if the self-test came to its end, whatever
    the result is; it is in link.check."""
    check = link.check
    if not link.wait_for(lambda: check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
        check.failures.append("serial: no log line with module tag received")
        return False
    if not link.wait_for(check.online, CONNECT_TIMEOUT_S, b"network\n"):
        check.failures.append("network: device is not in a Wi-Fi network, its results cannot be "
                              "read without the cable")
        return False
    started = []
    out = link.out

    def note_start(line):
        out(line)
        if f"START {suite}" in line:
            started.append(uptime(line))

    link.out = note_start
    if not link.start_self_test(suite, CONNECT_TIMEOUT_S) or not started:
        check.failures.append("selftest: did not start")
        return False
    out(">>> " + request)
    recorder = new_recorder(check.network["ip"])
    recorder.start()
    try:
        used = 0
        deadline = time.monotonic() + timeout
        while check.result is None and time.monotonic() < deadline:
            time.sleep(0.2)
            while used < len(recorder.lines):
                line = recorder.lines[used]
                used += 1
                # The device repeats what it has stored, also of earlier runs.
                if (uptime(line) or 0) >= started[-1] and "START " not in line:
                    out(line)
                    check.feed(line)
    finally:
        recorder.stop()
    if check.result is None:
        check.failures.append("selftest: no result received over Wi-Fi")
        return False
    return True


def run_battery(link, new_recorder, timeout=RUN_TIMEOUT_S):
    """True if 30 taps were measured, whatever the numbers are: they show the limits of the
    hardware."""
    check, out = link.check, link.out
    if not run_without_cable(
            link, new_recorder, BATTERY_SUITE,
            "Please pull out the USB cable, put the device on the table, confirm with \"Ja\" and "
            "tap the blue field 30 times without holding the device.", timeout):
        return False
    status, detail = check.steps.get("battery-taps", ("SKIP", "not reached"))
    if status == "SKIP" or not MEASURED.match(detail):  # not begun, or given up halfway
        check.failures += check.failed_steps() or [f"battery-taps: {detail}"]
        return False
    out(f">>> On battery: {detail}. Recorded only, this does not decide about the acceptance.")
    return not check.failures
