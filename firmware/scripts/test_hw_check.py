"""Tests for the hardware check with a simulated device:
python -m unittest discover scripts"""

import hashlib
import json
import socket
import tempfile
import threading
import unittest
import unittest.mock
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import hw_check
import network_check
from device_client import DeviceClient, LogRecorder

WEB_VERSION = (network_check.build_info.FIRMWARE_DIR / "data" / "www" / "version.txt").read_text(
    encoding="utf-8").strip()


class FakeDevice:
    """Answers like the firmware (src/app.cpp, lib/selftest)."""

    def __init__(self, info="INFO version=0.1.0 commit=0a1b2c3d env=core2 board=\"Core2\"",
                 result="RESULT PASS pass=21 fail=0 skip=0", lost_commands=0,
                 modes=("client",), earlier=(), improv=True):
        self.improv = improv
        self.info = info
        self.result = result
        self.lost_commands = lost_commands
        self.modes = list(modes)  # answers to "network", the last one is repeated
        self.output = [b"ets Jul 29 2019 12:21:46\r\n", b"\xff\xfe\r\n"]
        for text in earlier:
            self._log("selftest", text)

    def write(self, data):
        if self.lost_commands > 0:
            self.lost_commands -= 1
        elif data == b"info\n":
            self._log("app", self.info)
        elif data == b"network\n":
            mode = self.modes.pop(0) if len(self.modes) > 1 else self.modes[0]
            self._log("app", f"NETWORK mode={mode} name=train ip=192.168.1.5")
        elif data == hw_check.IMPROV_REQUEST:
            if self.improv:
                self.output.append(b"\n")
                self.output.append(b"IMPROV\x01\x01\x01\x04\xe4\n")
        elif data == b"credentials\n":
            self.output.append(b"CREDENTIALS name=train password=secret\r\n")
        elif data in (b"selftest\n", b"selftest auto\n"):
            self.manual = data == b"selftest\n"
            for text in ("START 21 steps", "PASS psram: 4096 kB", self.result):
                self._log("selftest", text)

    def reset_input_buffer(self):
        self.output.clear()

    def readline(self):
        return self.output.pop(0) if self.output else b""

    def _log(self, tag, text):
        self.output.append(f"[    1.234] I {tag}: {text}\r\n".encode())


def run(device, out=lambda line: None):
    check = hw_check.Check("0.1.0", "0a1b2c3d", "core2")
    hw_check.run(device, check, out=out)
    return check


class HwCheckTest(unittest.TestCase):
    def test_pass(self):
        self.assertTrue(run(FakeDevice()).passed())

    def test_no_answer_for_the_web_installer(self):
        with unittest.mock.patch.object(hw_check, "CONNECT_TIMEOUT_S", 0.1):
            check = run(FakeDevice(improv=False))
        self.assertEqual(["improv: no answer for the web installer"], check.failures)

    def test_manual_steps_can_be_skipped(self):
        for skip in (False, True):
            device = FakeDevice()
            check = hw_check.Check("0.1.0", "0a1b2c3d", "core2")
            hw_check.run(device, check, lambda line: None, skip_manual=skip)
            self.assertTrue(check.passed())
            self.assertEqual(not skip, device.manual)

    def test_lost_command_is_repeated(self):
        self.assertTrue(run(FakeDevice(lost_commands=1)).passed())

    def test_failed_step(self):
        self.assertFalse(run(FakeDevice(result="RESULT FAIL pass=20 fail=1 skip=0")).passed())

    def test_result_of_an_earlier_run_does_not_count(self):
        earlier = ("START 21 steps", "RESULT PASS pass=21 fail=0 skip=0")
        failing = "RESULT FAIL pass=20 fail=1 skip=0"
        self.assertFalse(run(FakeDevice(result=failing, earlier=earlier)).passed())

    def test_start_discards_the_previous_result(self):
        check = hw_check.Check("1", "2", "3")
        check.feed("[    1.000] I selftest: RESULT PASS pass=1 fail=0 skip=0")
        check.feed("[    2.000] I selftest: START 21 steps")
        self.assertTrue(check.started)
        self.assertIsNone(check.result)

    def test_other_commit_on_device(self):
        check = run(FakeDevice(info="INFO version=0.1.0 commit=ffffffff env=core2"))
        self.assertFalse(check.passed())
        self.assertEqual(["commit: device ffffffff, sources 0a1b2c3d"], check.failures)

    def test_silent_device(self):
        original, hw_check.CONNECT_TIMEOUT_S = hw_check.CONNECT_TIMEOUT_S, 0.05
        try:
            check = run(FakeDevice(info="", lost_commands=100))
        finally:
            hw_check.CONNECT_TIMEOUT_S = original
        self.assertFalse(check.passed())

    def test_waits_for_wifi_and_hides_the_password(self):
        lines = []
        check = run(FakeDevice(modes=["connecting", "accessPoint", "client"]), out=lines.append)
        self.assertTrue(check.passed())
        self.assertEqual("secret", check.password)
        self.assertEqual("192.168.1.5", check.network["ip"])
        self.assertTrue(any("choose your Wi-Fi" in line for line in lines))
        self.assertFalse(any("secret" in line for line in lines))

    def test_secrets_file(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory, "secrets.ini")
            self.assertIsNone(hw_check.update_secrets(path, "train", "secret"))
            content = path.read_text(encoding="utf-8")
            self.assertIn("device_name = train", content)
            self.assertIsNone(hw_check.update_secrets(path, "train", "secret"))
            renamed = hw_check.update_secrets(path, "other", "secret")
            self.assertIn('"train"', renamed)
            self.assertIn('"other"', renamed)
            self.assertIn("another password", hw_check.update_secrets(path, "train", "new"))
            self.assertEqual(content, path.read_text(encoding="utf-8"))

    def test_ignores_text_that_is_not_a_log_line(self):
        check = hw_check.Check("1", "2", "3")
        check.feed("RESULT PASS pass=1 fail=0 skip=0")
        check.feed("app: INFO version=1 commit=2 env=3")
        self.assertFalse(check.info_seen)
        self.assertIsNone(check.result)


