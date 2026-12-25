import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from bcrtool import bcl
from bcrtool.__main__ import backup
from bcrtool.protocol import HEADER, READ_ONLY, BcrError, Reader, request

PRESET = """$rev R1
$preset
  .name 'Test                    '
  .egroups 2
$encoder 1
  .easypar CC 2 1 0 127 absolute
$encoder 9
  .easypar CC 2 1 0 127 absolute
$encoder 17
  .easypar CC 2 1 0 127 absolute
$button 33
  .easypar CC 1 65 127 0 toggleoff
$encoder 33
  .tx $F0 $7D val $F7
$store 4
$end""".splitlines()


def frame(command, data):
    return HEADER + bytes([0, 0x15, command]) + data + b"\xF7"


class FakeUnit:
    """Answers as the document says. `change` can damage the lines of one read."""

    def __init__(self, lines, change=None):
        self.lines, self.change, self.sent, self.queue, self.reads = lines, change, [], [], 0

    def send(self, message):
        self.sent.append(message)
        command, data = message[6], message[7:-1]
        if command == 0x01:
            self.queue.append(frame(0x02, b"BCR2000 1.10"))
        elif command == 0x42:
            self.queue += [frame(0x21, bytes([0, n]) + f"Name {n + 1}".ljust(24).encode()) for n in range(32)]
        elif command == 0x40:
            replies = [frame(0x20, bytes([n % 16384 >> 7, n % 16384 & 0x7F]) + line.encode())
                       for n, line in enumerate(self.lines)]
            if data == b"\x7E":
                self.reads += 1
                if self.change:
                    replies = self.change(self.reads, replies)
            self.queue += replies

    def receive(self, seconds):
        return self.queue.pop(0) if self.queue else None


class Tests(unittest.TestCase):
    def read(self, unit):
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()):
            path = backup(Reader(unit, timeout=0.02), Path(folder))
            return (path / "all.bcl").read_text().splitlines(), sorted(p.name for p in Path(folder).iterdir())

    def test_sends_only_read_requests(self):
        unit = FakeUnit(PRESET)
        self.read(unit)
        self.assertEqual({message[6] for message in unit.sent}, {0x01, 0x40, 0x42})
        for command in set(range(128)) - READ_ONLY:
            with self.assertRaises(BcrError):
                request(command)

    def test_backup_is_exact(self):
        self.assertEqual(self.read(FakeUnit(PRESET))[0], PRESET)

    def test_numbers_start_again_after_16384_lines(self):
        long = PRESET[:-1] + ["  .default 0"] * 17000 + ["$end"]
        self.assertEqual(self.read(FakeUnit(long))[0], long)

    def test_a_bad_read_leaves_no_backup(self):
        cases = {
            "missing line": lambda n, r: r[:3] + r[4:],
            "no end": lambda n, r: r[:-1],
            "second read differs": lambda n, r: r if n == 1 else [r[0]] + [r[1][:9] + b"x" + r[1][10:]] + r[2:],
        }
        for name, change in cases.items():
            with self.subTest(name), tempfile.TemporaryDirectory() as folder, \
                    contextlib.redirect_stdout(io.StringIO()):
                with self.assertRaises(BcrError):
                    backup(Reader(FakeUnit(PRESET, change), timeout=0.02), Path(folder))
                self.assertEqual(list(Path(folder).iterdir()), [])

    def test_finds_duplicates_only_on_working_controls(self):
        preset, = bcl.presets(PRESET)
        self.assertEqual((preset.number, preset.name, preset.groups), (4, "Test", 2))
        found = preset.duplicates()
        self.assertEqual(list(found), [("CC", "2", "1")])
        self.assertEqual([control.number for control in found["CC", "2", "1"]], [1, 9])

    def test_panel_places(self):
        self.assertEqual(bcl.Control("encoder", 9).place, "top knob 1, group 2")
        self.assertEqual(bcl.Control("encoder", 56).place, "lower knob row 3, knob 8")
        self.assertEqual(bcl.Control("button", 41).place, "button row 2, button 1")


if __name__ == "__main__":
    unittest.main()
