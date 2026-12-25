# Moodfield: guide for agents

Moodfield is a Windows instrument for drones and slow, moving textures. It is a JUCE 9 and C++20 app with a React screen. It hosts VST3 plugins on four tracks, and one harmony and one clock guide them all.

This file is the only source of agent rules. `CLAUDE.md` imports it.

## Read before you work

| Document | When |
|---|---|
| [docs/SPEC-v0.1.md](docs/SPEC-v0.1.md) | Always. It is binding. Section 0 holds the newest decisions |
| [docs/STATE.md](docs/STATE.md) | Always. What is built, and which gates passed |
| [docs/NEXT_STEPS.md](docs/NEXT_STEPS.md) | Always. What comes next, and what waits for the owner |
| [docs/INTENT.md](docs/INTENT.md) | Before you propose a feature. What Moodfield is and is not |
| [docs/SOUND-NOTES.md](docs/SOUND-NOTES.md) | Before a change to notes, harmony, levels or the clock |
| [docs/HARDWARE-NOTES.md](docs/HARDWARE-NOTES.md) | Before a change to MIDI or the BCR2000 |
| [docs/gates/](docs/gates/) | To see what the owner accepted, and what nobody tested |
| [docs/VERSIONS.md](docs/VERSIONS.md) | Before you change a tool or a library |
| [THIRD_PARTY.md](THIRD_PARTY.md) | Before you add code, a font, a plugin or a sound from another person |

## Rules

- The owner decides on sound, visuals, installs and spending. The agent decides on the implementation.
- The specification is binding. Explain a disagreement before you change it.
- Build one milestone at a time. Start the next one only after the owner passes the gate.
- Work natively on Windows. Never use WSL.
- Keep all output in the project folder: `build/`, `.tools/`, `.cache/`, `userdata/`. Do not write to user folders.
- Ask before you install software, change a driver or spend money.
- Tell the owner to turn the volume down before any sound test. Use `--test-mode` for unattended tests.
- Agents may write presets to the BCR2000. The owner allowed this on 25 December 2026. Use only the separate tool `bcrtool`, which keeps one local copy and reads each preset back. Never start a full read of the unit without the owner's yes, because it takes about 5 minutes. Presets 1 to 9 are for music, and 10 to 32 are for Lightroom. Ask before you replace preset 1. Several sessions share the unit, so check that nobody uses it, and tell the owner before a transfer. The app itself never writes presets.
- Commit small, working steps. Push to main when the tests pass. Never force-push.
- The repository is public. Never commit host names, local paths, keys, plugins or recordings. The hook runs `scripts/check-private.sh`. Do not skip it.
- Write simple technical English. Use short sentences. No emojis, em-dashes or semicolons in prose.

## Code from other people

- Read the licence before you copy anything. Moodfield is AGPL-3.0, so the licence must be compatible with it.
- A public repository without a licence is not open source. Do not copy, translate or closely rewrite its code, artwork or documents. Ask the author first, and keep the written answer.
- Ideas are free. Record the source of an idea in `docs/SOUND-NOTES.md`.
- The player can load any VST3 plugin. To ship a plugin with Moodfield, we need written permission or a licence that allows it.

## Map of the code

```text
core/      Harmony, parts, clock, MIDI map, tone and safety. C++20 without JUCE. Tests also run on Linux
app/       Audio device, tracks, plugin host, sessions, controller, bridge to the screen
scanner/   Separate process that reads one plugin file. A crash stops only this process
ui/        React screen. The app contains the built files
tools/     Small programs for measurements. The app does not use them
scripts/   Setup, build, tests, privacy check
```

| To change | Start at |
|---|---|
| Moods and chords | `core/src/ChordWalk.cpp` |
| A part, such as bass or arpeggio | `core/src/`, then `Track::playParts` and the table in `app/src/Track.cpp` |
| Plugin loading, blend and effects | `app/src/PluginRack.cpp` |
| The audio callback | `app/src/AudioEngine.cpp` |
| Knobs and LED rings | `core/src/ControlMap.cpp`, `app/src/ControlSurface.cpp` |
| Saved sessions | `app/src/SessionStore.cpp` |
| Commands from the screen | `app/src/MainView.cpp`, `ui/src/bridge.ts` |
| Colours | `ui/src/schemes.json` |

Put code that needs no JUCE into `core/`, with a test.

## Threads

- **Audio thread and track workers.** Never allocate, free, lock, log or access a file here. One worker runs each track.
- **Message thread.** It loads, removes and prepares plugins, and it saves sessions. Every public method of `AudioEngine` and `PluginRack` belongs here, except the methods that say "Audio thread".
- **Between them.** Use atomic values for controls. Use a queue without locks for events, as `Take` does.
- **Plugin changes.** Fade the track out first. `PluginRack` then clears the `live` pointer and waits for the audio thread to end its pass.
- **The screen** never touches the audio. The sound must continue when the screen reloads.

## Sessions and controls stay readable

- An old session must open in a new version. Add new values with a safe default.
- Do not change the order of `PluginRack::Slot`, `Track::Notes` or the list in `ControlSurface`. Add new entries at the end.
- Do not rename a control ID. The links of the player's controller use it.

## Build and test

```powershell
./scripts/setup.ps1              # once, or after a version change
./scripts/build.ps1              # screen, app and core tests
./scripts/build.ps1 -CoreOnly    # core tests only
```

```sh
node scripts/app-test.mjs "<part of the output name>"   # the real app, silent and without a window
bash scripts/check-private.sh --all
bash scripts/test-check-private.sh
```

`app-test.mjs` needs Node, which is in `.tools/node`, and a finished build. It needs Surge XT for the parts that load plugins.

## Before you say "done"

| You changed | Do this |
|---|---|
| `core/` | Add or update a test. Run the core tests |
| `app/` | Build, then run `app-test.mjs`. Report the dropouts and the audio load |
| `ui/` | Do the same, take a screenshot and look at it |
| Sound | Give measurements. The owner judges the sound |
| Sessions | Open a session from the version before |
| Documents only | Run the privacy check |

- Say what you tested and what you did not test.
- Update `docs/STATE.md` and `docs/NEXT_STEPS.md` in the same commit when the state changes. Update the specification when a decision changes.
- Versions go up as 0.0n.000 for a step and 0.0n.00n inside it, with a Git tag such as `v0.02.000`. The number is in `CMakeLists.txt`.
