"""Tests for the check with LEGO devices and for the time limit, with a simulated device:
python -m unittest discover scripts"""

import contextlib
import io
import tempfile
import time
import unittest
import unittest.mock
from pathlib import Path

import hw_check
import include_check
import lego_check
import linker_script
import network_check
from device_client import DeviceClient
from serial_link import Check, SerialLink
from test_hw_check import FakeNetworkDevice

LEGO_STEPS = {
    "connect-devices": "hub \"zug\", remote control \"Handset\"",
    "motor-hold": "answered yes",
    "motor-forward": "off 35, on 100 mA, stopped in 90 ms",
    "keys-a-plus": "a+ pressed and released",
    "off-hub": "shown as lost after 1470 ms",
}


class FakeLegoDevice:
    """Serial side of the firmware (src/app.cpp) with train and remote control."""

    def __init__(self, network=None, failing=(), hub="connected", confirms_stop=True,
                 commit="0a1b2c3d"):
        self.network = network
        self.failing = failing
        self.hub = hub
        self.confirms_stop = confirms_stop
        self.commit = commit
        self.output = []
        self.commands = []
        self.seen_uploads = 0
        self.waiting = False

    def write(self, data):
        command = data.decode().strip()
        self.commands.append(command)
        if command == "info":
            self._log("app", f"INFO version=0.1.0 commit={self.commit} env=core2")
        elif command == "lego":
            self._log("app", f"LEGO hub={self.hub} remote=connected motor=0")
        elif command.startswith("selftest lego-update"):
            self._log("selftest", "START lego-update, 4 steps")
            self._step("motor-hold", "answered yes")
            if "motor-hold" in self.failing:
                self._result()
            else:
                self._log("selftest", "READY update-stop")
                self.waiting = True
        elif command.startswith("selftest lego-connect"):
            self._log("selftest", "START lego-connect, 3 steps")
            self._step("connect-devices", "both")
            self._result()
        elif command.startswith("selftest lego"):
            skipped = command.split(" skip ")[1].split(",") if " skip " in command else []
            self._log("selftest", "START lego, 23 steps")
            for name, detail in LEGO_STEPS.items():
                if name.split("-")[0] in skipped:
                    self._log("selftest", f"SKIP {name}: passed before")
                else:
                    self._step(name, detail)
            self._result()

    def _step(self, name, detail):
        self._log("selftest", f"{'FAIL' if name in self.failing else 'PASS'} {name}: {detail}")

    def _result(self):
        self._log("selftest", f"RESULT {'FAIL' if self.failing else 'PASS'} pass=1 fail=0 skip=0")

    def reset_input_buffer(self):
        self.output.clear()

    def readline(self):
        if self.network and self.network.uploads > self.seen_uploads:
            self.seen_uploads = self.network.uploads
            if self.confirms_stop:
                self._log("app", "UPDATE motors stopped after 45 ms")
            if self.waiting:
                self.waiting = False
                self._step("update-stop", "off 35, on 100 mA, stopped in 60 ms")
                self._result()
        if self.output:
            return self.output.pop(0)
        time.sleep(0.002)
        return b""

    def _log(self, tag, text):
        self.output.append(f"[    1.234] I {tag}: {text}\r\n".encode())


def new_check():
    return Check("0.1.0", "0a1b2c3d", "core2")


class LegoCheckTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name, "passed.json")

    def run_lego(self, device, only_open=False):
        check = new_check()
        link = SerialLink(device, check, lambda line: None)
        lego_check.run_lego(link, lego_check.PassedGroups(self.path), "0a1b2c3d", only_open)
        return check

    def test_pass(self):
        device = FakeLegoDevice()
        self.assertTrue(self.run_lego(device).passed())
        self.assertIn("selftest lego", device.commands)

    def test_only_what_is_open(self):
        check = self.run_lego(FakeLegoDevice(failing=["keys-a-plus"]))
        self.assertFalse(check.passed())
        self.assertEqual(["keys-a-plus: a+ pressed and released"], check.failures)
        device = FakeLegoDevice()
        self.assertTrue(self.run_lego(device, only_open=True).passed())
        self.assertIn("selftest lego skip motor,off", device.commands)
        # Now everything has passed; the complete check still repeats all of it.
        device = FakeLegoDevice()
        self.run_lego(device, only_open=True)
        self.assertIn("selftest lego skip motor,off,keys", device.commands)
        device = FakeLegoDevice(failing=["motor-forward"])
        self.run_lego(device)
        self.assertIn("selftest lego", device.commands)
        # What fails later is open again.
        self.assertEqual(["off", "keys"], lego_check.PassedGroups(self.path).skippable())

    def test_interrupted_run_counts_up_to_the_last_complete_group(self):
        passed = lego_check.PassedGroups(self.path)
        steps = {"connect-devices": ("PASS", ""), "motor-hold": ("PASS", ""),
                 "motor-forward": ("PASS", "")}
        passed.update(steps, False, "1")
        self.assertEqual([], passed.skippable())
        steps["light-colors"] = ("PASS", "")
        passed.update(steps, False, "1")
        self.assertEqual(["motor"], passed.skippable())
        steps["keys-a-plus"] = ("SKIP", "needs a person")
        passed.update(steps, True, "1")
        self.assertEqual(["motor", "light"], passed.skippable())

    def test_groups_fit_into_the_command(self):
        source = Path(__file__).parent.parent.joinpath("src/hardware_test.cpp").read_text("utf-8")
        for group in ("connect", "motor", "light", "keys", "touch", "off"):
            self.assertIn(f'"{group}-', source)
        self.assertLess(len("motor,light,keys,touch,off"), 64)  # RunOptions::skipGroups

    def test_other_firmware(self):
        check = self.run_lego(FakeLegoDevice(commit="ffffffff"))
        self.assertFalse(check.passed())


class LegoNetworkCheckTest(unittest.TestCase):
    def check(self, only, network_faults=None, **faults):
        self.lines = []
        network_device = FakeNetworkDevice(**(network_faults or {}))
        self.addCleanup(network_device.close)
        client = DeviceClient("127.0.0.1", network_device.server.server_port)

        def pio(*args, out):
            if "upload" in args:
                network_device.uploads += 1
                network_device.install(False)

        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        network = network_check.NetworkCheck(
            {"version": "0.1.0", "commit": "0a1b2c3d", "env": "core2"}, "localhost",
            "127.0.0.1", "secret", client, pio, out=self.lines.append)
        network.build_dir = Path(directory.name)
        Path(directory.name, "firmware.bin").write_bytes(b"\xe9" + bytes(600000))
        self.device = FakeLegoDevice(network_device, **faults)
        link = SerialLink(self.device, new_check(), self.lines.append)
        check = lego_check.LegoNetworkCheck(link, network)
        with unittest.mock.patch.object(network_check.socket, "gethostbyname",
                                        return_value="127.0.0.1"):
            check.run(only)
        self.boot_id = network_device.boot_id
        return check

    def test_motor_stop(self):
        check = self.check("motor_stop")
        self.assertEqual([], check.failures)
        self.assertEqual(0, self.boot_id)  # the firmware was not replaced
        self.assertTrue(any("stopped in 60 ms, confirmed by the hub after 45 ms" in line
                            for line in self.lines))

    def test_all_updates_with_connected_devices(self):
        check = self.check(None)
        self.assertEqual([], check.failures)
        self.assertEqual(4, sum(line.startswith("PASS lego-net-") for line in self.lines))
        self.assertEqual(3, self.boot_id)

    def test_motor_not_released(self):
        check = self.check("motor_stop", failing=["motor-hold"])
        self.assertEqual(["lego-net-motor-stop: motor not started: motor-hold: answered yes"],
                         check.failures)

    def test_unconfirmed_stop_is_found(self):
        check = self.check("browser_update", confirms_stop=False)
        self.assertIn("did not confirm", check.failures[0])

    def test_lost_hub_is_found(self):
        check = self.check("browser_update", hub="lost")
        self.assertIn("not connected", check.failures[0])
        self.assertEqual(0, self.boot_id)


