// gb_instrument.h -- C interface to GatorBass the instrument: a set of real strings, MIDI notes
// placed on strings and frets, Mono legato (hammer-ons, slides, re-plucks), pitch bend, the
// sustain pedal and live muting. The instrument is Rust (rust/gatorbass-dsp/src/instrument.rs);
// this header declares its C ABI (rust/gatorbass-dsp/src/ffi.rs), used by the CLAP plugin, the
// standalone and the tests.
//
// Threading: everything here runs on the audio thread, except gb_inst_new/gb_inst_free.
// Parameter changes from elsewhere are the host's business (CLAP delivers them as events; the
// standalone applies them between blocks).
#ifndef GB_INSTRUMENT_H
#define GB_INSTRUMENT_H

#include "engine/gb_string.h"
#include "instrument/gb_params.h"

#define GB_MAX_STRINGS 6

typedef struct GbInstrument GbInstrument; // opaque

// A new instrument at `sample_rate` with default parameters (allocates about 1 MB).
GbInstrument *gb_inst_new(float sample_rate);
void gb_inst_free(GbInstrument *inst);
// The instrument's parameters, read and written in place (on the audio thread).
GbParams *gb_inst_params(GbInstrument *inst);
float gb_inst_sample_rate(const GbInstrument *inst);
// Changes the sample rate (silences everything).
void gb_inst_set_sample_rate(GbInstrument *inst, float sample_rate);

// One MIDI message (status byte with its channel). In Channel per String mode, notes, pitch bend
// and channel aftertouch on a string's channel go to that string only; CCs are global.
void gb_inst_midi(GbInstrument *inst, unsigned char status, unsigned char d1, unsigned char d2);
// Note on/off on MIDI channel `channel` (0-15), or -1 for "any" (Omni behaviour).
void gb_inst_note_on_ch(GbInstrument *inst, int channel, int note, int velocity);
/* Note on, on a chosen string (0 = lowest); one that is missing or can't reach the note: the instrument's choice. */
void gb_inst_note_on_string(GbInstrument *inst, int note, int velocity, int string);
void gb_inst_note_off_ch(GbInstrument *inst, int channel, int note);

// Omni shorthands (channel -1).
void gb_inst_note_on(GbInstrument *inst, int note, int velocity);
void gb_inst_note_off(GbInstrument *inst, int note);
// Note offs with release velocity (0-127; 0 = not sent, the same as 64): a fast release damps faster.
void gb_inst_note_off_vel(GbInstrument *inst, int note, int release_vel);
void gb_inst_note_off_ch_vel(GbInstrument *inst, int channel, int note, int release_vel);
void gb_inst_cc(GbInstrument *inst, int cc, float value01);   // 64 = sustain pedal; 120/123 = all sound/notes off
void gb_inst_pitch_bend(GbInstrument *inst, float bend);       // -1..1
void gb_inst_pressure(GbInstrument *inst, float value01);
void gb_inst_all_notes_off(GbInstrument *inst);

// Is `key` still sounding on any string (held, sustained, or ringing out)?
bool gb_inst_key_sounding(const GbInstrument *inst, int key);
// Renders n stereo samples, added to out_l/out_r (which the caller clears).
void gb_inst_process(GbInstrument *inst, float *out_l, float *out_r, int n);

// The articulation a keyswitch latched (GbArticulation).
int gb_inst_articulation(const GbInstrument *inst);

// Which string (0 = lowest) and fret a note would land on right now; for tests and display.
int gb_inst_place(const GbInstrument *inst, int note, int *fret);

// State, for tests and display: the global pitch bend, the Mono line's string (-1: none), and
// per string (0 = lowest) the note it plays (-1: none), its own bend, articulation, harmonic node.
float gb_inst_bend(const GbInstrument *inst);
int gb_inst_mono_string(const GbInstrument *inst);
int gb_inst_string_note(const GbInstrument *inst, int str);
float gb_inst_string_bend(const GbInstrument *inst, int str);
int gb_inst_string_artic(const GbInstrument *inst, int str);
int gb_inst_string_harm_node(const GbInstrument *inst, int str);

#endif // GB_INSTRUMENT_H
