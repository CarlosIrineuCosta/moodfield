"""MIDI ports on Windows, with the system library only. Other systems need their own port class."""
from __future__ import annotations

import ctypes as c
import sys
import time
from ctypes import wintypes as w

from .protocol import BcrError

DONE = 1
COUNT, SIZE = 256, 1024


class InCaps(c.Structure):
    _fields_ = [("maker", w.WORD), ("product", w.WORD), ("version", w.UINT),
                ("name", w.WCHAR * 32), ("support", w.DWORD)]


class OutCaps(c.Structure):
    _fields_ = [("maker", w.WORD), ("product", w.WORD), ("version", w.UINT), ("name", w.WCHAR * 32),
                ("technology", w.WORD), ("voices", w.WORD), ("notes", w.WORD), ("channels", w.WORD),
                ("support", w.DWORD)]


class Header(c.Structure):
    _fields_ = [("data", c.c_void_p), ("size", w.DWORD), ("used", w.DWORD), ("user", c.c_size_t),
                ("flags", w.DWORD), ("next", c.c_void_p), ("reserved", c.c_size_t),
                ("offset", w.DWORD), ("reserved2", c.c_size_t * 8)]


def _library():
    if sys.platform != "win32":
        raise BcrError("Only Windows has a MIDI port in this version")
    library = c.WinDLL("winmm")
    for name in ("midiInPrepareHeader", "midiInUnprepareHeader", "midiInAddBuffer",
                 "midiOutPrepareHeader", "midiOutUnprepareHeader", "midiOutLongMsg"):
        getattr(library, name).argtypes = [c.c_void_p, c.POINTER(Header), w.UINT]
    for name in ("midiInStart", "midiInStop", "midiInReset", "midiInClose", "midiOutClose"):
        getattr(library, name).argtypes = [c.c_void_p]
    for name in ("midiInOpen", "midiOutOpen"):
        getattr(library, name).argtypes = [c.POINTER(c.c_void_p), w.UINT, c.c_size_t, c.c_size_t, w.DWORD]
    return library


def ports() -> tuple[list[str], list[str]]:
    library = _library()

    def names(count, read, kind):
        result = []
        for index in range(count()):
            caps = kind()
            read(c.c_size_t(index), c.byref(caps), c.sizeof(caps))
            result.append(caps.name)
        return result

    return (names(library.midiInGetNumDevs, library.midiInGetDevCapsW, InCaps),
            names(library.midiOutGetNumDevs, library.midiOutGetDevCapsW, OutCaps))


def _only(names: list[str], wanted: str, kind: str) -> int:
    found = [index for index, name in enumerate(names) if wanted.lower() in name.lower()]
    if len(found) != 1:
        raise BcrError(f"{len(found)} MIDI {kind} ports match '{wanted}'. Ports: {', '.join(names) or 'none'}")
    return found[0]


class WindowsPort:
    def __init__(self, wanted: str = "BCR2000"):
        inputs, outputs = ports()
        input_index, output_index = _only(inputs, wanted, "input"), _only(outputs, wanted, "output")
        self.library = _library()
        self.input, self.output = c.c_void_p(), c.c_void_p()
        self.next, self.partial, self.ready = 0, bytearray(), []
        self.headers: list[Header] = []
        self.memory = []
        self._check(self.library.midiInOpen(c.byref(self.input), input_index, 0, 0, 0), "open the input")
        try:
            self._check(self.library.midiOutOpen(c.byref(self.output), output_index, 0, 0, 0), "open the output")
            for _ in range(COUNT):
                block = c.create_string_buffer(SIZE)
                header = Header(data=c.addressof(block), size=SIZE)
                self.memory.append(block)
                self.headers.append(header)
                self._check(self.library.midiInPrepareHeader(self.input, c.byref(header), c.sizeof(header)), "prepare")
                self._check(self.library.midiInAddBuffer(self.input, c.byref(header), c.sizeof(header)), "add a buffer")
            self._check(self.library.midiInStart(self.input), "start the input")
        except BcrError:
            self.close()
            raise

    @staticmethod
    def _check(code: int, action: str) -> None:
        if code:
            raise BcrError(f"Windows could not {action} (MIDI error {code})")

    def send(self, frame: bytes) -> None:
        block = c.create_string_buffer(frame, len(frame))
        header = Header(data=c.addressof(block), size=len(frame), used=len(frame))
        size = c.sizeof(header)
        self._check(self.library.midiOutPrepareHeader(self.output, c.byref(header), size), "prepare a message")
        try:
            self._check(self.library.midiOutLongMsg(self.output, c.byref(header), size), "send a message")
            end = time.monotonic() + 2
            while not header.flags & DONE:
                if time.monotonic() > end:
                    raise BcrError("Windows did not finish sending")
                time.sleep(0.001)
        finally:
            self.library.midiOutUnprepareHeader(self.output, c.byref(header), size)

    def _collect(self) -> None:
        # Windows fills the buffers in the order in which it got them.
        while (header := self.headers[self.next]).flags & DONE:
            for byte in c.string_at(header.data, header.used):
                if byte == 0xF0:
                    self.partial = bytearray([byte])
                elif self.partial:
                    self.partial.append(byte)
                    if byte == 0xF7:
                        self.ready.append(bytes(self.partial))
                        self.partial = bytearray()
            header.flags &= ~DONE
            header.used = 0
            self._check(self.library.midiInAddBuffer(self.input, c.byref(header), c.sizeof(header)), "add a buffer")
            self.next = (self.next + 1) % COUNT

    def receive(self, seconds: float) -> bytes | None:
        end = time.monotonic() + seconds
        while True:
            if not self.ready:
                self._collect()
            if self.ready:
                return self.ready.pop(0)
            if time.monotonic() >= end:
                return None
            time.sleep(0.001)

    def close(self) -> None:
        if self.input:
            self.library.midiInStop(self.input)
            self.library.midiInReset(self.input)
            for header in self.headers:
                self.library.midiInUnprepareHeader(self.input, c.byref(header), c.sizeof(header))
            self.library.midiInClose(self.input)
            self.input = c.c_void_p()
        if self.output:
            self.library.midiOutClose(self.output)
            self.output = c.c_void_p()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()
