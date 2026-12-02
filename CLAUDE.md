# GatorBass

Physically modelled electric bass: CLAP plugin + standalone, C (gnu11), Linux.

- `main` is the development branch.
- Build and test inside `nix-shell` (pinned nixpkgs, same tarball as `flake.nix`): `make`, `make test`.
  `make test-golden` rewrites `tests/golden.txt` -- only after an intended sound change, and say so
  in the commit message.
- Code: `src/engine` (the string model, no dependencies), `src/instrument` (parameter table,
  instrument logic), `src/clap`, `src/standalone`. Includes are relative to `src/`.
- Parameters: add them only to the table in `src/instrument/gb_params.c`, with a new id. Never
  renumber or reuse an id or key (they are the CLAP param ids and the state-file keys).
- The model runs at the host's sample rate: anything expressed in samples must scale with it
  (see the `k48` comment in `gb_string.c`), and new checks in `tests/test_string.c` should run at
  44.1, 48 and 96 kHz.
- Audio thread: no allocation, no locks, no I/O. In the plugin, only the audio thread writes
  `inst->p`; the main thread goes through the atomics in `gb_clap.c`.
- Don't name commercial products in code, comments, commits or PRs.

## Design requirements for upcoming features

- Vibrato: any vibrato feature (LFO, modulation, MIDI-controlled) must offer an "only sharp"
  setting, like a real fretted string: a finger bends the string, which can only raise its
  pitch, so the pitch swings between the note and above it, never below. (A centered vibrato
  can be offered too, but only-sharp must be available.)
