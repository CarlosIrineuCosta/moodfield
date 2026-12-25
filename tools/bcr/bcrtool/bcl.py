"""Find presets, controls and duplicate messages in BCL text."""
from __future__ import annotations

from collections import defaultdict
from dataclasses import dataclass, field


@dataclass
class Control:
    kind: str    # "encoder" or "button"
    number: int
    lines: list[str] = field(default_factory=list)

    @property
    def place(self) -> str:
        """Where the control is on the panel."""
        n = self.number
        if n <= 32:
            group, position = divmod(n - 1, 8)
            return f"top knob {position + 1}{' push' if self.kind == 'button' else ''}, group {group + 1}"
        if self.kind == "encoder":
            row, position = divmod(n - 33, 8)
            return f"lower knob row {row + 1}, knob {position + 1}"
        if n <= 48:
            row, position = divmod(n - 33, 8)
            return f"button row {row + 1}, button {position + 1}"
        if n <= 52:
            return f"corner button {n - 48}"
        if n <= 56:
            return f"function key {n - 52}"
        if n <= 60:
            return f"group key {n - 56}"
        return f"foot switch {n - 60}" if n <= 62 else f"preset key {n - 62}"

    @property
    def message(self) -> tuple[str, ...] | None:
        """The type, channel and number that the control sends, or None."""
        for line in self.lines:
            words = line.split()
            if words[0] == ".easypar" and len(words) >= 4:
                # A program change and pitch bend have no number after the channel.
                size = 2 if words[1] in ("PC", "PB") else 3
                return tuple(words[1:2 + size - 1])
        custom = [line.split(None, 1)[1] for line in self.lines if line.startswith(".tx ")]
        return ("custom", " | ".join(custom)) if custom else None


@dataclass
class Preset:
    number: int | None  # 1 to 32, or None for the preset in use
    name: str = ""
    groups: int = 4
    controls: list[Control] = field(default_factory=list)

    def works(self, control: Control) -> bool:
        """A top knob of a group that is switched off sends nothing."""
        return control.number > 32 or (control.number - 1) // 8 < self.groups

    def duplicates(self) -> dict[tuple[str, ...], list[Control]]:
        found = defaultdict(list)
        for control in self.controls:
            if control.message and self.works(control):
                found[control.message].append(control)
        return {message: controls for message, controls in found.items() if len(controls) > 1}


def presets(lines: list[str]) -> list[Preset]:
    result: list[Preset] = []
    current = Preset(None)
    control = None
    open_preset = False
    for raw in lines:
        line = raw.strip()
        word = line.split(None, 1)[0] if line else ""
        if word == "$preset":
            current, control, open_preset = Preset(None), None, True
        elif word in ("$encoder", "$button"):
            control = Control(word[1:], int(line.split()[1]))
            current.controls.append(control)
        elif word == "$store":
            current.number = int(line.split()[1])
            result.append(current)
            current, control, open_preset = Preset(None), None, False
        elif word == "$end":
            if open_preset:
                result.append(current)
            open_preset = False
        elif word.startswith("$"):
            control = None
        elif control is not None and word:
            control.lines.append(line)
        elif word == ".name":
            current.name = line[5:].strip().strip("'").rstrip()
        elif word == ".egroups":
            current.groups = int(line.split()[1])
    return result