class FakeNetworkDevice:
    """HTTP and Telnet side of the firmware (lib/net), with two app slots."""

    PASSWORD = "secret"

    def __init__(self, **faults):
        self.faults = faults
        self.partition = "app0"
        self.last_update = "none"
        self.web_files = faults.get("web_files", False)  # "old": another version
        self.boot_id = 0
        self.uploads = 0
        self.busy = list(faults.get("busy", ()))
        device = self

        class Handler(BaseHTTPRequestHandler):
            def answer(self, status, body="", headers=()):
                self.send_response(status)
                for header in headers:
                    self.send_header(*header)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body.encode())

            def log_message(self, *args):
                pass

            def authorized(self):
                # Only the client's side is of interest: compare with its own calculation.
                sent = dict(part.strip().split("=", 1) for part in
                            self.headers.get("Authorization", "Digest =").split(" ", 1)[1].split(","))
                ha1 = md5(f"admin:Login Required:{device.PASSWORD}")
                ha2 = md5(f"{self.command}:{self.path}")
                cnonce = sent.get("cnonce", "").strip('"')
                expected = md5(f"{ha1}:abc:00000001:{cnonce}:auth:{ha2}")
                return sent.get("response") == f'"{expected}"'

            def do_GET(self):
                if self.path == "/api/info":
                    self.answer(200, json.dumps(device.info()))
                elif self.path == "/diag":
                    self.answer(200, "<h1>BriNode diagnostics</h1>")
                elif self.path == "/" and device.web_files:
                    self.answer(200, "<h1>BriNode</h1>")
                elif self.path == "/version.txt" and device.web_files:
                    self.answer(200, WEB_VERSION if device.web_files is True else "old")
                elif self.path == "/update":
                    self.answer(401, headers=[("WWW-Authenticate",
                                               'Digest realm="Login Required", qop="auth", '
                                               'nonce="abc", opaque="def"')])
                else:
                    self.answer(404)

            def do_POST(self):
                size = int(self.headers["Content-Length"])
                body = self.rfile.read(size)
                device.uploads += 1
                if len(body) < size:
                    return  # given up by the sender
                if not self.authorized() and not device.faults.get("any_password"):
                    return self.answer(401)
                image = body.split(b"\r\n\r\n", 1)[1]
                if image.startswith(b"\xe9"):
                    device.install("test=rollback" in self.path)
                elif image[8:16] == b"littlefs":
                    device.web_files = True
                    device.restarted()
                else:
                    return self.answer(400, "neither firmware nor file system image")
                self.answer(200, "installed, restarting")

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.telnet = socket.create_server(("127.0.0.1", 0))
        for target in (self.server.serve_forever, self.serve_telnet):
            threading.Thread(target=target, daemon=True).start()

    def close(self):
        self.server.shutdown()
        self.server.server_close()
        self.telnet.close()

    def serve_telnet(self):
        while True:
            try:
                connection, _ = self.telnet.accept()
            except OSError:
                return
            with connection:
                connection.sendall(b"[    1.234] I app: ready\r\n")

    def restarted(self):
        self.boot_id += 1

    def info(self):
        return {"version": "0.1.0", "commit": "0a1b2c3d", "env": "core2", "heapFree": 100000,
                "uptimeMs": 20000, "bootId": self.boot_id, "partition": self.partition,
                "rssi": self.faults.get("rssi", -50),
                "bssid": "24:0A:C4:01:1A:2B", "channel": 6,
                "updateProgress": self.busy.pop(0) if self.busy else -1,
                "lastUpdate": self.last_update, "webFiles": self.web_files}

    def install(self, broken):
        if broken and not self.faults.get("keeps_broken"):
            self.last_update = "rolledBack"
        else:
            self.partition = "app1" if self.partition == "app0" else "app0"
            self.last_update = "confirmed"
        self.restarted()


def md5(text):
    return hashlib.md5(text.encode()).hexdigest()


