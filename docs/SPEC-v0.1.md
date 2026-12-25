# Moodfield v0.1: build specification

For: Claude Code. This is a binding spec, not a discussion.

`moodfield` is a working name. Date: 22 December 2026.

Changed on 24 December 2026: section 0 gives the present state and the new decisions of the owner.

Changed on 23 December 2026 with the owner's approval: JUCE 9 replaces JUCE 8, WASAPI joins ASIO for development, and app data stays in `userdata/`.

## 0. State on 24 December 2026

Version 0.02.000. This section is the short answer to "where are we?". Sections 1 to 6 are the full specification. A ticked item in section 2 exists in the code. Only a gate record in `docs/gates/` means that the owner accepted it.

| Milestone | State |
|---|---|
| M0, toolchain and sound | **Passed** on 23 December 2026 |
| M1, plugin host | Works in the app. Open: MPE mode, a check of every message thread rule, the gate |
| M2, control bus and BCR2000 | Learn, LED rings and reconnection exist, with 47 controls. Open: the control bus, one row for each track, the gate |
| M3, moods and four layers | Five moods, four chords each, nine parts and one clock exist. Open: `moods.json`, hold, tuning, the four cycles, the gate |
| M4, recording and freeze | MIDI recording exists. Open: audio recording, freeze, the gate |
| M5, AI driver | Not started |

These parts exist and came after the first specification. `docs/SOUND-NOTES.md` describes them.

- One processor core for each track.
- A shared clock that also gives the plugins their tempo.
- Nine parts: chord, bass, melody, second melody, single notes, arpeggio, rhythm, one held note, and only the player's keys.
- Two synths on one track with a Blend control.
- Three effect places on the master.
- A view of the cost of each plugin.
- MIDI files of each performance.

### Decisions of the owner, 24 December 2026

1. Moodfield must work without Waves plugins, because other users do not have that licence. Waves plugins can still load.
2. We do not develop an equaliser or a compressor. The player loads a plugin for that.
3. We do not build again what another project already does well. We load it, or we work with its author.
4. A new work thread starts for effects: chorus, flanger, phaser and delay, with unusual features.
5. A sample player with four sounds and a point that moves between them is interesting. It can serve the vector square in step 8 of the order of work.

### Effects thread

Status: idea. It needs a short specification of its own before any code. The owner must answer these questions first:

1. What is unusual about each effect? One sentence for each effect is enough to start.
2. Is each effect a VST3 plugin that works in every host, or a part of Moodfield? A plugin is the better start, because Moodfield can load it like any other effect and other people can use it.
3. Do we work with the author of an existing plugin family, or alone? This decides the shared code, the look and the licence.

Rules for this thread:

- It lives in its own repository, so that its licence and releases stay separate.
- Each effect must be safe with long, loud and sustained input. Its feedback must have a limit.
- Each effect must accept slow movement of every control without clicks.
- Each effect must work at Moodfield tempo changes, which can halve or double.

### Four-way sample player

Status: idea. A drone needs these features: loops with a crossfade at the join, long files, the pitch of the played note, a slow attack and release, and a point that a host can move.

### Conflicts in this specification

The owner must decide these. Until then, the present behaviour of the app stays.

| Conflict | Recommendation |
|---|---|
| M3 and M4 still ask for the shared send and its return. The owner removed the shared reverb on 23 December | Record five files, tracks 1 to 4 and the master, and change gate M4 |
| Gate M4 compares the tracks with the master. The master now has effects, so the sum can never match | Make the comparison with the master effects empty |
| M2 describes 13 encoders. The app has 47 controls | Replace the table with one row of eight knobs for each track |
| The rule "one milestone at a time" and the order of work do not agree. Parts of M1 to M4 exist, and only M0 passed its gate | Close M1 first, then M2, before new features in the app |
| MPE is a part of gate M1, but nothing in the present music needs it | Move MPE and tuning to a later version |

## 1. Context and decision

Moodfield is a local Windows instrument for drones, slow loops and morphing textures. The player chooses a mood, not notes. Four layers sound continuously and move between moods at their own speeds. The player controls it with a Behringer BCR2000, the screen or an optional AI driver.

