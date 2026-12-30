"""Hardware checklist of WP-24, WP-25, WP-28, WP-29, WP-30 and WP-33: this PC takes the place of
the tablet and drives the train over the WebSocket /ws. The device measures whether the motor runs
and stops."""

import time

from network_check import CheckError, expect
from web_socket import WebSocket

CONNECT_TIMEOUT_S = 20
# A little more than the device waits: kSwitchOnMs and kReadyMs in src/hardware_test.cpp.
READY_TIMEOUT_S = 260
STORED_ID = "hwcheck"  # as in src/hardware_test.cpp
# Until the end the device waits for a tap: SceneStep::kTimeoutMs in play_self_test.h.
RESULT_TIMEOUT_S = 90
# A color stays 0.5 s before the next one of a program. The device reports it every 100 ms.
MIN_COLOR_S = 0.3
BUTTON_TIMEOUT_S = 60  # WebDriveStep::kTimeoutMs in play_self_test.h
DRIVE_S = 2.5  # long enough for the device to measure the current


class Tablet:
    def __init__(self, host, port=80):
        self.socket = WebSocket(host, "/ws", port)
        self.next_id = 0
        try:
            hello = self.wait_for("hello")
            expect(hello["v"] == 1, f"version {hello['v']} of the runtime API")
            devices = self.wait_for("manifest")["manifest"]["devices"]
            trains = [d for d in devices if "motor" in d["caps"] and d["online"]]
            expect(trains, f"no train in the manifest: {devices}")
            self.trains = [d["role"] for d in trains]
            self.remotes = [d["role"] for d in devices if "buttons" in d["caps"] and d["online"]]
            self.train = None  # under test, known after drive()
        except Exception:
            self.close()
            raise

    def wait_for(self, kind):
        return self.socket.wait_for(lambda message: message["t"] == kind)

    def request(self, message):
        self.next_id += 1
        self.socket.send({**message, "id": self.next_id})
        return self.socket.wait_for(lambda message: message.get("id") == self.next_id)

    def ask(self, message):
        """Sends a request; returns the time until its answer in ms."""
        start = time.monotonic()
        answer = self.request(message)
        expect(answer["t"] == "ok", f"{message}: {answer}")
        return round((time.monotonic() - start) * 1000)

    def drive(self):
        """Starts the train under test. The device answers "busy" for all others."""
        for train in self.trains[:-1]:
            try:
                return self.run(train)
            except CheckError:
                pass
        return self.run(self.trains[-1])

    def run(self, train):
        answered = self.ask({"t": "do", "op": "motor.run", "dev": train, "speed": "medium"})
        self.train = train
        return answered

    def program(self, triggers=({"type": "start"},)):
        """Medium speed for a while, then stop. Meanwhile three colors in a row."""
        return {"v": 1, "rules": [
            {"when": trigger, "do": [
                {"op": "motor.run", "dev": self.train, "speed": "medium"},
                *({"op": "rgb.set", "dev": self.train, "color": color}
                  for color in ("red", "green", "blue")),
                {"op": "wait", "time": "medium"},
                {"op": "motor.stop", "dev": self.train},
            ]} for trigger in triggers]}

    def run_program(self):
        return self.ask({"t": "program.run", "data": self.program()})

    def run_button_program(self):
        """The same, but the button A+ of any remote control starts it."""
        expect(self.remotes, "no remote control in the manifest")
        return self.ask({"t": "program.run", "data": self.program(
            [{"type": "button", "dev": remote, "button": "a-plus"} for remote in self.remotes])})

    def store_program(self):
        return self.ask({"t": "program.put", "program": STORED_ID, "data": self.program()})

    def delete_program(self):
        return self.ask({"t": "program.delete", "program": STORED_ID})

    def wait_for_run(self, wanted):
        return self.socket.wait_for(lambda message: message["t"] == "run" and wanted(message))

    def follow_program(self, wanted=lambda run: True):
        """Until the end of program(): no color may be skipped."""
        # The motor and the first color start together.
        self.wait_for_run(lambda run: wanted(run) and run["rules"]
                          and run["rules"][0]["path"] == [1])
        # The first color is not reported if the light had it already.
        self.wait_for_color("green")
        start = time.monotonic()
        self.wait_for_color("blue")
        stayed = time.monotonic() - start
        expect(stayed >= MIN_COLOR_S, f"a color stayed only {stayed:.2f} s in a program")
        run = self.wait_for_run(lambda run: run["state"] == "stopped")
        expect(not run["failed"], f"the program failed: {run}")

    def wait_for_color(self, color):
        self.socket.wait_for(lambda message: message["t"] == "state" and message["key"] == "rgb"
                             and message["dev"] == self.train and message["value"] == color)

    def motor(self):
        """The first motor in the settings for parents."""
        state = self.request({"t": "x.brinode.get"})
        expect(state["t"] == "x.brinode.state", f"settings: {state}")
        motors = [m for d in state["devices"] for m in d.get("motors", []) if d["online"]]
        expect(motors, f"no train in the settings: {state}")
        return motors[0]

    def close(self):
        self.socket.close()


