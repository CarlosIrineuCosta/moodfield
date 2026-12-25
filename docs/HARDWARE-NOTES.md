# Hardware notes

Each fact has a source. "Verified" means that the owner and the software confirmed it on the real unit.

## Behringer BCR2000

| Fact | Status |
|---|---|
| It works on Windows 11 with the Microsoft class driver. No Behringer driver is needed | Verified, 23 December 2026 |
| Knobs send Control Change messages to the computer | Verified |
| The LED ring follows when the computer sends the same CC back on the same channel | Verified on 17 controls |
| Two programs can open the MIDI input and output at the same time | Verified with two connections from one program |
| In the preset that was tested, the controls sent CC 81 to 96 and CC 101 on channel 2, with absolute values | Verified. Another preset can differ, so use MIDI learn |
| Hold EDIT and press STORE to open the global setup menu. Push encoder 1 selects the operating mode. Changes are stored at once | Manual, pages 8 and 17 |
| `tools/bcr` can read all presets. The unit sends about 36 lines each second | Verified, 25 December 2026 |
| `bcrtool` can send a preset to the working memory. The unit answered each of 562 lines, and the text that came back was equal | Verified, 25 December 2026 |
| `bcrtool` can store a preset and clear it. Each one was read back and was equal | Verified, 25 December 2026 |
| Two programs that read the unit at the same time get each other's answers. After a full read that is stopped, the unit gives no other answer for up to 2 minutes. It is not broken | Verified, 25 December 2026 |
| Two controls of one preset can send the same message. `bcrtool duplicates` finds them | Verified |
| Mode U-1 is for USB control without the MIDI ports | Manual, page 8 |

A bad USB adapter can make the unit appear in Windows and open without an error, while no message arrives. Check the cable and the adapter first.

`scripts/bcr-light-test.ps1` repeats the LED test. It sends Control Change messages only.

## Novation Automap and Nocturn

The owner reports that Windows 11 no longer accepts the Automap 4 driver. On the audio machine, Windows shows a failed driver load for the Nocturn. The Automap MIDI port itself is still present.

This does not affect Moodfield. It affects the owner's Lightroom setup. Check it later: find the exact Windows error, the last driver version and an alternative without the driver.

## Usual Suspects plugins

Each synth and effect copies real hardware and needs the firmware file of that hardware in its own `roms` folder. Without it the plugin loads, shows "Device Initialization failed" and stays silent. Checked on 23 December 2026 with Vavra. The owner must supply these files. Never commit them.
