# State

Updated: 24 December 2026. Version: 0.02.000.

A ticked item in the [specification](SPEC-v0.1.md) exists in the code. Only a gate record in [gates/](gates/) means that the owner accepted it.

| Milestone | State |
|---|---|
| M0, toolchain and sound | **Passed** on 23 December 2026 |
| M1, plugin host | Works in the app. Open: MPE mode, a check of every message thread rule, the gate |
| M2, control bus and BCR2000 | Learn, LED rings and reconnection exist, with 47 controls. Open: the control bus, one row for each track, the gate |
| M3, moods and four layers | Five moods, four chords each, nine parts and one clock exist. Open: `moods.json`, hold, tuning, the four cycles, the gate |
| M4, recording and freeze | MIDI recording exists. Open: audio recording, freeze, the gate |
| M5, AI driver | Not started |

These parts exist and came after the first specification. [SOUND-NOTES.md](SOUND-NOTES.md) describes them.

- One processor core for each track.
- A shared clock that also gives the plugins their tempo.
- Nine parts: chord, bass, melody, second melody, single notes, arpeggio, rhythm, one held note, and only the player's keys.
- Two synths on one track with a Blend control.
- Three effect places on the master.
- A view of the cost of each plugin.
- MIDI files of each performance.
