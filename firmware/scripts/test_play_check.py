"""Tests for the check with a simulated tablet: python -m unittest discover scripts"""

import base64
import hashlib
import json
import socket
import struct
import threading
import time
import unittest
import unittest.mock

import play_check
from serial_link import Check, SerialLink

MANIFEST = {"devices": [{"role": "train1", "online": True, "caps": {"motor": {}}}]}
REMOTE = {"role": "remote1", "online": True, "caps": {"buttons": {}}}


class FakePlayDevice:
    """Serial port and WebSocket of the firmware, with a train."""

    def __init__(self, train=True, stops_when_left=True, reaches_ready=True,
                 program_works=True, keeps_settings=True, color_s=0.05,
                 remote=True):
        self.color_s = color_s
        self.keeps_settings = keeps_settings
        self.max = 80
        self.program_works = program_works
        self.manifest = MANIFEST if train else {"devices": []}
        self.remote = remote
        if remote and train:
            self.manifest = {"devices": MANIFEST["devices"] + [REMOTE]}
        self.stops_when_left = stops_when_left
        self.reaches_ready = reaches_ready
        self.output = []
        self.received = []
        self.waiting = None  # step that waits for the tablet
        self.server = socket.create_server(("127.0.0.1", 0))
        self.port = self.server.getsockname()[1]
        threading.Thread(target=self._serve, daemon=True).start()

    # Serial port
    def write(self, data):
        command = data.decode().strip()
        if command == "info":
            self._log("app", "INFO version=0.1.0 commit=0a1b2c3d env=core2")
        elif command == "network":
            self._log("app", "NETWORK mode=client name=train ip=127.0.0.1")
        elif command == "selftest play" and not self.waiting:
            self._log("selftest", "START play, 11 steps")
            if self.reaches_ready:
                self._wait_in("web-drive")
            else:
                self._log("selftest", "FAIL hold-train: answered no")
                self._log("selftest", "RESULT FAIL pass=2 fail=1 skip=4")

    def reset_input_buffer(self):
        self.output.clear()

    def readline(self):
        if self.output:
            return self.output.pop(0)
        time.sleep(0.002)
        return b""

    def _log(self, tag, text):
        self.output.append(f"[    1.234] I {tag}: {text}\r\n".encode())

    def _wait_in(self, step):
        self.waiting = step
        self._log("selftest", f"READY {step}")

    # WebSocket
    def _serve(self):
        while True:
            try:
                connection, _ = self.server.accept()
            except OSError:
                return
            with connection, connection.makefile("rb") as stream:
                self._talk(connection, stream)
            self._left()

    def _talk(self, connection, stream):
        key = b""
        while (line := stream.readline().strip()):
            if line.lower().startswith(b"sec-websocket-key:"):
                key = line.split(b":")[1].strip()
        accept = base64.b64encode(hashlib.sha1(
            key + b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest()).decode()
        connection.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                            f"Sec-WebSocket-Accept: {accept}\r\n\r\n").encode())

        def send(message, opcode=0x81):
            data = json.dumps(message).encode()
            length = (bytes([len(data)]) if len(data) < 126
                      else b"\x7e" + struct.pack(">H", len(data)))
            connection.sendall(bytes([opcode]) + length + data)

        send({"t": "hello", "v": 1, "padding": "x" * 200})
        send("ping", 0x89)
        send({"t": "manifest", "manifest": self.manifest})
        try:
            while len(head := stream.read(2)) == 2:
                length = head[1] & 0x7F
                if length == 126:
                    length = struct.unpack(">H", stream.read(2))[0]
                mask = stream.read(4)
                data = bytes(b ^ mask[i % 4] for i, b in enumerate(stream.read(length)))
                if head[0] != 0x81:
                    continue
                message = json.loads(data)
                self.received.append(message)
                send({"t": "state", "dev": "train1", "key": "motor", "value": 1})
                if message["t"] == "x.brinode.get":
                    send({"t": "x.brinode.state", "id": message["id"], "devices": [
                        {"online": True, "motors": [{"id": "lego-1-p1", "max": self.max}]}]})
                    continue
                if message["t"] == "x.brinode.motor" and self.keeps_settings:
                    self.max = message["max"]
                busy = message.get("dev") == "other"
                send({"t": "error", "code": "busy", "id": message["id"]} if busy
                     else {"t": "ok", "id": message["id"]})
                if message["t"] in ("program.run", "program.put"):
                    failed = [] if self.program_works else [{"dev": "train1"}]
                    if self.waiting == "remote-button":  # and somebody presses it
                        send({"t": "run", "state": "running", "rules": [], "failed": []})
                        send({"t": "state", "dev": "remote1", "key": "button", "value": "a-plus"})
                    stored = {"program": message["program"]} if "program" in message else {}
                    send({"t": "run", "state": "running", "rules": [{"rule": 0, "path": [1]}],
                          "failed": failed, **stored})
                    for color in ("red", "green", "blue"):
                        send({"t": "state", "dev": "train1", "key": "rgb", "value": color})
                        time.sleep(self.color_s)
                    send({"t": "run", "state": "stopped", "rules": [], "failed": failed})
        except OSError:
            pass

    def _left(self):
        if self.waiting == "web-drive":
            self._log("selftest", "PASS web-drive: off 35, on 100 mA, stopped in 90 ms")
            self._wait_in("web-leave")
        elif self.waiting == "web-leave":
            result = "PASS" if self.stops_when_left else "FAIL"
            self._log("selftest", f"{result} web-leave: details")
            self._wait_in("web-program")
        elif self.waiting == "web-program":
            self._log("selftest", "PASS web-program: details")
            self._wait_in("stored-program")
        elif self.waiting == "stored-program":
            self._log("selftest", "PASS stored-program: details")
            if self.remote:
                self._wait_in("remote-button")
            else:
                self._log("selftest", "SKIP remote-button: no remote control connected")
                self._finish()
        elif self.waiting == "remote-button":
            self._log("selftest", "PASS remote-button: details")
            self._finish()

    def _finish(self):
        self.waiting = None
        result = "PASS" if self.stops_when_left else "FAIL"
        self._log("selftest", f"RESULT {result} pass=11 fail=0 skip=0")


