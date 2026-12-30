"""Hardware checklist of WP-11, seen from the PC: log streams, updates over the air with
right and wrong password, and the way back from a broken firmware."""

import http.client
import re
import socket
import subprocess
import sys
import time

import build_info
from device_client import DeviceClient, LogRecorder

RESTART_TIMEOUT_S = 120
NAME_TIMEOUT_S = 60  # until the PC finds the device by name after a restart
ESPOTA_TRIES = 2
BUSY_TIMEOUT_S = 330  # an update the device is still receiving ends by itself after 300 s
WEAK_SIGNAL_DBM = -80
DEVICE_LINES = 30  # shown after a failure
LOG_LINE = re.compile(r"^\[ *\d+\.\d{3}\] [EWID] [\w-]+: ", re.MULTILINE)


class CheckError(Exception):
    pass


def expect(condition, text):
    if not condition:
        raise CheckError(text)


_running = []  # processes to end if the time is up


def stop_running():
    for process in _running:
        process.kill()


def run_pio(*args, out=print):
    """Runs PlatformIO and passes its output on line by line."""
    command = [sys.executable, "-m", "platformio", *args]
    with subprocess.Popen(command, cwd=build_info.FIRMWARE_DIR, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT) as process:
        _running.append(process)
        pending = b""
        while part := process.stdout.read1(4096):
            # Progress bars overwrite their line with a carriage return.
            *complete, pending = re.split(rb"[\r\n]+", pending + part)
            for line in complete:
                out(line.decode("utf-8", "replace"))
        out(pending.decode("utf-8", "replace"))
    _running.remove(process)
    if process.returncode:
        raise subprocess.CalledProcessError(process.returncode, "platformio " + " ".join(args))