Decisions:

1. The app is a native C++ program built on JUCE 9. JUCE handles audio, MIDI and VST3 hosting.
2. The screen is a React and Vite app inside the JUCE WebView (WebView2 on Windows).
3. The app hosts 64-bit VST3 plugins only. VST2, 32-bit plugins and MIDI output are outside v0.1.
4. VCV Rack is not a dependency. Cardinal or Rack Pro can load as an ordinary VST3 plugin.
5. The app runs on a **Windows audio machine**, because the ASIO driver, the plugins and the BCR2000 are there.
6. Platform-neutral code lives in a core library with no JUCE GUI or audio-device dependency. Its tests also run on a Linux **development server**.
7. The project is open source under AGPL-3.0, which matches the open-source licence of JUCE 9.
8. The app needs no cloud service or login.
9. Machine-specific values and AI keys live in `.env`. The repository contains `.env.example` only.
10. MIDI, the screen and the AI driver are equal control sources. All three send the same control messages.

### Machines and local values

The public GitHub repository is the canonical source. Development happens in a local clone on the audio machine. The development server is optional.

| Role | Purpose | Values in `.env` |
|---|---|---|
| Development server | Second clone, core tests on Linux | `MOODFIELD_DEV_HOST`, `MOODFIELD_SOURCE_DIR` |
| Audio machine | Windows build, plugins, hardware | `MOODFIELD_BUILD_DIR`, audio, MIDI and folder values |

Keep the clone and the build on a local disk. Do not build on a network share.

### Signal path

```text
Layer 1..4:  VST3 instrument -> effect 1 -> effect 2 -> reverb -> tone -> level/pan -> master bus
Master bus:  insert 1 -> insert 2 -> insert 3 -> level meter -> safety limiter -> master volume -> mute -> ASIO outputs 1-2
```

The owner removed the shared reverb on 23 December 2026, because it made every sound muddy. Each track now has its own reverb slot, and Space moves the dry and wet control of that plugin. The app finds this control by its name, or the player teaches it once. For a plugin without such a control, the app mixes the sound before and after the plugin. A shared send can return later if the owner wants it.

### Repository layout

```text
core/        mood engine, voice leading, cycles, control bus (C++20, no JUCE GUI)
core/tests/  unit tests, run on Linux and Windows
app/         JUCE application: devices, plugin host, recorder, WebView bridge
scanner/     separate plugin-scan process
ui/          React + Vite source, built and embedded in the app
moods/       moods.json
docs/        this spec, decisions, test reports
.env.example every supported variable, with no private value
```

## 2. Implementation checklist

Complete the milestones in order. Do not start a milestone until the previous gate passes. Write the result of each gate to `docs/gates/M<n>.md`. Use the generic machine names.

### M0: toolchain and sound

- [x] Pin the current stable JUCE 9 tag as a Git submodule. Record the tag in `docs/VERSIONS.md`.
- [x] Use CMake. Provide `core-tests` for Linux and Windows, and `moodfield` for Windows.
- [x] Add `.env` and `.env.*` to `.gitignore`, with an exception for `.env.example`, before the first commit.
- [x] Read `.env` from the working folder, then from the project folder, then from the app's data folder. The data folder is `userdata/` inside the project, never AppData. `MOODFIELD_DATA_DIR` can move it. Let real environment variables override both.
- [x] Add a check to CI and to the pre-commit hook that rejects secrets, private addresses and absolute user paths.
- [x] Add a `LICENSE` file (AGPL-3.0), a `README.md` and `THIRD_PARTY.md`.
- [x] Open the audio device through ASIO. Offer shared WASAPI for development without the ASIO interface. List the drivers, sample rates and buffer sizes that the driver reports. Do not hard-code them.
- [x] Default to 48 kHz and 512 samples if the driver offers them.
- [x] Process audio as 32-bit float.
- [x] Show a React page in the WebView. Bundle all assets locally, including the Montserrat and Roboto fonts.
- [x] Add a master safety stage: replace NaN and infinite samples with silence, then limit the output to -1 dBFS.
- [x] Fade in over 50 ms when audio starts and fade out when it stops.
- [x] Always show a master volume, a Mute button and a Panic button. The owner added this on 23 December 2026.
- [x] Put the master volume after the limiter, so that it also holds down a source that has run away. It can only reduce the level. It starts at -20 dB each time the app starts.
- [x] Mute silences the output in 5 ms. The sound keeps running behind it. Only the player can end the mute. The Escape key mutes and never unmutes.
- [x] Panic silences and clears all sources. From M1 it also sends note-off, sustain-off and all-sound-off to every hosted instrument.

