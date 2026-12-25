from __future__ import annotations

import argparse
import hashlib
import json
import sys
from datetime import datetime
from pathlib import Path

from . import bcl
from .protocol import EVERYTHING, TEMPORARY, BcrError, Reader

BACKUPS = Path(__file__).resolve().parents[3] / "userdata" / "bcr2000"


def write(path: Path, lines: list[str]) -> str:
    data = ("\n".join(lines) + "\n").encode("ascii", "replace")
    with open(path, "xb") as file:  # never replace a backup
        file.write(data)
    return hashlib.sha256(data).hexdigest()


def backup(reader: Reader, root: Path) -> Path:
    say = lambda text: print(text, flush=True)
    identity = reader.identity()
    say(f"Found {identity}")
    names = reader.names()
    say("Reading everything, first time")
    first = reader.text(EVERYTHING, lambda count: say(f"  {count} lines"))
    say("Reading everything, second time")
    if reader.text(EVERYTHING) != first:
        raise BcrError("The two reads are different, so there is no backup. Do not touch the unit, and try again")
    current = reader.text(TEMPORARY)

    stored = [preset.number for preset in bcl.presets(first) if preset.number]
    final = root / datetime.now().strftime("%Y-%m-%d-%H%M%S")
    folder = root / (final.name + ".part")
    folder.mkdir(parents=True)
    manifest = {
        "identity": identity,
        "names": names,
        "filled": stored,
        "lines": len(first),
        "sha256": {"all.bcl": write(folder / "all.bcl", first),
                   "in-use.bcl": write(folder / "in-use.bcl", current)},
    }
    (folder / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    folder.rename(final)
    say(f"{len(stored)} filled presets, {len(first)} lines, two equal reads")
    say(f"Saved in {final}")
    return final


def load(path: Path | None, name: str) -> list[str]:
    if path is None:
        folders = sorted(p for p in BACKUPS.glob("*") if p.is_dir() and p.suffix != ".part")
        if not folders:
            raise BcrError("There is no backup yet. Run: backup")
        path = folders[-1]
    if path.is_dir():
        path = path / name
    return path.read_text(encoding="ascii").splitlines()


def describe(preset: bcl.Preset) -> str:
    return f"{'In use' if preset.number is None else f'Preset {preset.number}'}: {preset.name or '(no name)'}"


def main() -> int:
    parser = argparse.ArgumentParser(prog="bcrtool", description=sys.modules["bcrtool"].__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    actions.add_parser("ports", help="list the MIDI ports")
    actions.add_parser("backup", help="read all presets twice and save them")
    for name, text in (("list", "list the presets"), ("show", "show the controls of a preset"),
                       ("duplicates", "find controls that send the same message")):
        action = actions.add_parser(name, help=text)
        action.add_argument("--file", type=Path, help="a backup folder or a BCL file. Default: the newest backup")
        action.add_argument("--in-use", action="store_true", help="the preset that was in use during the backup")
        if name != "list":
            action.add_argument("--preset", type=int, choices=range(1, 33), metavar="1-32")
    options = parser.parse_args()

    try:
        if options.action in ("ports", "backup"):
            from .winmidi import WindowsPort, ports
            if options.action == "ports":
                for kind, names in zip(("Input", "Output"), ports()):
                    for name in names:
                        print(f"{kind}: {name}")
            else:
                with WindowsPort() as port:
                    backup(Reader(port), BACKUPS)
            return 0

        chosen = bcl.presets(load(options.file, "in-use.bcl" if options.in_use else "all.bcl"))
        if options.action != "list" and options.preset:
            chosen = [preset for preset in chosen if preset.number == options.preset]
            if not chosen:
                raise BcrError(f"Preset {options.preset} is not in this file")
        for preset in chosen:
            print(describe(preset))
            if options.action == "show":
                for control in preset.controls:
                    if control.message:
                        off = "" if preset.works(control) else "  (group is off)"
                        print(f"  {control.kind} {control.number:2}  {control.place:32} {' '.join(control.message)}{off}")
            elif options.action == "duplicates":
                for message, controls in preset.duplicates().items():
                    print(f"  {' '.join(message)}: " + ", ".join(f"{c.place} ({c.kind} {c.number})" for c in controls))
        return 0
    except (BcrError, OSError, UnicodeError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