class NetworkCheckTest(unittest.TestCase):
    def check(self, only=None, **faults):
        self.lines = []
        device = FakeNetworkDevice(**faults)
        self.addCleanup(device.close)
        client = DeviceClient("127.0.0.1", device.server.server_port,
                              device.telnet.getsockname()[1])
        pio_calls = []

        def pio(*args, out):
            pio_calls.append(args)
            if "upload" in args:
                out("Options: {'auth': 'secret'}")
                if device.faults.get("espota_failures", 0) > 0:
                    device.faults["espota_failures"] -= 1
                    out("No response from the ESP")
                    raise network_check.subprocess.CalledProcessError(1, "platformio")
                device.install(False)

        with tempfile.TemporaryDirectory() as directory:
            check = network_check.NetworkCheck(
                {"version": "0.1.0", "commit": "0a1b2c3d", "env": "core2"},
                "localhost", "127.0.0.1", "secret", client, pio, out=self.lines.append,
                recorder=LogRecorder("127.0.0.1", device.telnet.getsockname()[1]))
            check.build_dir = Path(directory)
            Path(directory, "firmware.bin").write_bytes(b"\xe9" + bytes(200000))
            Path(directory, "littlefs.bin").write_bytes(bytes(8) + b"littlefs" + bytes(100))
            check.STEPS = [step for step in check.STEPS if step != "mdns"]
            with unittest.mock.patch.object(network_check.socket, "gethostbyname",
                                            return_value="127.0.0.1"):
                check.run(only)
        return check, pio_calls

    def test_all_steps_pass(self):
        check, pio_calls = self.check()
        self.assertEqual([], check.failures)
        self.assertEqual([("run", "-e", "core2", "-t", "buildfs"),
                          ("run", "-e", "core2-ota"),
                          ("run", "-e", "core2-ota", "-t", "upload")], pio_calls)
        self.assertTrue(any("Options: {'auth': '***'}" in line for line in self.lines))
        self.assertFalse(any("secret" in line for line in self.lines))

    def test_web_files_are_replaced_only_if_they_differ(self):
        for before, builds in ((True, 0), ("old", 1)):
            check, pio_calls = self.check(only="web_files", web_files=before)
            self.assertEqual([], check.failures)
            self.assertEqual(builds, len(pio_calls))

    def test_espota_is_tried_twice(self):
        check, pio_calls = self.check(only="espota_update", espota_failures=1)
        self.assertEqual([], check.failures)
        self.assertEqual(3, len(pio_calls))
        check, _ = self.check(only="espota_update", espota_failures=2)
        self.assertEqual(1, len(check.failures))
        self.assertTrue(any("No response from the ESP" in line for line in self.lines))

    def test_pio_output_is_passed_on(self):
        lines = []
        network_check.run_pio("--version", out=lines.append)
        self.assertTrue(any("PlatformIO" in line for line in lines))
        with self.assertRaises(network_check.subprocess.CalledProcessError):
            network_check.run_pio("no-such-command", out=lines.append)

    def test_missing_password_check_is_found(self):
        check, _ = self.check(any_password=True)
        self.assertTrue(check.failures[0].startswith("net-wrong-password"))

    def test_missing_rollback_is_found(self):
        original, network_check.RESTART_TIMEOUT_S = network_check.RESTART_TIMEOUT_S, 1.5
        try:
            check, _ = self.check(keeps_broken=True)
        finally:
            network_check.RESTART_TIMEOUT_S = original
        self.assertEqual(1, len(check.failures))
        self.assertIn("net-rollback", check.failures[0])
        # The device log belongs to the report of a failure.
        self.assertTrue(any("I app: ready" in line for line in self.lines))

    def test_waits_for_the_name(self):
        lines = []
        check = network_check.NetworkCheck({"env": "core2"}, "train", "10.0.0.5", "secret",
                                           out=lines.append)
        answers = [OSError(), OSError(), "10.0.0.5"]
        with unittest.mock.patch.object(network_check.socket, "gethostbyname",
                                        side_effect=answers), \
                unittest.mock.patch.object(network_check.time, "sleep"):
            check.wait_for_name()
        self.assertIn("train.local = 10.0.0.5", lines[0])

    def test_single_step(self):
        check, pio_calls = self.check(only="browser_update")
        self.assertEqual([], check.failures)
        self.assertEqual([], pio_calls)
        self.assertEqual(1, sum(line.startswith("PASS") for line in self.lines))
        self.assertTrue(any("100 % sent" in line for line in self.lines))

    def test_weak_signal_is_reported(self):
        self.check(only="info", rssi=-85)
        self.assertTrue(any("WARNING: weak signal" in line for line in self.lines))

    def test_waits_for_an_earlier_update(self):
        original, network_check.time.sleep = network_check.time.sleep, lambda seconds: None
        try:
            check, _ = self.check(only="browser_update", busy=[30, 30, 60])
        finally:
            network_check.time.sleep = original
        self.assertEqual([], check.failures)
        self.assertTrue(any("60 % of an earlier update" in line for line in self.lines))


if __name__ == "__main__":
    unittest.main()
