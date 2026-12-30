"""Hardware checklist of WP-27: the device plays the horn and a ride and checks the output, memory
and stack; a person says whether it sounds right."""

CONNECT_TIMEOUT_S = 20
RUN_TIMEOUT_S = 180


def run_sound(link, skip_manual=False):
    run_suite(link, "sound", "heard", "cannot play sounds", "listen", skip_manual)


def run_suite(link, suite, manual_group, missing, task, skip_manual):
    """Also for other suites that need nothing but the device, and a person only for questions."""
    check = link.check
    if not link.wait_for(lambda: check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
        check.failures.append("serial: no log line with module tag received")
        return
    arguments = suite + (f" skip {manual_group}" if skip_manual else "")
    if not link.start_self_test(arguments, CONNECT_TIMEOUT_S):
        check.failures.append("selftest: did not start")
        return
    link.out(">>> Started. " + ("Nobody is needed." if skip_manual else
                                f"Please {task} and answer the questions on the display."))
    if not link.wait_for(lambda: check.result is not None, RUN_TIMEOUT_S):
        check.failures.append("selftest: no result received")
    elif not check.steps:
        check.failures.append(f"selftest: this board {missing}")
    check.failures += check.failed_steps()
