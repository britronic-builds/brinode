"""Tests for the touch check with a simulated device: python -m unittest discover scripts"""

import tempfile
import unittest
import unittest.mock
from pathlib import Path

import touch_check
from lego_check import PassedGroups
from serial_link import Check, SerialLink

GOOD = "0 lost, 0 scrolled, 1 beside; reaction 30/52 ms, pause 41 ms"
BAD = "3 lost, 1 scrolled, 0 beside; reaction 60/152 ms, pause 141 ms"


class FakeTouchDevice:
    def __init__(self, failing=(), mode="client"):
        self.failing = failing
        self.mode = mode
        self.output = []
        self.commands = []

    def write(self, data):
        command = data.decode().strip()
        self.commands.append(command)
        if command == "info":
            self._log("app", "INFO version=0.1.0 commit=0a1b2c3d env=core2")
        elif command == "network":
            self._log("app", f"NETWORK mode={self.mode} name=lpu ip=192.168.1.5")
        elif command.startswith("selftest touch-quality"):
            self._log("selftest", "START touch-quality, 2 steps")
            for name in ("idle-taps", "search-taps", "feel-better"):
                if name.split("-")[0] in command:
                    self._log("selftest", f"SKIP {name}: passed before")
                elif name in self.failing:
                    self._log("selftest", f"FAIL {name}: {BAD}")
                else:
                    self._log("selftest", f"PASS {name}: {GOOD}")
            self._log("selftest", f"RESULT {'FAIL' if self.failing else 'PASS'} pass=1 fail=0")
        elif command == "selftest touch-battery":
            self._log("selftest", "START touch-battery, 2 steps", 100.0)

    def reset_input_buffer(self):
        self.output.clear()

    def readline(self):
        return self.output.pop(0) if self.output else b""

    def _log(self, tag, text, seconds=1.234):
        self.output.append(f"[{seconds:9.3f}] I {tag}: {text}\r\n".encode())


class FakeRecorder:
    def __init__(self, lines):
        self.lines = lines

    def start(self):
        pass

    def stop(self):
        pass


class TouchCheckTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.passed = PassedGroups(Path(directory.name, "passed.json"))
        self.check = Check("0.1.0", "0a1b2c3d", "core2")

    def run_touch(self, device, commit="0a1b2c3d", only_open=False):
        self.check = Check("0.1.0", "0a1b2c3d", "core2")
        touch_check.run_touch(SerialLink(device, self.check, lambda line: None), self.passed,
                              commit, only_open)
        return self.check

    def test_pass(self):
        self.assertTrue(self.run_touch(FakeTouchDevice()).passed())

    def test_only_what_is_open_with_this_firmware(self):
        check = self.run_touch(FakeTouchDevice(failing=["search-taps"]))
        self.assertEqual([f"search-taps: {BAD}"], check.failures)
        device = FakeTouchDevice()
        self.assertTrue(self.run_touch(device, only_open=True).passed())
        self.assertIn("selftest touch-quality skip idle,feel", device.commands)
        device = FakeTouchDevice()  # another firmware starts over
        self.run_touch(device, commit="ffffffff", only_open=True)
        self.assertIn("selftest touch-quality", device.commands)

    def run_battery(self, lines, mode="client", timeout=0.5):
        addresses = []

        def recorder(ip):
            addresses.append(ip)
            return FakeRecorder(lines)

        link = SerialLink(FakeTouchDevice(mode=mode), self.check, lambda line: None)
        with unittest.mock.patch.object(touch_check, "CONNECT_TIMEOUT_S", 0.2):
            return touch_check.run_battery(link, recorder, timeout), addresses

    def test_battery_is_only_recorded(self):
        ok, addresses = self.run_battery([
            "[   50.000] I selftest: PASS battery-taps: an earlier run",
            "[   51.000] I selftest: RESULT PASS pass=2 fail=0 skip=0",
            "[  100.000] I selftest: START touch-battery, 2 steps",
            "[  110.000] I selftest: PASS battery-unplug: on battery, 80 %, 3900 mV",
            f"[  150.000] E selftest: FAIL battery-taps: {BAD}",
            "[  150.010] I selftest: RESULT FAIL pass=1 fail=1 skip=0"])
        self.assertTrue(ok)
        self.assertEqual(["192.168.1.5"], addresses)
        self.assertEqual(("FAIL", BAD), self.check.steps["battery-taps"])

    def test_battery_without_taps(self):
        ok, _ = self.run_battery([
            "[  250.000] E selftest: FAIL battery-taps: only 3 of 30 taps, 0 lost, 0 scrolled",
            "[  250.010] I selftest: RESULT FAIL pass=1 fail=1 skip=0"])
        self.assertFalse(ok)
        self.assertTrue(self.check.failures)

    def test_battery_that_was_not_measured(self):
        ok, _ = self.run_battery([
            "[  111.000] E selftest: FAIL battery-taps: the panel cannot be watched",
            "[  111.010] I selftest: RESULT FAIL pass=1 fail=1 skip=0"])
        self.assertFalse(ok)
        self.assertEqual(["battery-taps: the panel cannot be watched"], self.check.failures)

    def test_battery_without_answer(self):
        ok, _ = self.run_battery(["[   51.000] I selftest: RESULT PASS pass=2 fail=0 skip=0"])
        self.assertFalse(ok)
        self.assertIn("no result", self.check.failures[0])

    def test_battery_needs_wifi(self):
        ok, addresses = self.run_battery([], mode="ap")
        self.assertFalse(ok)
        self.assertEqual([], addresses)


if __name__ == "__main__":
    unittest.main()
