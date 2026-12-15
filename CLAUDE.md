# GatorBass

Physically modelled electric bass, Linux. The DSP is Rust (`rust/gatorbass-dsp`, no dependencies,
meant for inclusion in Corinzia); the CLAP plugin and standalone are thin C (gnu11) test rigs that
link it as a static library through its C ABI.

- `main` is the development branch.
- Build and test inside `nix-shell` (pinned nixpkgs, same tarball as `flake.nix`): `make`, `make test`.
  `make test-golden` rewrites `tests/golden.txt` -- only after an intended sound change, and say so
  in the commit message. The shell's Rust is 1.77: don't use newer language or library features.
  `make test` also runs `cargo test` (the Rust golden renders must match `tests/golden.txt`).
- Code: `rust/gatorbass-dsp/src` -- `string.rs` (the string model), `noise.rs`, `params.rs`
  (parameter table), `instrument.rs`, `ffi.rs` (the C ABI). `src/engine` and `src/instrument` hold
  only the C headers declaring that ABI: `GbStringParams`/`GbParams` there must match the
  `#[repr(C)]` Rust structs field for field. `src/clap`, `src/standalone`: C, includes relative
  to `src/`.
- Parameters: add them only to the table in `rust/gatorbass-dsp/src/params.rs`, with a new id. Never
  renumber or reuse an id or key (they are the CLAP param ids and the state-file keys).
- The model runs at the host's sample rate: anything expressed in samples must scale with it
  (see `k48` in `string.rs`), and new checks in `tests/test_string.c` should run at
  44.1, 48 and 96 kHz.
- `make bench` gauges DSP speed (x real time, % of a core, worst block vs its deadline). Run it
  before and after anything that could cost CPU, and quote both in the commit.
- Audio thread: no allocation, no locks, no I/O. In the plugin, only the audio thread writes
  the parameters (`gb_inst_params`); the main thread goes through the atomics in `gb_clap.c`.
- Don't name commercial products in code, comments, commits or PRs.

## Design requirements for upcoming features

- Vibrato: any vibrato feature (LFO, modulation, MIDI-controlled) must offer an "only sharp"
  setting, like a real fretted string: a finger bends the string, which can only raise its
  pitch, so the pitch swings between the note and above it, never below. (A centered vibrato
  can be offered too, but only-sharp must be available.)
