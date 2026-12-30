"""Tests for the check of the remote control, with a simulated device:
python -m unittest discover scripts"""

import tempfile
import unittest
import unittest.mock
from pathlib import Path

import remote_check
from serial_link import Check, SerialLink

DRIVE_STEPS = {
    "connect-devices": "hub \"zug\", remote control \"Handset\"",
    "hold-train": "answered yes",
    "plus-faster": "5 x a+: 50 %, current off 58, on 100 mA",
    "limit-keeps": "5 x a+: 30 % 87 mA, without limit 80 % 116 mA",
}


class FakeDevice:
    """Serial side of the firmware (src/app.cpp)."""

    def __init__(self, failing=(), restarts=True):
        self.failing = failing
        self.restarts = restarts
        self.output = []
        self.commands = []

    def write(self, data):
        command = data.decode().strip()
        self.commands.append(command)
        if command == "info":
            self._log("app", "INFO version=0.1.0 commit=0a1b2c3d env=core2")
        elif command == "restart":
            self._log("app", "RESTART now")
            if self.restarts:
                self.output.append(b"ets Jul 29 2019 12:21:46\r\n")
                self._log("app", "ready")
        elif command.startswith("selftest remote-restart"):
            self._run({"restart-connected": "hub 9 s, remote control 7 s after the start"}, [])
        elif command.startswith("selftest remote"):
            skipped = command.split(" skip ")[1].split(",") if " skip " in command else []
            self._run(DRIVE_STEPS, skipped)

    def _run(self, steps, skipped):
        self._log("selftest", f"START x, {len(steps)} steps")
        failed = 0
        for name, detail in steps.items():
            if name.split("-")[0] in skipped:
                self._log("selftest", f"SKIP {name}: passed before")
                continue
            failed += name in self.failing
            self._log("selftest", f"{'FAIL' if name in self.failing else 'PASS'} {name}: {detail}")
        self._log("selftest", f"RESULT {'FAIL' if failed else 'PASS'} pass=1 fail=0 skip=0")

    def reset_input_buffer(self):
        self.output.clear()

    def readline(self):
        return self.output.pop(0) if self.output else b""

    def _log(self, tag, text):
        self.output.append(f"[    1.234] I {tag}: {text}\r\n".encode())


class RemoteCheckTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name, "passed.json")

    def link(self, device):
        return SerialLink(device, Check("0.1.0", "0a1b2c3d", "core2"), lambda line: None)

    def drive(self, device, only_open=False):
        link = self.link(device)
        remote_check.run_remote(link, remote_check.PassedDriveGroups(self.path), "0a1b2c3d",
                                only_open)
        return link.check

    def test_drive(self):
        device = FakeDevice()
        self.assertTrue(self.drive(device).passed())
        self.assertIn("selftest remote", device.commands)

    def test_only_what_is_open_but_always_with_somebody_who_holds_the_train(self):
        self.assertFalse(self.drive(FakeDevice(failing=["limit-keeps"])).passed())
        device = FakeDevice()
        self.assertTrue(self.drive(device, only_open=True).passed())
        self.assertIn("selftest remote skip plus", device.commands)

    def restart(self, device):
        link = self.link(device)
        remote_check.run_restart(link)
        return link.check

    def test_restart(self):
        device = FakeDevice()
        check = self.restart(device)
        self.assertTrue(check.passed(), check.failures)
        self.assertEqual(["restart", "selftest remote-restart"], device.commands[-2:])

    def test_ready_of_the_first_start_does_not_count(self):
        device = FakeDevice(restarts=False)
        write = device.write

        def still_starting(data):
            if data == b"restart\n":
                device._log("app", "ready")
            write(data)

        device.write = still_starting
        with unittest.mock.patch.object(remote_check, "RESTART_TIMEOUT_S", 0.1):
            check = self.restart(device)
        self.assertIn("did not start again", check.failures[0])

    def test_not_back_after_restart(self):
        check = self.restart(FakeDevice(failing=["restart-connected"]))
        self.assertEqual(["restart-connected: hub 9 s, remote control 7 s after the start"],
                         check.failures)
        self.assertFalse(check.passed())

    def test_device_does_not_start_again(self):
        with unittest.mock.patch.object(remote_check, "RESTART_TIMEOUT_S", 0.1):
            check = self.restart(FakeDevice(restarts=False))
        self.assertIn("did not start again", check.failures[0])

    def test_names_match_the_firmware(self):
        sources = Path(__file__).parent.parent / "src"
        test = sources.joinpath("hardware_test.cpp").read_text("utf-8")
        for name in ("connect", "hold", "plus", "minus", "red", "limit", "green", "wheels",
                     "color", "restart"):
            self.assertIn(f'"{name}-', test)
        for suite in ("remote", "remote-restart"):
            self.assertIn(f'suiteOf("{suite}"', test)
        self.assertLess(len("plus,minus,wheels,red,limit,green,color"), 64)
        for line in ("ready", "RESTART now"):
            self.assertIn(f'LOG_I(kTag, "{line}")', sources.joinpath("app.cpp").read_text("utf-8"))


if __name__ == "__main__":
    unittest.main()
