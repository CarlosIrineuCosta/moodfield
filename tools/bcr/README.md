# bcrtool

This tool reads the presets of a Behringer BCR2000 and saves them as text. It can only read. The code refuses every message that could change the unit.

```sh
cd tools/bcr
python -m bcrtool backup                    # reads everything twice and compares
python -m bcrtool list
python -m bcrtool show --preset 1
python -m bcrtool duplicates --preset 2     # controls that send the same message
python -m unittest discover -s tests        # needs no unit
```

It needs Python 3.10 or later and no other package. The backup works on Windows only for now. The other actions work on every system.

- A backup goes into `userdata/bcr2000/`, which Git ignores. The tool never replaces a backup.
- The unit sends about 36 lines each second. A backup of 14 presets took five minutes. Do not touch the unit during this time. Its display can behave strangely.
- `all.bcl` holds the global setup and all filled presets. `in-use.bcl` holds the preset in use, with edits that are not stored.

Source of the message format: "BCF2000 & BCR2000 MIDI Implementation" 1.2.9 by Mark van den Berg, from mountainutilities.eu.