**Gate M0:** A UI button starts and stops a quiet test tone through the Scarlett for 10 minutes with no dropout. `core-tests` passes on Windows, and on Linux through CI.

### Order of work after M0

The owner approved this order on 23 December 2026, after the first plugin session. It replaces the order of the items in M1 to M3. The items and gates themselves stay, unless this list changes them.

1. **One good pad.** A shortlist of Surge XT pads, a small keyboard on the screen, and a display of every note that the app sends.
2. **Knobs that make sense.** Brightness, Movement, Space, Low octave and Level for each sound, on the screen and on the BCR2000.
3. **Save everything.** Plugins, presets, effects and knobs return after a restart.
4. **Four tracks.** Each track has an instrument, two or more effects, level, pan, mute and solo. The BCR2000 gets one column for each track.
5. **Play it.** Pads on a MASCHINE MK1 play chords that fit the mood, with hold. Learn links any plugin parameter to any knob.
6. **Sequencer mode.** One note with a tempo, for instruments with their own sequencer.
7. **Movement on any parameter.** The player links a slow LFO or random motion to a parameter of a plugin. It uses the same Learn as step 5.
8. **Vector square.** Each corner of a square holds a sound, or a version of a sound. A point moves between them by hand or in a slow random walk.
9. **Record a performance.** The app records the audio to a file. It also records the moves of knobs, notes and moods, so that the player can play them again and correct them.

The owner asked for steps 7 to 9 on 23 December 2026. Their order is still open.

State on 23 December 2026: steps 1, 3 and 4 work in the app. Step 2 has Movement, Brightness, Space, Density, Note length and Level on the screen and on a controller. The owner linked a real BCR2000, and its LED rings follow the screen. Low octave is still open. The owner likes the sound of the four tracks.

The mood engine of M3 follows step 6. The app keeps its own small mixer. It borrows ideas, but no code, from DAW projects.

### M1: plugin host

- [x] Scan VST3 plugins in the separate `scanner` process, one file at a time.
- [x] When a scan crashes or exceeds its time limit, add the file to a skip list and continue. Let the user retry it.
- [x] Set the time limit to 20 minutes per file, because a WaveShell file can hold many plugins. Show progress and allow cancellation.
- [x] Cache the scan result. Do not rescan at each start.
- [ ] Create and destroy plugins on the message thread.
- [x] Load one instrument and one insert effect into a layer. Open their own editor windows.
- [x] Save and restore the session as JSON, including each plugin's state. Autosave every 60 seconds to a separate file.
- [x] When a saved plugin is missing, load the rest of the session and mark the slot as missing.

Note and pitch output has two modes per layer:

| Mode | Behaviour | Use |
|---|---|---|
| Crossfade | Start the new note, then release the old note after an overlap | Any instrument. Default. Equal temperament only |
| MPE | One MIDI channel per voice, with pitch bend for glide and tuning | Instruments with MPE enabled |

For an instrument with its own sequencer, a layer can hold one note instead of a chord. The owner asked for this after trying Waves Flow Motion.

In MPE mode use a bend range of 48 semitones. One 14-bit step is then about 0.6 cents.

**Gate M1:** Surge XT, Valhalla Supermassive and one more free effect of another maker load, make or process sound, and survive a save and restart. The owner removed the Waves plugin from this gate on 24 December 2026. In MPE mode, two held Surge XT voices glide independently. If the Surge XT test fails, repeat it with Vital and record the result.

### M2: control bus and BCR2000

