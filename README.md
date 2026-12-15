# GatorBass

A physically modelled electric bass, as a CLAP plugin and a standalone app (Linux).

Each string of the instrument is a digital waveguide string -- two polarizations, tuned exactly,
with frequency-dependent loss, stiffness and tension modulation -- excited by a finger, pick, felt
hammer, thumb slap, pop, noise burst or bow, and heard through magnetic (or ideal) pickups. Notes
are placed on real strings and frets of a 4-, 5- or 6-string bass (or a guitar), so the same note
sounds different higher up a thicker string, one string plays one note, and a Mono line can
hammer on, pull off and slide along its string. A palm mute can be ridden live from the mod
wheel, a foot controller or aftertouch.

## Run it

```bash
nix run github:GitHuhl/GatorBass
```

That builds and starts the standalone: PipeWire audio (ALSA if PipeWire isn't available), and MIDI
input from every connected keyboard (ALSA sequencer port `GatorBass:Input`). Useful options:

| Option | What it does |
| --- | --- |
| `--set KEY=VALUE` | Set any parameter, by key, in its own units or labels: `--set exciter=Slap --set mute=40 --set "string_set=Bass 5"` |
| `--preset FILE` / `--save-preset FILE` | Load / save every parameter as a plain `key=value` text file |
| `--list-params` | Every parameter: key, name, group, range, default |
| `--backend pipewire\|alsa`, `--device NAME` | Audio backend and device (ALSA PCM name, or PipeWire target node) |
| `--no-midi` | Don't open the MIDI input |
| `--render OUT.wav [--seconds N]` | Play a built-in demo bass line into a WAV file (no audio or MIDI device needed) |

The plugin: `nix build github:GitHuhl/GatorBass#clap` leaves it at `result/lib/clap/gatorbass.clap`;
copy or link it into `~/.clap/`.

## Build from a checkout

```bash
nix-shell
```

```bash
make
```

```bash
make test
```

`make` builds `./gatorbass` and `./gatorbass.clap`. Outside Nix you need a C compiler, Rust 1.77 or newer (`cargo`), `pkg-config`,
ALSA (`libasound2-dev`) and optionally PipeWire (`libpipewire-0.3-dev`); without PipeWire the
standalone is ALSA-only.

## Parameters

All parameters live in one table (`rust/gatorbass-dsp/src/params.rs`) shared by the plugin, the
standalone and saved state. Groups:

- **Excitation** -- Exciter (Pluck, Pick, Hammer, Noise, Bow, Slap, Pop), Hardness, Brightness,
  Velocity > Brightness, Attack Noise, Plucking Position, Bow Pressure/Speed.
- **String** -- Decay, Damping, Decay Key Track, Release (the damper at note-off), Stiffness,
  Tension, String Type (Roundwound, Halfwound, Flatwound, Nylon), String Age.
- **Pickups** -- Bridge and Neck Pickup Type (Humbucker, the default; Single Coil; Split Coil,
  whose half under a low string sits nearer the neck; or Displacement, an ideal point sensor; the
  neck pickup can follow the bridge's), Bridge and Neck positions, Blend, Resonance and its Peak,
  Pickup Height (closer: louder, and hard notes growl as the magnet's field turns nonlinear).
- **Muting** -- Palm Mute, and Mute Source (Mod Wheel, Breath, Foot, Expression, any CC, or
  Aftertouch) which adds to it live, click-free.
- **Touch** -- Harmonic (touch the string at 1/2..1/9: flageolets), Harmonic Touch, Fret Buzz.
- **Character** -- Polarization Detune and Coupling (beating, two-stage decay), Stereo Width, Body
  and Body Size (an acoustic body; off for an electric).
- **Instrument** -- String Set (Bass 4 EADG, Bass 5 BEADG, Bass 6 BEADGC, Guitar EADGBE), String
  (Auto = lowest fret on a free string, or force 1-6), Play Mode (Poly: every string rings; Mono: one
  line), Legato (Hammer-on, Slide, Re-pluck), Hammer-on Tap, Slide Time, Bend Range, Tune, Volume,
  Humanize (no two plucks quite alike: position, force and tone vary a little per note).

Beyond the parameters: a bend (pitch bend, vibrato) raises the string's tension as a fretting
finger would, so a bent note is slightly less inharmonic and dies sooner; and release velocity
shapes the note-off (a fast release damps faster and lifts off louder; 0 and 64 change nothing).

- **Tuning** -- Standard, Drop (lowest string down a whole step), Half Down, Whole Down, or
  Custom (String 1-6: each string's open note). A retuned string behaves like the heavier or
  lighter string it really is.
- **Vibrato** -- Off, Sharp (like a fretting finger: the pitch only ever goes up from the note and
  back, never below it) or Centered; Rate, Depth, Amount, Source (Mod Wheel by default, any CC or
  Aftertouch, added to Amount live), Delay, Fade-in, Humanize.
- **MIDI** -- MIDI Mode: Omni (the default: every channel plays the instrument) or Channel per
  String, an opt-in mode for MIDI guitars and basses that send each string on its own channel
  (with its own pitch bend and aftertouch); First String Channel and Channel Order.
- **Articulation** -- Keyswitches (8 keys from Keyswitch Start, C0 by default, below a 5-string's
  low B: Normal, Finger, Pick, Slap, Pop, Muted, Harmonic, Dead; they latch), Slap to Pop Velocity,
  Ghost Note Velocity (notes at or below it are dead notes).
- **Tone** -- the instrument's own controls: a passive Tone knob, and an Active Preamp with Bass
  (80 Hz shelf), Mid (sweepable 200 Hz-2 kHz) and Treble (4 kHz shelf), +-15 dB. No amp or cabinet:
  GatorBass is the DI bass; put your own amp after it.
- **Noises** -- Fret Squeak (sliding and shifting along a wound string; far less on flatwounds),
  Finger Noise (a fretting finger lifting off, a ringing string being stopped), Sympathetic (open
  strings ringing along with the notes that share their partials).

MIDI: notes, velocity, pitch bend, sustain pedal (CC 64), all sound/notes off (CC 120/123), any CC
or channel aftertouch as the Mute or Vibrato Source. The standalone also connects MIDI devices
plugged in while it runs. The plugin reports when each CLAP note has finished sounding (note end),
so hosts can end per-note modulation.

## Presets

`presets/` holds factory presets as plain `key=value` files (`nix build` installs them to
`share/gatorbass/presets`): `gatorbass --preset "presets/Slap Funk.gbpreset"`. In a plugin host,
the same values are the plugin's saved state.

## Layout

| Path | What |
| --- | --- |
| `rust/gatorbass-dsp/` | The DSP, in Rust (no dependencies): `string.rs` one physical string (the model), `noise.rs` playing noises, `params.rs` the parameter table, value text, state format, `instrument.rs` strings, frets, note placement, legato, MIDI, `ffi.rs` the C interface. |
| `src/engine/`, `src/instrument/` | C headers declaring the DSP's C interface, for the plugin, the standalone and the tests. |
| `src/clap/` | The CLAP plugin. |
| `src/standalone/` | The standalone app (PipeWire/ALSA audio, ALSA sequencer MIDI, offline render). |
| `tests/` | `make test`: pass/fail checks plus golden fingerprints (`tests/golden.txt`). |
| `third_party/clap/` | CLAP SDK headers (1.2.x, MIT). |

## Tests

`make test` runs:

- `test_string` -- the model at 44.1, 48 and 96 kHz: tuning within a cent from B0 up, decay and
  release times, the same sound at every rate, harmonic touch, palm mute (and moving it without
  clicks), string types, hammer-ons, slap/pop, fretted-position tone, no built-in tremolo, and
  stability with every control at its extremes.
- `test_instrument` -- note placement on strings and frets, chords spreading over strings, one note
  per string, Mono hammer-on/pull-off and slides, the sustain pedal, live muting, and parameter
  state round trips.
- `test_clap` -- loads `gatorbass.clap` as a host does: extensions, every parameter's info and text
  round trip, sample-accurate notes (CLAP and MIDI), parameter events, and state save/load.
- `test_standalone.sh` -- the standalone's `--render`, presets and argument checking.

After an intended change to the sound, `make test-golden` rewrites `tests/golden.txt`; commit it with
the change and say why it moved.

## License

MIT (see `LICENSE`). The CLAP headers in `third_party/clap` keep their own license.
