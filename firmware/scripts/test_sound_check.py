"""Tests for the sound check with a simulated device: python -m unittest discover scripts"""

import unittest

import sound_check
from serial_link import Check, SerialLink

STEPS = ("horn-plays", "heard-horn", "drive-plays", "heard-drive", "sound-memory", "sound-stack")


class FakeSoundDevice:
    SUITE = "sound"
    MANUAL_GROUP = "heard"

    def __init__(self, failing=(), steps=STEPS):
        self.failing = failing
        self.steps = steps
        self.output = []
        self.commands = []

    def write(self, data):
        command = data.decode().strip()
        self.commands.append(command)
        if command == "info":
            self._log("app", "INFO version=0.1.0 commit=0a1b2c3d env=core2")
        elif command.startswith(f"selftest {self.SUITE}"):
            self._log("selftest", f"START {self.SUITE}, {len(self.steps)} steps")
            for name in self.steps:
                if f"skip {self.MANUAL_GROUP}" in command and name.startswith(self.MANUAL_GROUP):
                    self._log("selftest", f"SKIP {name}: passed before")
                else:
                    self._log("selftest", f"{'FAIL' if name in self.failing else 'PASS'} {name}: x")
            self._log("selftest", f"RESULT {'FAIL' if self.failing else 'PASS'} pass=1 fail=0")

    def reset_input_buffer(self):
        self.output.clear()

    def readline(self):
        return self.output.pop(0) if self.output else b""

    def _log(self, tag, text):
        self.output.append(f"[    1.234] I {tag}: {text}\r\n".encode())


class SoundCheckTest(unittest.TestCase):
    def run_sound(self, device, skip_manual=False):
        check = Check("0.1.0", "0a1b2c3d", "core2")
        sound_check.run_sound(SerialLink(device, check, lambda line: None), skip_manual)
        return check

    def test_pass(self):
        self.assertTrue(self.run_sound(FakeSoundDevice()).passed())

    def test_without_a_person(self):
        device = FakeSoundDevice()
        self.assertTrue(self.run_sound(device, skip_manual=True).passed())
        self.assertIn("selftest sound skip heard", device.commands)

    def test_failed_step(self):
        check = self.run_sound(FakeSoundDevice(failing=("drive-plays",)))
        self.assertFalse(check.passed())
        self.assertTrue(any("drive-plays" in failure for failure in check.failures))

    def test_board_without_sound(self):
        self.assertFalse(self.run_sound(FakeSoundDevice(steps=())).passed())


if __name__ == "__main__":
    unittest.main()