class TimeLimitTest(unittest.TestCase):
    def judge(self, work, **arguments):
        self.lines = []
        report = unittest.mock.Mock(path="x.log")
        report.out = lambda line="": self.lines.append(line)
        return hw_check.judged(report, "CHECK", work, **arguments)

    def test_result(self):
        self.assertEqual(0, self.judge(lambda: ([], True)))
        self.assertEqual("CHECK PASS", self.lines[-1])
        self.assertEqual(1, self.judge(lambda: (["a: b"], False)))
        self.assertEqual(["FAIL a: b", "CHECK FAIL"], [self.lines[1], self.lines[-1]])

    def test_every_error_ends_with_fail(self):
        def no_port():
            raise SystemExit("no port")

        def port_in_use():
            raise OSError("in use")

        for work in (no_port, port_in_use):
            self.assertEqual(1, self.judge(work))
            self.assertEqual("CHECK FAIL", self.lines[-1])

    def test_time_is_up(self):
        script = (
            "import time, unittest.mock, hw_check\n"
            "report = unittest.mock.Mock(path='x.log', out=lambda line='': print(line, flush=True))\n"
            "hw_check.judged(report, 'CHECK', lambda: time.sleep(30), limit_s=0.2)\n"
        )
        start = time.monotonic()
        result = network_check.subprocess.run(
            [network_check.sys.executable, "-c", script], cwd=Path(__file__).parent,
            capture_output=True, text=True)
        self.assertLess(time.monotonic() - start, 10)
        self.assertEqual(1, result.returncode)
        self.assertEqual("CHECK FAIL", result.stdout.strip().splitlines()[-1])
        self.assertIn("not finished within", result.stdout)

    def test_limit_is_below_eight_minutes(self):
        self.assertLess(hw_check.TIME_LIMIT_S, 8 * 60 - 15)

    def test_steps_are_checked(self):
        for arguments in (["lego", "--only", "motor_stop"], ["lego-network", "--only", "diag"]):
            with unittest.mock.patch("sys.argv", ["hw_check.py", *arguments]), \
                    contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                hw_check.main()


class LinkerScriptTest(unittest.TestCase):
    def script(self, names):
        code = "".join(f" *libc.a:libc_a-{name}.*(.literal .literal.* .text .text.*)\n"
                       for name in names)
        data = "".join(f" *libc.a:libc_a-{name}.*(.rodata .rodata.*)\n" for name in names)
        files = " ".join(f"*libc.a:libc_a-{name}.*" for name in names)
        return (f".iram0.text :\n{{\n{code}}}\n.dram0.data :\n{{\n{data}}}\n.flash.text :\n{{\n"
                f" *(EXCLUDE_FILE(*libgcov.a {files}) .literal EXCLUDE_FILE(*libgcov.a {files})"
                " .text)\n}\n")

    def test_moves_only_code_of_the_listed_functions(self):
        names = ("memcpy", *linker_script.MOVED)
        changed = linker_script.move_to_flash(self.script(names))
        self.assertEqual(
            self.script(names).count("memcpy"), changed.count("libc_a-memcpy.*"))
        for name in linker_script.MOVED:
            self.assertEqual(1, changed.count(f"libc_a-{name}.*"))  # its constants stay
        self.assertIn("EXCLUDE_FILE(*libgcov.a *libc.a:libc_a-memcpy.*) .literal", changed)

    def test_unknown_script_is_rejected(self):
        with self.assertRaises(ValueError):
            linker_script.move_to_flash(self.script(["memcpy"]))


class IncludeCheckTest(unittest.TestCase):
    def test_same_name_in_another_case(self):
        with tempfile.TemporaryDirectory() as directory:
            project = Path(directory)
            libdeps = project / "libdeps"
            for name in ("lib/devices/src/devices/device.h", "lib/devices/src/devices/registry.h",
                         "src/hal/board.h", "libdeps/LWP3/src/devices/Device.h",
                         "libdeps/LWP3/src/hub/Hub.h", "libdeps/lvgl/lvgl.h"):
                path = project / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            found = include_check.check(project, libdeps)
            self.assertEqual([("device.h", "Device.h")],
                             [(own.name, other.name) for own, other in found])
            (project / "lib/devices/src/devices/device.h").unlink()
            self.assertEqual([], include_check.check(project, libdeps))
            self.assertEqual([], include_check.check(project, project / "missing"))


if __name__ == "__main__":
    unittest.main()
