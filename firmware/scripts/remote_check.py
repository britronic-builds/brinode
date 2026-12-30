"""Hardware checklist of WP-13: the remote control drives the train, and after a restart of the
device both are connected again by themselves."""

from lego_check import CONNECT_TIMEOUT_S, PassedGroups, run_suite

RESTART_TIMEOUT_S = 40
# Longer than the device waits: kSwitchOnMs in src/hardware_test.cpp.
RETURN_TIMEOUT_S = 175


class PassedDriveGroups(PassedGroups):
    # Without somebody who holds the train, no other step may run.
    ALWAYS = ("connect", "hold")


def run_remote(link, passed, commit, only_open=False):
    """A person presses the buttons of the remote control, as shown on the display."""
    run_suite(link, "remote", passed, commit, only_open)


def run_restart(link):
    """Restarts the device; it needs what an earlier run_remote() has connected."""
    check = link.check
    if not link.wait_for(lambda: check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
        check.failures.append("serial: no log line with module tag received")
        return
    check.restarting = check.booted = False
    link.port.write(b"restart\n")
    if not link.wait_for(lambda: check.booted, RESTART_TIMEOUT_S):
        check.failures.append("restart: the device did not start again")
        return
    if not link.start_self_test("remote-restart", CONNECT_TIMEOUT_S):
        check.failures.append("selftest: did not start")
        return
    link.out(">>> Restarted. Please wait, and do nothing unless the display asks for it.")
    if not link.wait_for(lambda: check.result is not None, RETURN_TIMEOUT_S):
        check.failures.append("selftest: no result received")
    check.failures += check.failed_steps()
