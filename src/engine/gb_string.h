// gb_string.h -- C interface to GatorBass's string: a physically modelled string (dual-polarization
// digital waveguide) with physical exciters, magnetic pickups, a palm mute and fretted legato.
// The model is Rust (rust/gatorbass-dsp/src/string.rs); this header declares its C ABI
// (rust/gatorbass-dsp/src/ffi.rs). GbStringParams must stay identical to the Rust StringParams.
//
// Everything except gb_string_new/free runs on the audio thread with no allocation.
#ifndef GB_STRING_H
#define GB_STRING_H

#include <stdbool.h>

typedef enum {
    GB_EXC_PLUCK = 0,  // finger: smooth triangular displacement at the pluck point
    GB_EXC_PICK,       // plectrum: sharp displacement plus a short scrape
    GB_EXC_HAMMER,     // felt hammer: nonlinear mass-spring contact, velocity sets force
    GB_EXC_NOISE,      // filtered noise burst
    GB_EXC_BOW,        // bow: stick-slip friction while the note is held
    GB_EXC_SLAP,       // thumb slap: a very short hard strike, the string rattling on the frets after
    GB_EXC_POP,        // finger pop: the string pulled far out and let go, snapping onto the frets
    GB_EXC_COUNT
} GbExciter;

typedef enum { GB_STRTYPE_ROUND = 0, GB_STRTYPE_HALF, GB_STRTYPE_FLAT, GB_STRTYPE_NYLON, GB_STRTYPE_COUNT } GbStringType;

// The string's controls, in the units the GUI and parameter list show.
typedef struct {
    float exciter;        // GbExciter
    float exc_hardness;   // 0-100: pluck/pick edge sharpness, hammer felt hardness, noise burst shortness
    float exc_bright;     // 0-100: excitation brightness
    float exc_vel_bright; // 0-100: how much velocity adds brightness
    float exc_noise;      // 0-100: noise/scrape mixed into the excitation
    float bow_pressure;   // 0-100
    float bow_speed;      // 0-100
    float pluck_pos;      // 1-50: % of the open string's length from the bridge where it's excited
    float pickup_pos;     // 1-50: % from the bridge where pickup 1 sits
    float pickup2_pos;    // 1-50: pickup 2
    float pickup_mix;     // 0-100: 0 = pickup 1 only, 100 = pickup 2 only
    float pickup_type;    // the bridge pickup: 0 = displacement (ideal point sensor), 1 = single coil (velocity, coil resonance), 2 = humbucker (two coils in series), 3 = split coil
    float pickup_res;     // 500-8000 Hz: magnetic pickup coil/cable resonance
    float pickup_q;       // 0-100: that resonance's height
    float decay;          // 0.05-30 s: time to fall 60 dB at middle C
    float damping;        // 0-100: how much faster high partials die than low ones
    float decay_keytrack; // 0-100: higher notes decay faster
    float release;        // 0.01-10 s: decay time once the note is released (damper)
    float stiffness;      // 0-100: inharmonicity (stretched upper partials)
    float nonlinear;      // 0-100: tension modulation (loud notes start sharp and settle)
    float harmonic_node;  // 0 = off, 2-9: lightly touch the string at 1/N of its length
    float harmonic_amt;   // 0-100: how firmly
    float buzz;           // 0-100: fret buzz
    float pol_detune;     // 0-20 cents: second polarization's tuning offset (beating)
    float pol_coupling;   // 0-100: energy exchange between the polarizations (a rate, 0-0.6 Hz)
    float pol_width;      // 0-100: stereo spread of the two polarizations
    float body;           // 0-100: resonant body mix
    float body_size;      // 0-100: body size
    float mute;           // 0-100: palm mute
    float string_type;    // GbStringType
    float string_age;     // 0-100: new -> dead
    float legato_amt;     // 0-100: hammer-on tap / pull-off pluck strength
    float pickup2_type;   // the neck pickup's type + 1 (as pickup_type), or 0 = the same as the bridge pickup
    float pickup_height;  // 0-100: magnetic pickups' closeness to the string (output, growl)
} GbStringParams;

void gb_string_default_params(GbStringParams *sp);

// The string itself is opaque: its state lives in the Rust DSP (rust/gatorbass-dsp, string.rs).
typedef struct GbString GbString;

// A new, cleared string at `sample_rate` (allocates: not on the audio thread); free with gb_string_free.
GbString *gb_string_new(float sample_rate, unsigned int seed);
void gb_string_free(GbString *s);

// Clears the string and sets its sample rate.
void gb_string_init(GbString *s, float sample_rate, unsigned int seed);

// Plucks/strikes the string for a new note at `hz`, `velocity` 1-127, fretted so the vibrating
// length is `len_frac` of the open string, on a string of thickness `gauge` (0..1).
void gb_string_note_on(GbString *s, const GbStringParams *sp, float hz, int velocity, float len_frac, float gauge);

// The same string moves to a new fret while sounding: `event` 1 = hammer-on, 2 = pull-off,
// 0 = just change pitch (a slide/glide target is the caller's business).
void gb_string_legato(GbString *s, const GbStringParams *sp, float hz, int velocity, float len_frac, int event);

// Another note took this string: it is stopped quickly (a fretting finger).
void gb_string_choke(GbString *s);

// One output sample at the current pitch `hz`. `released`: the note is off (the damper).
// `mute_ext` 0..1 adds to the Mute control live. Writes a stereo pair to out_l/out_r and returns mono.
float gb_string_process(GbString *s, const GbStringParams *sp, float hz, bool released, float mute_ext,
                        float *out_l, float *out_r);

// How far the fretting hand bends the string up (semitones): its tension, not its pitch.
void gb_string_set_bend(GbString *s, float semis);

// True once a string has fallen silent (nothing to render until the next note).
bool gb_string_is_silent(const GbString *s);

// The loop's current delay in samples (the first polarization's): for tests.
float gb_string_loop_delay(const GbString *s);

#endif // GB_STRING_H
