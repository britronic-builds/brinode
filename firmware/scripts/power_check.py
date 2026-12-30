"""Hardware checklist of WP-44: does the device notice the USB cable, how much current does it
take, and how long did it last on its battery the last time."""

from touch_check import CONNECT_TIMEOUT_S, RUN_TIMEOUT_S, run_without_cable

SUITE = "power"


def run_power(link, new_recorder, timeout=RUN_TIMEOUT_S):
    """A person moves the cable and taps once; the device measures and judges."""
    check = link.check
    if run_without_cable(link, new_recorder, SUITE,
                         "Please follow the display: pull out the USB cable and leave it out. "
                         "The display is dark for about a minute. Tap or plug "
                         "the cable in again only when the display asks for it.",
                         timeout):
        check.failures += check.failed_steps()


def run_runtime(link):
    """Reads what the device has recorded. Before, somebody let it run until it was empty."""
    check = link.check
    if not link.wait_for(lambda: check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
        check.failures.append("serial: no log line with module tag received")
        return
    if not link.wait_for(lambda: check.battery_run is not None, CONNECT_TIMEOUT_S, b"battery\n"):
        check.failures.append("battery: no answer")
        return
    run = check.battery_run
    if not run:
        check.failures.append("battery: no run recorded yet, it has to last at least five minutes")
        return
    minutes = int(run["minutes"])
    link.out(f">>> On battery for {minutes // 60} h {minutes % 60:02d} min, from {run['start']} "
             f"to {run['end']}")
    if run["reason"] == "cable":
        check.failures.append("battery: the cable was plugged in before the battery was empty")
    elif run["reason"] == "unused":
        check.failures.append("battery: the device switched itself off because nobody used it; "
                              "switch it on without the cable and go on, the time adds up")
    elif run["reason"] != "empty":
        check.failures.append("battery: the device did not switch itself off, or somebody "
                              "switched it off by hand")
