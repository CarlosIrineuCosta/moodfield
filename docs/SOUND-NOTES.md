# Sound notes

What other projects teach us about ambient sound. We borrow ideas, not code.

## AMB-1 (`charlesvestal/fm1-amb`, MPL-2.0)

Read on 23 December 2026. It is a firmware for the M-VAVE FM-1 that plays by itself.

| Pattern | How it works | Moodfield |
|---|---|---|
| Four roles | A pad, bells, a bass and a soft pulse share one scale and one chord. | Done for chord, bass and melody. The pulse is open |
| Chords that travel | The chord moves to another step of the scale after 20 seconds to 5 minutes. Close, strong steps are more likely. | Done, with four written chords for each mood |
| Voices that breathe | Four pad voices swell and fade. Their cycles have a ratio of 1, 1.21, 1.43 and 1.67. A voice takes its new note when it starts a breath. | Next. Our voices change one at a time, but they do not breathe yet |
| Loops that slide | Four bell loops last 13, 17, 23 and 29 beats, so the melody almost never repeats. A loop holds 0 to 5 notes. | Done as Melody, with our own code and two notes in each loop |
| Slow random motion | Pitch, position and echo glide to a new random point every 7 to 40 seconds. | Done for tone, position and level (Movement) |
| A tide | Over minutes, everything moves between sparse and full. | Planned |
| Rests | A layer sometimes stays silent for a few bars. | Planned |

## Open harmony

The owner rejects minor seconds, and wants ninths to stay ninths. These rules follow from that:

- Notes that play together are at least a third apart. A ninth never moves down to become a second.
- The melody plays notes of the present chord. It also listens to the melodies of the other tracks.
- After a mood change, an old note ends at once if it is a minor second away from a new one.

The core tests check this in every mood and while the mood changes.

## What is different

Moodfield differs in one way. The player changes the music by hand, with keys, chords and knobs. The automatic part only fills in.

## Movement and long notes inside the presets

Read from the saved Surge XT settings on 23 December 2026, after the owner heard a "meow" and a note that would not end.

- Three places can move a sound: the preset itself, an effect with its own LFO (MetaFilter, MetaFlanger), and the Movement control of Moodfield.
- "Basic Pad" sweeps its low-pass filter by about three octaves with one of its own LFOs.
- An envelope with sustain at 0 still sounds until its decay ends. The decay of Surge XT goes up to 32 seconds.
- Movement and Brightness start neutral on a new track. At Movement 0 and Brightness 100 %, the sound of the instrument passes unchanged.

## Levels inside a track

Measured on 24 December 2026 with a session of four tracks. The meters of a track and of the mix come after the fader. The effects come before it, so they get the full level of the instrument.

| Track | After the instrument | Track meter |
|---|---|---|
| 1, Surge XT | +3.1 dB | -25.0 dB |
| 2, JE8086 | -2.4 dB | -28.5 dB |
| 3, OsTIrus | -5.8 dB (-0.8 dB after the delay) | -27.5 dB |
| 4, OsTIrus | -14.2 dB | -23.3 dB |

- These are sample peaks. The mix reached -12 dB, and the safety limiter did nothing at 0 dB master volume.
- The path of Moodfield uses floating point numbers, so it does not clip here. An effect that models analog equipment can still distort.
- A mono effect now hears both sides. Its output is still mono. Use the stereo version to keep the image.

## The clock and the new parts (0.01)

One step is 0.6 seconds at speed 1x. The plugins get a tempo between 70 and 140 BPM that is always the step, its half or its double. So 1x, 2x and 4x are all 100 BPM. When Speed crosses the end of this range, the tempo changes to its half or double, and a delay in tempo mode changes with it.

- **Melody 2** is one voice. It relates to the first track that plays Melody or Single notes: always higher, always lower, an answer that moves the other way, or free.
- **Arpeggio** plays 1, 2, 4 or 8 notes in each step. Density chooses it. It uses only notes of the chord between D3 and A5.
- **Rhythm** repeats the bass of the chord on 16 places in four steps. Density chooses how many places play. Rolling leaves the beat free.

An arpeggio with a very long release needs many voices. In a test with Surge XT, the peak audio load was 74 % with Crystals and 50 % with Fade To Black.

## Dropouts (0.01)

A block of 512 samples at 48 kHz gives 10.7 ms for all plugins. Before 0.01 the tracks ran one after the other on one core. A real session with 4 synths and 7 effects, on a Scarlett in silent test mode for about 100 seconds:

| Tracks | Dropouts | Typical load | Highest load |
|---|---|---|---|
| One core | 27 | 47 % | 100 % |
| One core for each track | 0 | 32 % | 47 % |

The first note of OsTIrus took 27 to 28 ms. The app now plays a silent chord while a synth loads, so this happens before the synth goes live.

## Two synths on one track (0.02)

- Both synths get the same notes. Blend moves between them with equal power. At each end only one synth sounds, at its own level.
- The two effects, the reverb, Brightness and Movement come after the blend. The second synth costs its own work only.
- Both synths keep running at every position of Blend, so a move never waits for a note.
- In a MIDI file, Blend is CC 22.

The Dev button shows two costs for each plugin. The first is its share of one audio buffer. The second is the time of its own threads, which the audio load does not show. A plugin such as OsTIrus does most of its work there. The threads are those that started while the plugin loaded, so a thread that starts later counts only in the total of the app.
