"""Messages between the computer and the BCR2000.

Source: "BCF2000 & BCR2000 MIDI Implementation" 1.2.9 by Mark van den Berg, chapters 6 and 7.
"""
from __future__ import annotations

import time
from dataclasses import dataclass

HEADER = bytes([0xF0, 0x00, 0x20, 0x32])
ANY_DEVICE = 0x7F
BCR2000 = 0x15

REQUEST_IDENTITY = 0x01
SEND_IDENTITY = 0x02
BCL_LINE = 0x20
PRESET_NAME = 0x21
REQUEST_DATA = 0x40
REQUEST_NAMES = 0x42

EVERYTHING = 0x7E  # the global setup and all filled presets
TEMPORARY = 0x7F   # the preset that is in use now, with edits that are not stored

# The only messages that this tool may send. Each one asks for data and changes nothing.
# 0x20 (a line of a preset), 0x22 (select a preset) and 0x34 (firmware) must stay out.
READ_ONLY = frozenset({REQUEST_IDENTITY, REQUEST_DATA, REQUEST_NAMES})

INDEX_LIMIT = 16384


class BcrError(Exception):
    pass


@dataclass(frozen=True)
class Message:
    device: int
    command: int
    data: bytes


def request(command: int, *data: int, device: int = ANY_DEVICE) -> bytes:
    if command not in READ_ONLY:
        raise BcrError(f"Refused: command 0x{command:02X} is not a read request")
    if any(not 0 <= value <= 0x7F for value in (device, *data)):
        raise BcrError("Refused: a value is outside 0 to 127")
    return HEADER + bytes([device, BCR2000, command, *data, 0xF7])


def parse(frame: bytes) -> Message | None:
    """Return a message of a BCR2000, or None for any other message."""
    if len(frame) < 8 or not frame.startswith(HEADER) or frame[-1] != 0xF7 or frame[5] != BCR2000:
        return None
    return Message(frame[4], frame[6], frame[7:-1])


class Reader:
    """Reads from a port. The port needs send(bytes) and receive(seconds) -> bytes or None."""

    def __init__(self, port, timeout: float = 5.0):
        self.port = port
        self.timeout = timeout
        self.device = ANY_DEVICE

    def _ask(self, command: int, *data: int) -> None:
        while self.port.receive(0) is not None:
            pass  # drop old messages
        self.port.send(request(command, *data, device=self.device))

    def _next(self, command: int) -> Message:
        end = time.monotonic() + self.timeout
        while (left := end - time.monotonic()) > 0:
            frame = self.port.receive(left)
            message = parse(frame) if frame else None
            if message and message.command == command and self.device in (ANY_DEVICE, message.device):
                return message
        raise BcrError(f"The BCR2000 sent nothing for {self.timeout:g} seconds")

    def identity(self) -> str:
        self._ask(REQUEST_IDENTITY)
        message = self._next(SEND_IDENTITY)
        self.device = message.device
        return message.data.decode("ascii", "replace").strip()

    def names(self) -> list[str]:
        self._ask(REQUEST_NAMES, EVERYTHING)
        found: dict[int, str] = {}
        while len(found) < 32:
            data = self._next(PRESET_NAME).data
            if len(data) == 26 and data[0] == 0 and data[1] < 32:
                found[data[1]] = data[2:].decode("ascii", "replace").rstrip()
        return [found[index] for index in range(32)]

    def text(self, what: int, progress=None) -> list[str]:
        """Read BCL lines. A missing or repeated line is an error, never a silent gap."""
        self._ask(REQUEST_DATA, what)
        lines: list[str] = []
        while True:
            data = self._next(BCL_LINE).data
            if len(data) < 2:
                raise BcrError("A line has no number")
            index = data[0] << 7 | data[1]
            if index != len(lines) % INDEX_LIMIT:
                raise BcrError(f"Line {len(lines)} is missing: the unit sent number {index}")
            lines.append(data[2:].decode("ascii", "replace"))
            if progress and len(lines) % 500 == 0:
                progress(len(lines))
            if lines[-1].strip() == "$end":
                return lines
