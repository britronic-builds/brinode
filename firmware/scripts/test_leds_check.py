"""Tests for the check of the lamps with a simulated device: python -m unittest discover scripts"""

import unittest

import leds_check
from serial_link import Check, SerialLink
from test_sound_check import FakeSoundDevice

STEPS = ("leds-output", "seen-leds", "leds-memory")


class FakeLedsDevice(FakeSoundDevice):
    SUITE = "leds"
    MANUAL_GROUP = "seen"

    def __init__(self, failing=(), steps=STEPS):
        super().__init__(failing, steps)


class LedsCheckTest(unittest.TestCase):
    def run_leds(self, device, skip_manual=False):
        check = Check("0.1.0", "0a1b2c3d", "core2")
        leds_check.run_leds(SerialLink(device, check, lambda line: None), skip_manual)
        return check

    def test_pass(self):
        self.assertTrue(self.run_leds(FakeLedsDevice()).passed())

    def test_without_a_person(self):
        device = FakeLedsDevice()
        self.assertTrue(self.run_leds(device, skip_manual=True).passed())
        self.assertIn("selftest leds skip seen", device.commands)

    def test_failed_step(self):
        self.assertFalse(self.run_leds(FakeLedsDevice(failing=("leds-output",))).passed())

    def test_board_without_lamps(self):
        self.assertFalse(self.run_leds(FakeLedsDevice(steps=())).passed())


if __name__ == "__main__":
    unittest.main()