- [ ] Build one control bus in `core/`. A message has a control name, a value from 0 to 1, a ramp time and a source (`midi`, `screen` or `ai`).
- [ ] If `MOODFIELD_BCR_NOTES_DIR` is set, read the BCR2000 protocol notes there. Treat their hardware behaviour as untested.
- [ ] Open the MIDI input and output of the BCR2000. Reconnect after the unit is unplugged and plugged in.
- [x] Assign controls by MIDI learn. Do not assume factory CC numbers.
- [x] Send each parameter's value back to its controller number, so that the LED ring shows it.
- [x] Do not send feedback to an encoder within 250 ms of its last movement.
- [ ] Send all values after connection, session load and scene change.
- [x] Do not write presets or SysEx to the BCR2000.
- [ ] Save the control map in the session and as a separate JSON file.

The four tracks came before the mood engine, so the present map has 47 controls: Level, Pan, Brightness, Movement, Space, Density, Note length, Blend, Mute and Solo for each track, then Master volume, Speed, Mood, Mute everything, Start and stop, Next chord and Panic. The app stores this map in its own file. The table below is the plan for the mood engine.

Default roles, assigned by MIDI learn:

| Controls | Role |
|---|---|
| 8 push encoders | Mood, Root, Drift, Tuning, Density, Motion, Space, Master |
| 4 encoders | Level of layers 1 to 4 |
| 1 encoder | Speed |
| 4 buttons | Hold layers 1 to 4 |
| 4 buttons | Freeze layers 1 to 4 |
| 1 button | Record |

**Gate M2:** All 13 encoders control their parameters, and their LED rings follow changes made on the screen. Reconnection works without restarting the app.

### M3: moods and four layers

- [ ] Run four layers with the shared send.
- [ ] Load moods from `moods/moods.json`. A new mood must not need a code change.
- [ ] Give each layer a voice count (1 to 4), a register and a drift time.

Initial moods, shown over D. Intervals are semitones above the root.

| Position | Mood | Pitches | Semitones | Pure ratios |
|---|---|---|---|---|
| 0 | Luminous | D E F# A B | 0 2 4 7 9 | 1/1 9/8 5/4 3/2 5/3 |
| 1 | Open | D E G A B | 0 2 5 7 9 | 1/1 9/8 4/3 3/2 5/3 |
| 2 | Suspended | D E G A C | 0 2 5 7 10 | 1/1 9/8 4/3 3/2 16/9 |
| 3 | Shadow | D F G A C | 0 3 5 7 10 | 1/1 6/5 4/3 3/2 9/5 |
| 4 | Veiled | D F G Bb C | 0 3 5 8 10 | 1/1 6/5 4/3 8/5 9/5 |

No mood contains a minor second. The owner rejected that interval on 23 December 2026. Each mood also has four chords with a moving bass. The chord changes every 24 seconds at normal speed, one voice at a time.

Voice movement, in pseudo-code:

```text
on change of mood position, root, density or register:
  A, B  = moods on either side of the mood position
  t     = fractional part of the mood position
  for each layer that is not on hold:
    ta = pitches for A and tb = pitches for B, inside the layer register
         (one per active voice, no duplicates unless the pool is too small)
    match ta to tb with the lowest total movement in semitones
    order the voices whose pitch differs by movement, smallest first
    k  = round(t * number of voices that differ)
    target = tb for the first k voices, ta for the others
    queue each voice whose target differs from its current pitch

scheduler:
  move at most 1 voice per layer and 2 voices in total at a time
  leave voices that already hold their target pitch untouched
  spread the queued moves over the layer's drift time
```

- [ ] Hold stops a layer from receiving new targets. Releasing hold queues the current targets.
- [ ] Tuning runs from pure ratios (0.0) through equal temperament (0.5) to equal temperament with voice detune up to 12 cents (1.0). It applies in MPE mode only. Show it as unavailable for crossfade layers.
- [x] Add a Speed control for the whole field. It scales the modulation cycles, the fades and the time between note changes. The owner asked for it after the drone preview.
- [x] Let voices wander slowly between the notes of the current mood, one at a time. Hold stops this too.
- [ ] Give each layer a repeating modulation cycle. Default lengths are 17, 23, 29 and 37 seconds. All four align again after about 116 hours.
- [ ] Let the user assign each layer's cycle to its level and to one learned plugin parameter. Motion sets the depth of all four.
- [ ] Use a seeded random generator, so that a session can repeat its modulation.

