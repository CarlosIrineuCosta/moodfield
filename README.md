# Moodfield

Moodfield is a local Windows instrument for drones and evolving textures. It is built with C++, JUCE 9 and a React screen. It hosts VST3 plugins and uses a Behringer BCR2000 as its control surface.

Status: M0 is complete. The app has four tracks. Each one holds a VST3 instrument, two effects and a reverb, and plays chords, a bass, a sparse melody, a second melody, an arpeggio, a rhythm, single notes or your own keys. All parts follow one harmony and one clock, and the plugins get its tempo. Density and Note length make each part sparse or busy. The master has three effect slots and a level meter. The app shows the presets of Surge XT in banks, saves sessions with all plugin settings, and learns the knobs and buttons of a MIDI controller. Every control shows a lit bar with its live value. The screen has pages for playing, sounds, the controller and the setup, in colour sets that you can change. Each track can hold two synths with one Blend control between them, and the effects after it work on both. The Dev button shows what each plugin costs. The keyboard shows the notes of each track in its own colour. A performance can be saved as a MIDI file.

## Build on Windows

You need Git, Visual Studio 2022 Build Tools with C++ and CMake, a Windows SDK and the WebView2 Runtime.

```powershell
./scripts/setup.ps1
./scripts/build.ps1
```

`setup.ps1` downloads Node and the WebView2 SDK into `.tools/`. It installs nothing in Windows. The app is `build/app/moodfield_artefacts/Release/Moodfield.exe`.

## Add it to the Start menu

After a build, double-click `add-to-start.bat`. It copies the app to `bin/` and adds Moodfield to the Start menu, so Windows Search finds it. You can then pin it. Do it again after an update.

## Test the core on Linux

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Settings

Copy `.env.example` to `.env`. Git ignores `.env`. The app keeps its settings, logs and browser data in `userdata/`, which Git also ignores.

### Colours

`ui/src/schemes.json` has the built-in colour sets. To change them, make a file `userdata/schemes.json`. An entry with a known `id` changes only the colours that it names. A new `id` makes a new set, which starts from Ocean. The app shows a change when you save the file.

```json
[
  { "id": "ocean", "colours": { "fader": "#0a4a73" } },
  { "id": "night", "name": "Night", "colours": { "ground": "#05070a", "accent": "#7fb2ff" } }
]
```

### MIDI files

The app always keeps the notes and the control movements since the last start of the tracks. Save MIDI writes them to `userdata/recordings/`. The app also keeps the last 20 performances of 30 seconds or more in `userdata/recordings/auto/`.

The file has one track and one channel for each track of the app. One step of the app is one beat, and the file contains the tempo. A marker shows each mood change. The controls are: level CC 7, pan CC 10, movement CC 1, brightness CC 74, space CC 91, density CC 20 and note length CC 21. A DAW can use another volume curve for CC 7 than the app.

If the app ends by itself, `userdata/logs/` tells why. A crash leaves a small dump file, and a plugin that ends the app leaves a list of modules. The log also has the memory use of each minute, and one line for each dropout with the time of the slowest plugins.

Each track uses its own processor core. `MOODFIELD_SEVERAL_CORES=0` in `.env` puts all tracks on one core, for a comparison.

Start the app with `--test-mode` to run the full audio path without sound.

## Documents

- [Intent](docs/INTENT.md), [state](docs/STATE.md) and [next steps](docs/NEXT_STEPS.md)
- [Specification](docs/SPEC-v0.1.md)
- [Guide for agents](AGENTS.md)
- [Hardware notes](docs/HARDWARE-NOTES.md)
- [Versions](docs/VERSIONS.md)
- [Third-party software](THIRD_PARTY.md)
- [Plugin candidates](docs/wiki/Plugin-Candidates.md)

Licence: GNU Affero General Public License v3.0 (AGPL-3.0).
