# Moodfield

Moodfield is a local Windows instrument for drones and evolving textures. It is built with C++, JUCE 9 and a React screen. It will host VST3 plugins and use a Behringer BCR2000 as its control surface.

Status: M0 is complete. The app has four tracks. Each one holds a VST3 instrument, two effects and a reverb, and plays chords, a bass, a sparse melody, single notes or your own keys. Density and Note length make each part sparse or busy. The master has three effect slots and a level meter. The app shows the presets of Surge XT in banks, saves sessions with all plugin settings, and learns the knobs and buttons of a MIDI controller. Every control shows a lit bar with its live value. The screen has pages for playing, sounds, the controller and the setup, in three colour sets.

## Build on Windows

You need Git, Visual Studio 2022 Build Tools with C++ and CMake, a Windows SDK and the WebView2 Runtime.

```powershell
./scripts/setup.ps1
./scripts/build.ps1
```

`setup.ps1` downloads Node and the WebView2 SDK into `.tools/`. It installs nothing in Windows. The app is `build/app/moodfield_artefacts/Release/Moodfield.exe`.

## Test the core on Linux

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Settings

Copy `.env.example` to `.env`. Git ignores `.env`. The app keeps its settings, logs and browser data in `userdata/`, which Git also ignores.

If the app ends by itself, `userdata/logs/` tells why. A crash leaves a small dump file, and a plugin that ends the app leaves a list of modules. The log also has the memory use of each minute.

Start the app with `--test-mode` to run the full audio path without sound.

## Documents

- [Specification](docs/SPEC-v0.1.md)
- [Hardware notes](docs/HARDWARE-NOTES.md)
- [Versions](docs/VERSIONS.md)
- [Third-party software](THIRD_PARTY.md)
- [Plugin candidates](docs/wiki/Plugin-Candidates.md)

Licence: GNU Affero General Public License v3.0 (AGPL-3.0).
