# Moodfield UI notes for the coder

The pictures on the canvas show the look. This file gives the behaviour that a still picture cannot show.
The base size is 2560 x 1440. The six 3D skins use one layout.

## Decided by the owner

### Main controls
- Play/Stop is one toggle. It is amber while the tracks play.
- The order is Play/Stop, Mute, All FX off, Panic. They are one group in a dark recess.
- The page with the tracks and the keyboard is called "Main". "Play" means only the transport.
- "Surge sounds" is not a page.

### Buttons
- All labels have the same baseline, size and weight. A lamp does not move the label.
- The lamp has its own place below the label, also when it is off.

### Plugins
- The button to the right of a plugin name is "Open". It opens the window of the plugin.
- "Open" is always beside the name, never below it. This applies to synths, effects, reverb and master effects.

### Drum grid
- All 16 rows always have the same height.
- The grid does not move or change size when the player adds a hit, removes a hit or chooses a drum.
- Diagonal stripes mark the hits of a muted drum.

### Sequencer
- There is one status line, in the top strip.
- A muted track with a sequence shows its sequence.

### Meters
- Each meter has a clip lamp: the output, the four tracks and the track panel of the Sequencer.

### Skins
- Track 4 is pale blue in all skins.
- With the lights on, the room light is one third darker.
- Atlantic, Bronze and Nordic: the button caps and the meters are lit.
- Functional and Modern: only the meters are lit.
- Electro black: only the letters of the buttons glow. The knob rings and the lamps of the sound path have bloom.
- Knobs, panels and piano keys never glow.

## Proposed by the designer, open for a decision

- The clip lamp comes on when a sample reaches 0 dBFS. It stays lit until the player clicks the meter. A click on the output meter clears all lamps.
- The controls of the chosen drum have a fixed place below the grid. One drum is always chosen.
- Play/Stop, Mute and All FX off use their lamp and their colour together, so that colour is not the only sign.

## Not built yet

The label "Planned" marks these parts: SEQ LFO, chord progression, scenes, and the place for Density and Note length.
Do not ship the label.
