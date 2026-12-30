"""What the device says on the serial port, and commands to it."""

import contextlib
import re
import threading
import time

LOG_LINE = re.compile(r"^\[ *\d+\.\d{3}\] [EWID] (?P<tag>[\w-]+): (?P<text>.*)$")
INFO = re.compile(r"^INFO version=(?P<version>\S+) commit=(?P<commit>\S+) env=(?P<env>\S+)")
NETWORK = re.compile(r"^NETWORK mode=(?P<mode>\S+) name=(?P<name>\S+) ip=(?P<ip>\S+)")
LEGO = re.compile(r"^LEGO hub=(?P<hub>\S+) remote=(?P<remote>\S+) motor=(?P<motor>\S+)")
MOTORS_STOPPED = re.compile(r"^UPDATE motors stopped after (?P<ms>\d+) ms")
BATTERY_RUN = re.compile(r"^BATTERY RUN (?:none|minutes=(?P<minutes>\d+) start=(?P<start>\S+) "
                         r"end=(?P<end>\S+) reason=(?P<reason>\S+))$")
CREDENTIALS = re.compile(r"^CREDENTIALS name=(?P<name>\S+) password=(?P<password>\S+)$")
STEP = re.compile(r"^(?P<status>PASS|FAIL|SKIP) (?P<id>[\w-]+): (?P<detail>.*)$")
# Improv, see lib/net/src/net/improv.h: the request for the state, and the answer "in a Wi-Fi network"
IMPROV_REQUEST = b"IMPROV\x01\x03\x02\x02\x00\xe5\n"
IMPROV_ONLINE = "IMPROV\x01\x01\x01\x04"
RESULT = re.compile(r"^RESULT (?P<result>PASS|FAIL) ")


class Check:
    """Judges the lines the device sends. No I/O, so it can be tested on its own."""

    def __init__(self, version, commit, env):
        self.expected = {"version": version, "commit": commit, "env": env}
        self.failures = []
        self.info_seen = False
        self.started = False
        self.result = None
        self.ready = False  # a step waits for something this PC does
        self.steps = {}  # ID -> (status, detail) of the present run, in order
        self.network = None  # last reported mode, name and ip
        self.password = None
        self.improv_online = False  # the web installer would get an answer
        self.lego = None  # last reported state of hub, remote control and motor
        self.motors_stopped_ms = None  # by the last update
        self.battery_run = None  # last run on battery, see BATTERY_RUN; {} if there was none
        self.restarting = False  # announced after the command "restart"
        self.booted = False  # started again after that announcement

    def online(self):
        return self.network is not None and self.network["mode"] == "client"

    def feed(self, line):
        if line.startswith(IMPROV_ONLINE):
            self.improv_online = True
            return
        credentials = CREDENTIALS.match(line)
        if credentials:
            self.password = credentials["password"]
            return
        match = LOG_LINE.match(line)
        if not match:
            return
        if match["tag"] == "app":
            self._feed_app(match["text"])
        elif match["tag"] == "selftest":
            self._feed_self_test(match["text"])

    def _feed_app(self, text):
        if text == "RESTART now":
            self.restarting = True
        elif text == "ready" and self.restarting:
            self.booted = True
        if not self.info_seen and (info := INFO.match(text)):
            self.info_seen = True
            for key, expected in self.expected.items():
                if info[key] != expected:
                    self.failures.append(f"{key}: device {info[key]}, sources {expected}")
        if network := NETWORK.match(text):
            self.network = network.groupdict()
        if lego := LEGO.match(text):
            self.lego = lego.groupdict()
        if run := BATTERY_RUN.match(text):
            self.battery_run = {k: v for k, v in run.groupdict().items() if v is not None}
        if stopped := MOTORS_STOPPED.match(text):
            self.motors_stopped_ms = int(stopped["ms"])

    def _feed_self_test(self, text):
        if text.startswith("START "):
            self.expect_new_run()
            self.started = True
        elif text.startswith("READY "):
            self.ready = True
        elif step := STEP.match(text):
            self.steps[step["id"]] = (step["status"], step["detail"])
        elif result := RESULT.match(text):
            self.result = result["result"]

    def expect_new_run(self):
        self.started = False
        self.result = None
        self.ready = False
        self.steps = {}

    def failed_steps(self):
        return [f"{name}: {detail}" for name, (status, detail) in self.steps.items()
                if status == "FAIL"]

    def passed(self):
        return self.info_seen and self.result == "PASS" and not self.failures


class SerialLink:
    """`port` is a serial.Serial with a short read timeout."""

    def __init__(self, port, check, out=print):
        self.port = port
        self.check = check
        self.out = out

    def read(self):
        line = self.port.readline().decode("utf-8", "replace").strip()
        if line:
            self.out(CREDENTIALS.sub(r"CREDENTIALS name=\g<name> password=***", line))
            self.check.feed(line)

    def wait_for(self, done, timeout, command=None):
        deadline = time.monotonic() + timeout
        next_send = 0
        while time.monotonic() < deadline and not done():
            if command and time.monotonic() >= next_send:
                self.port.write(command)  # repeated: the device may still be booting
                next_send = time.monotonic() + 2
            self.read()
        return done()

    def start_self_test(self, arguments, timeout):
        """`arguments` as for the serial command "selftest" (src/app.cpp)."""
        # Output of an earlier run must not count as the result of this one.
        self.port.reset_input_buffer()
        self.check.expect_new_run()
        command = f"selftest {arguments}".strip().encode() + b"\n"
        return self.wait_for(lambda: self.check.started, timeout, command)

    @contextlib.contextmanager
    def background(self):
        """Keeps reading while this thread does something else."""
        stop = threading.Event()

        def run():
            while not stop.is_set():
                self.read()

        thread = threading.Thread(target=run, daemon=True)
        thread.start()
        try:
            yield
        finally:
            stop.set()
            thread.join()
