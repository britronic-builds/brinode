"""Tests for the power check with a simulated device: python -m unittest discover scripts"""

import unittest
import unittest.mock

import power_check
from serial_link import Check, SerialLink
from test_touch_check import FakeRecorder


class FakePowerDevice:
    def __init__(self, battery_run=None):
        self.battery_run = battery_run
        self.output = []

    def write(self, data):
        command = data.decode().strip()
        if command == "info":
            self._log("app", "INFO version=0.1.0 commit=0a1b2c3d env=core2")
        elif command == "network":
            self._log("app", "NETWORK mode=client name=lpu ip=192.168.1.5")
        elif command == "battery" and self.battery_run:
            self._log("app", f"BATTERY RUN {self.battery_run}")
        elif command == "selftest power":
            self._log("selftest", "START power, 8 steps")

    def reset_input_buffer(self):
        self.output.clear()

    def readline(self):
        return self.output.pop(0) if self.output else b""

    def _log(self, tag, text):
        self.output.append(f"[  100.000] I {tag}: {text}\r\n".encode())


class PowerCheckTest(unittest.TestCase):
    def setUp(self):
        self.check = Check("0.1.0", "0a1b2c3d", "core2")
        self.lines = []
        patch = unittest.mock.patch.object(power_check, "CONNECT_TIMEOUT_S", 0.2)
        patch.start()
        self.addCleanup(patch.stop)

    def link(self, device):
        return SerialLink(device, self.check, self.lines.append)

    def run_power(self, *steps):
        lines = [f"[  150.000] I selftest: {step}" for step in steps]
        power_check.run_power(self.link(FakePowerDevice()), lambda ip: FakeRecorder(lines), 0.5)
        return self.check

    def test_power_passes(self):
        check = self.run_power("PASS cable-out: USB 0 mV",
                               "PASS current-dark: 72 mA, 6.9 h, 0 x interrupted",
                               "RESULT PASS pass=8 fail=0 skip=0")
        self.assertTrue(check.passed())

    def test_power_fails(self):
        check = self.run_power("FAIL current-dark: 95 mA", "RESULT FAIL pass=7 fail=1 skip=0")
        self.assertFalse(check.passed())
        self.assertEqual(["current-dark: 95 mA"], check.failures)

    def test_power_without_result(self):
        self.assertIn("no result", self.run_power("PASS cable-out: 0 mV").failures[0])

    def run_runtime(self, battery_run):
        power_check.run_runtime(self.link(FakePowerDevice(battery_run)))
        return self.check.failures

    def test_runtime(self):
        failures = self.run_runtime("minutes=187 start=98%/4110mV end=0%/3290mV reason=empty")
        self.assertEqual([], failures)
        self.assertIn(">>> On battery for 3 h 07 min, from 98%/4110mV to 0%/3290mV", self.lines)

    def test_runtime_ended_early(self):
        self.assertIn("cable", self.run_runtime(
            "minutes=20 start=98%/4110mV end=90%/4000mV reason=cable")[0])

    def test_runtime_switched_off_by_hand(self):
        self.assertIn("by hand", self.run_runtime(
            "minutes=20 start=98%/4110mV end=90%/4000mV reason=open")[0])

    def test_runtime_unused(self):
        self.assertIn("nobody used it", self.run_runtime(
            "minutes=20 start=98%/4110mV end=90%/4000mV reason=unused")[0])

    def test_runtime_without_record(self):
        self.assertIn("no run recorded", self.run_runtime("none")[0])

    def test_runtime_without_answer(self):
        self.assertIn("no answer", self.run_runtime(None)[0])


if __name__ == "__main__":
    unittest.main()