def ready_for(link, step):
    """Waits until the device lets the tablet do something in this step."""
    check = link.check
    link.wait_for(lambda: check.ready or check.result is not None, READY_TIMEOUT_S)
    expect(check.ready, f"{step} not reached: " + ("; ".join(check.failed_steps()) or "no answer"))
    check.ready = False


def drive_and_stop(link, host, port):
    ready_for(link, "web-drive")
    tablet = Tablet(host, port)
    with link.background():
        try:
            answered = tablet.drive()
            time.sleep(DRIVE_S)
            stopped = tablet.ask({"t": "stop"})
        finally:
            tablet.close()
    link.out(f"... web-drive: the device answered after {answered} and {stopped} ms")
    return tablet.train


def drive_and_leave(link, host, port):
    ready_for(link, "web-leave")
    tablet = Tablet(host, port)
    with link.background():
        try:
            tablet.drive()
            time.sleep(DRIVE_S)
        finally:
            tablet.close()


def run_program(link, host, port, train):
    """The device runs the program on its own and stops the motor at its end."""
    ready_for(link, "web-program")
    tablet = Tablet(host, port)
    tablet.train = train
    with link.background():
        try:
            answered = tablet.run_program()
            tablet.follow_program()
        finally:
            tablet.close()
    link.out(f"... web-program: the device answered after {answered} ms")


def run_stored_program(link, host, port, train):
    """The device stores the program and starts it by itself, as if tapped at the display."""
    ready_for(link, "stored-program")
    tablet = Tablet(host, port)
    tablet.train = train
    with link.background():
        try:
            answered = tablet.store_program()
            try:
                tablet.follow_program(lambda run: run.get("program") == STORED_ID)
            finally:
                tablet.delete_program()
        finally:
            tablet.close()
    link.out(f"... stored-program: stored after {answered} ms")


def run_button_program(link, host, port, train):
    """A button of the remote control starts the motor. Not without a remote control."""
    step = "remote-button"
    check = link.check
    link.wait_for(lambda: check.ready or step in check.steps or check.result is not None,
                  READY_TIMEOUT_S)
    if check.steps.get(step, ("",))[0] == "SKIP":
        link.out(f"... {step}: skipped, no remote control is connected")
        return
    ready_for(link, step)
    tablet = Tablet(host, port)
    tablet.train = train
    with link.background():
        try:
            tablet.run_button_program()
            link.out(">>> Please press A+ on the remote control once.")
            # The device judges by the current. When its step is over, the program has ended.
            tablet.socket.wait_for(lambda message: message["t"] == "state"
                                   and message["key"] == "button", BUTTON_TIMEOUT_S)
            tablet.wait_for_run(lambda run: run["rules"])
            tablet.wait_for_run(lambda run: not run["rules"])
        finally:
            tablet.close()


def change_settings(link, host, port):
    """Changes the top speed as the page for parents does, and puts it back. After the self-test:
    during it the device answers "busy"."""
    tablet = Tablet(host, port)
    with link.background():
        try:
            before = tablet.motor()
            other = 50 if before["max"] != 50 else 60
            for wanted in (other, before["max"]):
                tablet.ask({"t": "x.brinode.motor", "motor": before["id"], "max": wanted})
                found = tablet.motor()["max"]
                expect(found == wanted, f"settings: top speed {found} instead of {wanted}")
        finally:
            tablet.close()
    link.out("... settings: top speed changed and put back")


def run_play(link, port=80):
    check = link.check
    if not link.wait_for(lambda: check.info_seen, CONNECT_TIMEOUT_S, b"info\n"):
        check.failures.append("serial: no log line with module tag received")
        return
    if not link.wait_for(check.online, CONNECT_TIMEOUT_S, b"network\n"):
        check.failures.append("network: the device is not in the Wi-Fi network")
        return
    if not link.start_self_test("play", CONNECT_TIMEOUT_S):
        check.failures.append("selftest: did not start")
        return
    link.out(">>> Started. Please switch on the train and hold it, see the display.")
    try:
        train = drive_and_stop(link, check.network["ip"], port)
        drive_and_leave(link, check.network["ip"], port)
        run_program(link, check.network["ip"], port, train)
        run_stored_program(link, check.network["ip"], port, train)
        run_button_program(link, check.network["ip"], port, train)
        link.out(">>> Please tap the picture on the display once.")
    except (CheckError, OSError, ValueError, KeyError) as e:
        check.failures.append(f"tablet: {type(e).__name__}: {e}")
    if not link.wait_for(lambda: check.result is not None, RESULT_TIMEOUT_S):
        check.failures.append("selftest: no result received")
    check.failures += check.failed_steps()
    if check.failures:
        return
    try:
        change_settings(link, check.network["ip"], port)
    except (CheckError, OSError, ValueError, KeyError) as e:
        check.failures.append(f"settings: {type(e).__name__}: {e}")
