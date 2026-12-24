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