Unit tests in `core/tests`:

- [ ] A shared pitch never moves.
- [ ] No more than 1 voice per layer and 2 voices in total move at once.
- [ ] Moving the mood position out and back returns the same targets.
- [ ] Hold keeps every pitch in the layer.
- [ ] The same seed gives the same modulation.

**Gate M3:** The owner plays four layers for 30 minutes, moves through all five moods from the BCR2000 and hears no click, stuck note or dropout. The owner also judges whether the mood control is musically useful. His judgement decides whether M4 proceeds unchanged.

### M4: recording and freeze

- [ ] Record six stereo files at once: layers 1 to 4, the send return and the master.
- [ ] Take layer files after level and pan. Take the return after the send effect. Take the master after the limiter.
- [ ] Write 32-bit float WAV at the session sample rate, with RF64 for files above 4 GB.
- [ ] Write to disk on a background thread. Never allocate, lock or access a file on the audio thread.
- [ ] Update the WAV headers at least every 10 seconds, so that a crash leaves readable files.
- [ ] Start all files on the same sample. Save the session JSON and a log of control events beside them.
- [ ] Before recording, show the free space and the remaining time. Six stereo files at 48 kHz use about 8.3 GB per hour.
- [ ] Freeze: capture a layer's output after its insert effect, as a loop of the chosen length with a crossfade at the join. Play the loop and suspend the layer's plugins. Unfreeze restores the live layer.
- [ ] Show audio load as a percentage, count dropouts, and suggest Freeze when load stays above 70 percent for 5 seconds.

**Gate M4:** A 30-minute recording produces six files of equal length. With the limiter inactive, the four layers plus the return match the master to within -90 dBFS. Killing the app during a recording leaves readable files. Freezing a layer lowers the audio load.

### M5: AI driver

The AI driver plays the instrument by moving controls. It does not generate audio and never runs on the audio thread.

- [ ] Use one HTTP client for any endpoint with an OpenAI-compatible chat API. This covers local model servers and hosted services.
- [ ] Send the model a short state summary: the current controls, the last gestures, the time since the last change and the player's written intention.
- [ ] Require a JSON reply with up to 8 gestures. Each gesture has a control name, a target, a start delay and a ramp time. Reject any reply that fails the schema.
- [ ] Allow the AI to use these controls only: mood, root, drift, density, motion, space, layer levels and hold.
- [ ] Keep master level, record, freeze, plugin choice and files under player control.
- [ ] Limit ramps to 2 seconds or longer, so that the AI cannot cause a sudden jump.
- [ ] When the player moves a control, remove it from the AI for 60 seconds. Show which source holds each control.
- [ ] Provide one button that stops the AI at once and leaves the sound unchanged.
- [ ] When the endpoint fails or is slow, keep playing with the current values. Retry with increasing delays.
- [ ] Enforce `MOODFIELD_AI_MAX_CALLS_PER_HOUR`.
- [ ] Read the API key in the native process only. Never send it to the WebView or write it to a log, session or error message.
- [ ] Write AI gestures to the control log, so that a recording shows who moved what.

**Gate M5:** The AI plays for 30 minutes from one written intention with no dropout. The player can take any control back instantly. Disconnecting the endpoint does not affect the sound. A search of the logs, sessions and UI traffic finds no key.

### The v0.1 screen

The owner asked for a working screen first, on 23 December 2026. The drawing of the field below comes later.

- The top is always visible: Mute, Panic, Master volume, the level meter, the moods, Speed, and Movement and Brightness of all tracks.
- Pages separate the work: Play, Surge sounds, Controller and Setup. Setup holds the output, the plugin scan and the MIDI monitor.
- Every control is a lit bar with its value. It glows while the controller moves it, and the top shows its name and value.
- Each plugin place opens a menu with categories and a search. The synths keep their own sound browsers.
- There are three colour sets: Gray, Charcoal and Sand. All colours are in `ui/src/theme.css`, with the `--tf-` names of the owner's shared design standard. The shared package is private, so this public repository uses Radix directly and its own colour values.

