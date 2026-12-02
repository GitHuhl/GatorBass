// gb_instrument.h -- GatorBass the instrument: a set of real strings (one GbString each), MIDI
// notes placed on strings and frets, Mono legato (hammer-ons, slides, re-plucks), pitch bend, the
// sustain pedal and live muting. Shared by the CLAP plugin and the standalone.
//
// Threading: everything here runs on the audio thread. Parameter changes from elsewhere are the
// host's business (CLAP delivers them as events; the standalone applies them between blocks).
#ifndef GB_INSTRUMENT_H
#define GB_INSTRUMENT_H

#include "engine/gb_string.h"
#include "instrument/gb_params.h"

#define GB_MAX_STRINGS 6
#define GB_MAX_HELD 16

typedef struct {
    GbString str;
    int note;          // MIDI note it is playing (-1: none since the last silence)
    bool key_down;     // its key is still held
    bool sustained;    // released while the sustain pedal was down
    float hz, hz_target; // current pitch (slides glide hz toward hz_target)
    int velocity;
    // Vibrato (restarted at each new note on this string, carried through legato)
    float vib_phase;    // 0..1
    float vib_time;     // seconds since the note started
    float vib_rate_k, vib_depth_k; // this cycle's humanize factors
    unsigned int rng;
} GbStringSlot;

typedef struct {
    float sr;
    GbParams p;
    GbStringSlot s[GB_MAX_STRINGS];
    int nstrings;                  // strings of the current set
    int held[GB_MAX_HELD];         // Mono: held keys, oldest first
    int held_vel[GB_MAX_HELD];
    int nheld;
    int mono_string;               // Mono: the string the line is on (-1: none)
    float bend;                    // -1..1
    float cc[128];                 // 0..1
    float pressure;                // channel aftertouch 0..1
    bool sustain;
    float gain;                    // smoothed output gain
    float semis_smooth;            // smoothed bend + tune (semitones)
    float vib_amt_smooth;          // smoothed vibrato amount (0..1)
} GbInstrument;

// Sets up the strings at `sample_rate` with default parameters.
void gb_inst_init(GbInstrument *inst, float sample_rate);
// Changes the sample rate (silences everything).
void gb_inst_set_sample_rate(GbInstrument *inst, float sample_rate);

void gb_inst_note_on(GbInstrument *inst, int note, int velocity);
void gb_inst_note_off(GbInstrument *inst, int note);
void gb_inst_cc(GbInstrument *inst, int cc, float value01);   // 64 = sustain pedal; 120/123 = all sound/notes off
void gb_inst_pitch_bend(GbInstrument *inst, float bend);       // -1..1
void gb_inst_pressure(GbInstrument *inst, float value01);
void gb_inst_all_notes_off(GbInstrument *inst);

// Renders n stereo samples, added to out_l/out_r (which the caller clears).
void gb_inst_process(GbInstrument *inst, float *out_l, float *out_r, int n);

// Which string (0 = lowest) and fret a note would land on right now; for tests and display.
int gb_inst_place(const GbInstrument *inst, int note, int *fret);

#endif // GB_INSTRUMENT_H
