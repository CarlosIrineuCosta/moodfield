# Moodfield

`docs/SPEC-v0.1.md` is binding. Explain a disagreement before you change it.

## Rules

- The owner decides on sound, visuals, installs and spending. Claude decides on the implementation.
- Build one milestone at a time. Start the next one only after the owner passes the gate.
- Work natively on Windows. Never use WSL.
- Keep all output in the project folder: `build/`, `.tools/`, `.cache/`, `userdata/`. Do not write to user folders.
- Ask before you install software, change a driver or spend money.
- Tell the owner to turn the volume down before any sound test. Use `--test-mode` for unattended tests.
- Never allocate, lock or access a file on the audio thread.
- Do not write presets to the BCR2000.
- Commit small, working steps. Push to main when the tests pass. Never force-push.
- The repository is public. Never commit host names, local paths, keys, plugins or recordings. The hook runs `scripts/check-private.sh`. Do not skip it.
- Write simple technical English. Use short sentences. No emojis, em-dashes or semicolons in prose.
- Say what you tested and what you did not test.

## Commands

```powershell
./scripts/setup.ps1              # once, or after a version change
./scripts/build.ps1              # screen, app and core tests
./scripts/build.ps1 -CoreOnly    # core tests only
```

```sh
bash scripts/check-private.sh --all
bash scripts/test-check-private.sh
```