- [ ] Use a dark field with four light sources, one per layer. Loudness controls brightness.
- [ ] Draw each layer's cycle as an orbit of a different length.
- [ ] Draw the five moods as a map, with a marker for the current position.
- [ ] Show a strip with the 13 encoder values and names, the hold, freeze and record states, and the audio load.
- [ ] Make every control usable with a mouse, so that the app works without the BCR2000.
- [ ] Send meter data to the UI at no more than 30 updates per second.
- [ ] The UI must not affect audio. Closing or reloading the WebView must leave the sound running.

## 3. Decisions for the owner

1. The final name. The repository can be renamed later.
2. The local values in `.env`, including the recordings folder.
3. Whether the five moods are musically useful, at gate M3.
4. Which model drives the instrument first: a local one or a hosted one.
5. Whether an outside agent should also be able to play the instrument. v0.1 keeps the AI inside the app and opens no network port.
6. The visual direction after v0.1.

## 4. Blocking questions, resolved

| Question | Answer |
|---|---|
| Which plugin format? | VST3, 64-bit |
| Which audio device? | Focusrite Scarlett 18i6 through its ASIO driver |
| Stereo mix or separate tracks? | Both, recorded together |
| Do all layers change together? | No. Each layer drifts at its own speed and can be held |
| What if the CPU overloads? | Larger buffer first, then Freeze |
| Offline rendering, as in Cubase? | Later. v0.1 saves the control log that a future renderer needs. Free-running plugin modulation can make a second render differ from the performance |
| Does the licence allow sharing? | Yes, under AGPL-3.0. Confirm the ASIO SDK terms shipped with the pinned JUCE tag before the first public binary |
| Is a cloud service needed? | No. A hosted AI model is optional |
| Where do keys and machine names go? | In `.env`, which Git ignores |

## 5. Unsafe to automate

- **Installing plugins, drivers or Visual Studio on the audio machine.** The owner installs them, because they need his licences and administrator approval.
- **Remote access to the audio machine.** Do not open or widen a remote route for this project.
- **AI spending.** The AI driver stays off until the owner enables it and sets the call limit.
- **Speaker tests.** The owner starts the first test of every new plugin at low volume, because feedback effects can grow suddenly.
- **Publishing a binary release.** The owner approves it after the licence check.
- **Committing private or third-party material.** The repository is public. Do not commit `.env`, keys, host names, internal paths, plugins, presets, plugin licence files, recordings or session files.

## 6. Provenance

### Read on 22 December 2026

| Source | Fact used |
|---|---|
| Owner's equipment records | The audio machine runs Windows 11 with a 16-core CPU and 64 GB RAM. An earlier BCR2000 software experiment exists and is untested on hardware |
| Focusrite download and driver pages | Driver 4.143.0 covers first-generation Scarlett units on Windows 10 and 11. The 18i6 no longer has development support |
| JUCE forum | Out-of-process scanning is the recommended mode. WaveShell scanning failed when the Waves licence was inactive |
| JUCE repository summary | JUCE 8.x includes ASIO SDK files under GPLv3. The VST3 SDK uses the MIT licence |
| Owner, design session | Scope, hardware, separate tracks, open source, generic machine names, `.env`, AI driver |

### Assumptions to confirm

- The Scarlett is the first-generation 18i6. Check the label.
- Driver 4.143.0 works with this unit. If it fails, test 4.102.4.
- Surge XT receives per-channel pitch bend through the JUCE VST3 host. Gate M1 tests this.
- The BCR2000 updates its LED ring when it receives the same CC. Verified on 23 December 2026, see `docs/HARDWARE-NOTES.md`.
- The pinned JUCE tag writes RF64 automatically. Test it with a file above 4 GB.
- Visual Studio C++ build tools may be missing on the audio machine. Check before M0.
- Another program that uses the BCR2000 and Moodfield cannot open the same MIDI port together. Run one at a time.
- No repository existed when this spec was written, so it cites no source lines.