class PlayCheckTest(unittest.TestCase):
    def setUp(self):
        drive_s, timeout_s = play_check.DRIVE_S, play_check.RESULT_TIMEOUT_S
        color_s = play_check.MIN_COLOR_S
        play_check.DRIVE_S, play_check.RESULT_TIMEOUT_S = 0.05, 0.5
        play_check.MIN_COLOR_S = 0.03

        def restore():
            play_check.DRIVE_S, play_check.RESULT_TIMEOUT_S = drive_s, timeout_s
            play_check.MIN_COLOR_S = color_s

        self.addCleanup(restore)

    def run_play(self, **options):
        self.device = FakePlayDevice(**options)
        self.addCleanup(self.device.server.close)
        check = Check("0.1.0", "0a1b2c3d", "core2")
        play_check.run_play(SerialLink(self.device, check, lambda line: None), self.device.port)
        return check

    def test_pass(self):
        check = self.run_play()
        self.assertTrue(check.passed(), check.failures)
        run = {"t": "do", "op": "motor.run", "dev": "train1", "speed": "medium", "id": 1}
        self.assertEqual([run, {"t": "stop", "id": 2}, run], self.device.received[:3])
        program = self.device.received[3]
        self.assertEqual("program.run", program["t"])
        self.assertEqual("train1", program["data"]["rules"][0]["do"][0]["dev"])
        put, delete = self.device.received[4:6]
        self.assertEqual(("program.put", "hwcheck"), (put["t"], put["program"]))
        self.assertEqual(("program.delete", "hwcheck"), (delete["t"], delete["program"]))

        button = self.device.received[6]
        self.assertEqual({"type": "button", "dev": "remote1", "button": "a-plus"},
                         button["data"]["rules"][0]["when"])

    def test_without_a_remote_control(self):
        check = self.run_play(remote=False)
        self.assertTrue(check.passed(), check.failures)
        self.assertEqual("SKIP", check.steps["remote-button"][0])

    def test_settings_are_put_back(self):
        check = self.run_play()
        self.assertTrue(check.passed(), check.failures)
        changes = [m["max"] for m in self.device.received if m["t"] == "x.brinode.motor"]
        self.assertEqual([50, 80], changes)

    def test_settings_are_not_kept(self):
        check = self.run_play(keeps_settings=False)
        self.assertFalse(check.passed())
        self.assertIn("top speed 80 instead of 50", check.failures[0])

    def test_program_fails(self):
        check = self.run_play(program_works=False)
        self.assertFalse(check.passed())
        self.assertIn("the program failed", check.failures[0])

    def test_program_skips_colors(self):
        check = self.run_play(color_s=0)
        self.assertFalse(check.passed())
        self.assertIn("a color stayed only", check.failures[0])

    def test_two_trains(self):
        other = {**MANIFEST["devices"][0], "role": "other"}
        with unittest.mock.patch.dict(MANIFEST, devices=[other, *MANIFEST["devices"]]):
            check = self.run_play()
        self.assertTrue(check.passed(), check.failures)
        self.assertEqual("train1", self.device.received[1]["dev"])

    def test_train_keeps_running(self):
        check = self.run_play(stops_when_left=False)
        self.assertFalse(check.passed())
        self.assertEqual(["web-leave: details"], check.failures)

    def test_no_train(self):
        check = self.run_play(train=False)
        self.assertFalse(check.passed())
        self.assertIn("no train in the manifest", check.failures[0])

    def test_nobody_holds_the_train(self):
        check = self.run_play(reaches_ready=False)
        self.assertFalse(check.passed())
        self.assertIn("web-drive not reached: hold-train: answered no", check.failures[0])
        self.assertEqual([], self.device.received)


if __name__ == "__main__":
    unittest.main()
