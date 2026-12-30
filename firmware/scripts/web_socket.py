"""A small WebSocket client (RFC 6455) for text messages. Standard library only."""

import base64
import json
import os
import socket
import struct
import time

TEXT, CLOSE, PING, PONG = 0x1, 0x8, 0x9, 0xA


class WebSocket:
    def __init__(self, host, path, port=80, timeout=5):
        self.connection = socket.create_connection((host, port), timeout=timeout)
        self.pending = b""
        key = base64.b64encode(os.urandom(16)).decode()
        self.connection.sendall((
            f"GET {path} HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\n"
            f"Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
            f"Sec-WebSocket-Key: {key}\r\n\r\n").encode())
        while b"\r\n\r\n" not in self.pending:
            self._receive()
        head, self.pending = self.pending.split(b"\r\n\r\n", 1)
        status = head.split(b"\r\n")[0].decode("latin-1")
        if " 101 " not in status + " ":
            self.connection.close()
            raise OSError(f"{path}: {status}")

    def _receive(self):
        part = self.connection.recv(4096)
        if not part:
            raise ConnectionError("the device closed the connection")
        self.pending += part

    def _send_frame(self, opcode, data):
        mask = os.urandom(4)
        length = (bytes([0x80 | len(data)]) if len(data) < 126
                  else bytes([0x80 | 126]) + struct.pack(">H", len(data)))
        masked = bytes(byte ^ mask[i % 4] for i, byte in enumerate(data))
        self.connection.sendall(bytes([0x80 | opcode]) + length + mask + masked)

    def _take_frame(self):
        """(opcode, data) of a complete frame, None if some of it is missing."""
        data = self.pending
        if len(data) < 2:
            return None
        length, start = data[1] & 0x7F, 2
        if length == 126:
            if len(data) < 4:
                return None
            length, start = struct.unpack(">H", data[2:4])[0], 4
        elif length == 127:
            raise OSError("message too long")
        if len(data) < start + length:
            return None
        self.pending = data[start + length:]
        return data[0] & 0x0F, data[start:start + length]

    def send(self, message):
        self._send_frame(TEXT, json.dumps(message).encode())

    def wait_for(self, wanted, timeout=5):
        """The next message for which wanted(message) holds; the others are dropped."""
        deadline = time.monotonic() + timeout
        while True:
            while (frame := self._take_frame()) is None:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError(f"no answer within {timeout} s")
                self.connection.settimeout(remaining)
                self._receive()
            opcode, data = frame
            if opcode == PING:
                self._send_frame(PONG, data)
            elif opcode == CLOSE:
                raise ConnectionError("the device closed the connection")
            elif opcode == TEXT:
                message = json.loads(data)
                if wanted(message):
                    return message

    def close(self):
        """Without a word, like a tablet whose browser is ended."""
        self.connection.close()