class NetworkCheck:
    """Each check_* method raises an exception or returns a short text for the report."""

    STEPS = ("mdns", "info", "diag", "telnet", "wrong_password", "wrong_file", "browser_update",
             "web_files", "espota_update", "rollback")

    def __init__(self, expected, name, ip, password, client=None, pio=run_pio, out=print,
                 recorder=None):
        self.expected = expected  # version, commit, env
        self.name = name
        self.ip = ip
        self.password = password
        self.client = client or DeviceClient(ip)
        self.pio = pio
        self.out = out
        self.failures = []
        self.recorder = recorder or LogRecorder(ip)
        self.build_dir = build_info.FIRMWARE_DIR / ".pio" / "build" / expected["env"]

    def run(self, only=None):
        self.recorder.start()
        try:
            self.warn_about_signal()
            for step in [only] if only else self.STEPS:
                self.run_step(step)
        finally:
            self.recorder.stop()

    def warn_about_signal(self):
        try:
            info = self.client.info()
            rssi = info["rssi"]
        except (OSError, ValueError, http.client.HTTPException):
            return  # the steps will tell
        self.out(f"Signal at the device: {rssi} dBm, access point {info['bssid']}, "
                 f"channel {info['channel']}")
        if rssi < WEAK_SIGNAL_DBM:
            self.out("WARNING: weak signal. Updates will be slow or fail; move the device closer "
                     "to the access point.")

    def run_step(self, step):
        label = "net-" + step.replace("_", "-")
        self.out(f"... {label}")
        try:
            detail = getattr(self, "check_" + step)()
            self.out(f"PASS {label}: {detail}")
        except (CheckError, OSError, ValueError, KeyError, http.client.HTTPException,
                subprocess.CalledProcessError) as e:
            self.failures.append(f"{label}: {e}")
            self.out(f"FAIL {label}: {e}")
            time.sleep(3)  # for the last lines
            self.out(f"--- last log lines of the device ({len(self.recorder.lines)} received)")
            for line in self.recorder.lines[-DEVICE_LINES:]:
                self.out("    " + line)
            self.out("---")

    def ready(self):
        """Info of the device once it is not busy with another update."""
        deadline = time.monotonic() + BUSY_TIMEOUT_S
        info = self.client.info()
        while info["updateProgress"] >= 0:
            expect(time.monotonic() < deadline, "device stays busy with an earlier update")
            self.out(f"    waiting, device is at {info['updateProgress']} % of an earlier update")
            time.sleep(5)
            info = self.client.info()
        return info

    def upload(self, image, query=""):
        def progress(percent, rate):
            self.out(f"    {percent} % sent, {rate:.0f} kB/s")

        status, body = self.client.upload(image, self.password, query, progress)
        expect(status == 200, f"status {status}: {body}")

    def run_pio(self, *args):
        """Output goes to the report, without empty lines, progress bars and the password,
        which espota prints with its options."""
        def out(line):
            line = line.strip().replace(self.password, "***")
            if line and not line.startswith("Uploading: ["):
                self.out("    | " + line)

        self.pio(*args, out=out)

    def wait_for_name(self):
        """PlatformIO uses the name. After a restart of the device it can take the PC a
        while to find it again."""
        host = self.name + ".local"
        start = time.monotonic()
        while time.monotonic() - start < NAME_TIMEOUT_S:
            try:
                address = socket.gethostbyname(host)
            except OSError:
                time.sleep(1)
                continue
            self.out(f"    {host} = {address}, found after {time.monotonic() - start:.0f} s")
            return
        raise CheckError(f"{host} not found within {NAME_TIMEOUT_S} s")

    def firmware(self):
        path = self.build_dir / "firmware.bin"
        if not path.exists():
            self.run_pio("run", "-e", self.expected["env"])
        return path.read_bytes()

    def check_mdns(self):
        host = self.name + ".local"
        try:
            address = socket.gethostbyname(host)
        except OSError:
            raise CheckError(f"{host} not found, continuing with {self.ip}") from None
        expect(address == self.ip, f"{host} is {address}, the device says {self.ip}")
        return f"{host} = {address}"

    def check_info(self):
        info = self.client.info()
        for key, value in self.expected.items():
            expect(info[key] == value, f"{key}: device {info[key]}, sources {value}")
        return f"{info['version']} {info['commit']}, {info['heapFree'] // 1024} kB free"

    def check_diag(self):
        status, _, body = self.client.get("/diag")
        expect(status == 200 and "BriNode diagnostics" in body, f"status {status}")
        return f"{self.client.base}/diag"

    def check_telnet(self):
        lines = LOG_LINE.findall(self.client.read_telnet())
        expect(lines, "no log lines received")
        return f"{len(lines)} log lines"

    def check_wrong_password(self):
        before = self.ready()
        status, _ = self.client.upload(self.firmware()[:100000], "wrong" + self.password)
        expect(status == 401, f"upload with wrong password: status {status}")
        expect(self.client.info()["bootId"] == before["bootId"], "device restarted")
        return "rejected"

    def check_wrong_file(self):
        status, body = self.client.upload(b"This is not an image." * 100, self.password)
        expect(status == 400, f"status {status}: {body}")
        return f"rejected: {body}"

    def check_browser_update(self):
        before = self.ready()
        self.upload(self.firmware())
        return self.wait_for_new_firmware(before)

    def check_web_files(self):
        """Installs the file system only if the device has another web interface: later that will
        delete stored programs."""
        version = build_info.FIRMWARE_DIR / "data" / "www" / "version.txt"
        wanted = version.read_text(encoding="utf-8").strip()

        def installed():
            status, _, body = self.client.get("/version.txt")
            # Git on Windows may have changed the line ends of the installed file.
            return "\n".join(body.splitlines()) if status == 200 else f"none (status {status})"

        before = self.ready()
        if before["webFiles"] and installed() == wanted:
            return "already installed, not touched"
        self.run_pio("run", "-e", self.expected["env"], "-t", "buildfs")
        self.upload((self.build_dir / "littlefs.bin").read_bytes())
        self.client.wait_for_restart(before, lambda info: info["webFiles"],
                                     RESTART_TIMEOUT_S)
        found = installed()
        expect(found == wanted, f"web interface: {found} instead of {wanted}")
        status, _, _ = self.client.get("/")
        expect(status == 200, f"start page: status {status}")
        return f"installed, {wanted}"

    def check_espota_update(self):
        before = self.ready()
        environment = self.expected["env"] + "-ota"
        self.run_pio("run", "-e", environment)  # so that the upload follows the name lookup
        for remaining in reversed(range(ESPOTA_TRIES)):
            self.wait_for_name()
            try:
                self.run_pio("run", "-e", environment, "-t", "upload")
                break
            except subprocess.CalledProcessError:
                # Another update must not follow one that got through after all.
                if self.ready()["bootId"] != before["bootId"]:
                    break
                if not remaining:
                    raise CheckError(
                        "upload failed, see the output of espota above. After \"Waiting for "
                        "device\" the device connects back to this PC: the firewall must allow "
                        "incoming connections for Python") from None
                self.out("    failed, trying once more")
        return self.wait_for_new_firmware(before)

    def check_rollback(self):
        before = self.ready()
        self.upload(self.firmware(), "?test=rollback")
        info = self.client.wait_for_restart(
            before, lambda info: info["lastUpdate"] == "rolledBack", RESTART_TIMEOUT_S)
        expect(info["partition"] == before["partition"],
               f"runs from {info['partition']} instead of {before['partition']}")
        return f"broken firmware removed, back in {info['partition']}"

    def wait_for_new_firmware(self, before):
        info = self.client.wait_for_restart(
            before, lambda info: info["lastUpdate"] == "confirmed", RESTART_TIMEOUT_S)
        expect(info["partition"] != before["partition"], "still running from the same app slot")
        expect(info["commit"] == self.expected["commit"], f"device runs {info['commit']}")
        return f"{info['version']} {info['commit']} now in {info['partition']}, confirmed"
