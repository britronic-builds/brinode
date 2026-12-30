"""Talks to the device over the network. Standard library only."""

import hashlib
import http.client
import json
import os
import re
import socket
import threading
import time
import urllib.error
import urllib.request

USER = "admin"  # kUpdateUser in lib/core/src/core/network.h
TELNET_PORT = 23
READ_TRIES = 3  # reading may be repeated; single requests get lost on a weak signal
# The device gives up after 300 s (kUploadMaxMs in updater.cpp); wait for its answer.
UPLOAD_TIMEOUT_S = 330

# The device is in the local network: never ask a proxy.
_opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def _md5(text):
    return hashlib.md5(text.encode()).hexdigest()


def digest_header(challenge, method, uri, password):
    """Authorization header for a WWW-Authenticate challenge (RFC 2617, qop=auth)."""
    fields = dict(re.findall(r'(\w+)="([^"]*)"', challenge))
    cnonce = os.urandom(8).hex()
    ha1 = _md5(f"{USER}:{fields['realm']}:{password}")
    ha2 = _md5(f"{method}:{uri}")
    response = _md5(f"{ha1}:{fields['nonce']}:00000001:{cnonce}:auth:{ha2}")
    header = (
        f'Digest username="{USER}", realm="{fields["realm"]}", nonce="{fields["nonce"]}", '
        f'uri="{uri}", qop=auth, nc=00000001, cnonce="{cnonce}", response="{response}"'
    )
    if "opaque" in fields:
        header += f', opaque="{fields["opaque"]}"'
    return header


class DeviceClient:
    def __init__(self, host, http_port=80, telnet_port=TELNET_PORT):
        self.host = host
        self.http_port = http_port
        self.base = f"http://{host}" + (f":{http_port}" if http_port != 80 else "")
        self.telnet_port = telnet_port

    def request(self, path, data=None, headers=None, timeout=10):
        """Returns (status, headers, body); raises OSError if there is no answer."""
        request = urllib.request.Request(self.base + path, data=data, headers=headers or {})
        try:
            with _opener.open(request, timeout=timeout) as answer:
                return answer.status, answer.headers, answer.read().decode("utf-8", "replace")
        except urllib.error.HTTPError as error:
            with error:
                return error.code, error.headers, error.read().decode("utf-8", "replace")

    def get(self, path, timeout=10):
        """Like request(), but tries again after a lost connection."""
        for remaining in reversed(range(READ_TRIES)):
            try:
                return self.request(path, timeout=timeout)
            except (OSError, http.client.HTTPException):
                if not remaining:
                    raise
                time.sleep(1)

    def info(self):
        status, _, body = self.get("/api/info", timeout=5)
        if status != 200:
            raise OSError(f"/api/info: status {status}")
        return json.loads(body)

    def upload(self, image, password, query="", progress=lambda percent, rate: None,
               stop_after=None):
        """Sends an image to /update like the web page does. Returns (status, body).
        Calls `progress` with percent and kB/s for every 10 % that have been sent.
        `stop_after`: hangs up after that many bytes and returns None."""
        status, headers, _ = self.get("/update")
        if status != 401:
            raise OSError(f"/update without password: status {status}")
        uri = "/update" + query
        boundary = os.urandom(12).hex()
        data = (
            f"--{boundary}\r\nContent-Disposition: form-data; "
            'name="image"; filename="image.bin"\r\n'
            "Content-Type: application/octet-stream\r\n\r\n"
        ).encode() + image + f"\r\n--{boundary}--\r\n".encode()
        start = time.monotonic()
        with socket.create_connection((self.host, self.http_port), timeout=15) as connection:
            # A small buffer: otherwise the system takes the whole image at once, reports
            # nothing about the progress and keeps sending after we have given up.
            connection.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 16384)
            connection.settimeout(60)
            connection.sendall((
                f"POST {uri} HTTP/1.1\r\nHost: {self.host}\r\nConnection: close\r\n"
                f"Content-Type: multipart/form-data; boundary={boundary}\r\n"
                f"Authorization: "
                f"{digest_header(headers['WWW-Authenticate'], 'POST', uri, password)}\r\n"
                f"Content-Length: {len(data)}\r\n\r\n").encode())
            reported = 0
            for offset in range(0, len(data), 4096):
                if stop_after is not None and offset >= stop_after:
                    return None
                connection.sendall(data[offset:offset + 4096])
                elapsed = time.monotonic() - start
                if elapsed > UPLOAD_TIMEOUT_S:
                    raise TimeoutError(f"only {offset // 1024} kB sent in {elapsed:.0f} s")
                percent = min(offset + 4096, len(data)) * 100 // len(data)
                if percent >= reported + 10:
                    reported = percent // 10 * 10
                    progress(percent, (offset + 4096) / 1024 / max(elapsed, 0.001))
            answer = http.client.HTTPResponse(connection)
            answer.begin()
            return answer.status, answer.read().decode("utf-8", "replace")

    def read_telnet(self, seconds=3):
        """Text received on the log port within the given time."""
        received = b""
        deadline = time.monotonic() + seconds
        with socket.create_connection((self.host, self.telnet_port), timeout=5) as connection:
            connection.settimeout(0.5)
            while time.monotonic() < deadline:
                try:
                    part = connection.recv(4096)
                except TimeoutError:
                    if received:
                        break
                    continue
                if not part:
                    break
                received += part
        return received.decode("utf-8", "replace")

    def wait_for_restart(self, before, done, timeout):
        """Polls until the device has restarted since the info `before` and `done(info)` holds.
        Returns the new info."""
        deadline = time.monotonic() + timeout
        last = None
        while time.monotonic() < deadline:
            try:
                last = self.info()
                if last["bootId"] != before["bootId"] and done(last):
                    return last
            except (OSError, ValueError, http.client.HTTPException):
                pass  # restarting
            time.sleep(1)
        state = {key: last[key] for key in ("uptimeMs", "partition", "lastUpdate")} if last else None
        raise TimeoutError(f"not reached within {timeout} s, last state {state}")


class LogRecorder:
    """Records the device log over Telnet in the background, also across restarts."""

    def __init__(self, host, port=TELNET_PORT, out=lambda line: None):
        self.address = (host, port)
        self.out = out
        self.lines = []
        self._seen = set()  # after connecting, the device repeats its stored lines
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, daemon=True)

    def start(self):
        self._thread.start()

    def stop(self):
        self._stop.set()
        self._thread.join(timeout=5)

    def _run(self):
        while not self._stop.is_set():
            try:
                with socket.create_connection(self.address, timeout=5) as connection:
                    connection.settimeout(1)
                    self._read(connection)
            except OSError:
                pass
            self._stop.wait(2)

    def _read(self, connection):
        pending = b""
        while not self._stop.is_set():
            try:
                part = connection.recv(4096)
            except TimeoutError:
                continue
            if not part:
                return
            *complete, pending = (pending + part).split(b"\n")
            for raw in complete:
                line = raw.decode("utf-8", "replace").rstrip()
                if line and line not in self._seen:
                    self._seen.add(line)
                    self.lines.append(line)
                    self.out(line)
