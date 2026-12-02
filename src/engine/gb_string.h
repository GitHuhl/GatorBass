// gb_string.h -- GatorBass's string: a physically modelled string (dual-polarization digital
// waveguide) with physical exciters, magnetic pickups, a palm mute and fretted legato.
// One GbString is one physical string of the instrument. See gb_string.c for the model.
//
// Everything here runs on the audio thread with no allocation; a GbString is plain data
// (about 200 KB, mostly its delay lines), so keep it off the stack.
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
    float pickup_type;    // 0 = displacement (ideal point sensor), 1 = magnetic (velocity, coil resonance)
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
} GbStringParams;

void gb_string_default_params(GbStringParams *sp);

#define GB_LINE_LEN    8192 // power of two: lowest note ~12 Hz at 96 kHz
#define GB_LINE_MASK   (GB_LINE_LEN - 1)
#define GB_DISP_STAGES 4
#define GB_BODY_MODES  3

typedef struct {
    float line[GB_LINE_LEN];      // the loop: one round trip nut -> bridge -> nut
    float d_cur, d_target;        // the loop's line delay (samples, fractional), recomputed every sample
    float d_offset;               // the loss + stiffness filters' delay at the fundamental (control rate)
    float pitch_k;                // fundamental / requested hz: tension modulation and detune (control rate)
    int ni;                       // floor(d_target): the usable length for positions along the string
    float disp_c, disp_x1[GB_DISP_STAGES], disp_y1[GB_DISP_STAGES];      // stiffness allpasses
    float loss_g, loss_a, loss_y1;                                       // frequency-dependent loss
} GbStringPol;

typedef struct {
    float sr;                     // sample rate (Hz)
    float k48;                    // 48000 / sr: per-sample amounts tuned at 48 kHz scale by this
    bool sounding;                // excited since the last silence
    int w;                        // shared write index of both polarizations' lines
    GbStringPol pol[2];           // two transverse polarizations
    bool pol2_on;
    float half_len;               // loop delay / 2 (samples): positions along the string map to ages
    float f0;                     // current fundamental (Hz), after tension modulation
    float tension_mult;           // pitch factor from tension modulation (control rate)
    float rot_c, rot_s;           // polarization coupling rotation
    bool cache_valid; float cache_f, cache_rel; GbStringParams cache_sp; // last design inputs
    int ctl_count;                // samples until the next coefficient update
    float rel_mix;                // 0 held .. 1 released (smoothed)
    float energy;                 // smoothed displacement power (tension modulation)
    float vel01;
    int exc_type, exc_t, exc_len;
    float exc_amp, exc_lp, exc_lp_a, exc_env, exc_decay;
    float hammer_pos, hammer_vel, hammer_m_inv, hammer_k; bool hammer_on;
    float bow_env;
    unsigned int rng;
    float body_b0[GB_BODY_MODES], body_a1[GB_BODY_MODES], body_a2[GB_BODY_MODES];
    float body_x1[GB_BODY_MODES], body_x2[GB_BODY_MODES], body_y1[GB_BODY_MODES], body_y2[GB_BODY_MODES];
    float dc_x1, dc_y1, dc_x1b, dc_y1b;
    float mute_cur;               // smoothed effective mute 0..1
    int tap_t, tap_len; float tap_amp; // hammer-on fingertip tap in progress
    float snap_env, snap_decay;   // slap/pop: fret rattle right after the hit (1 -> 0)
    bool choked;                  // another note took this string: mute it out
    float len_frac, gauge;        // vibrating length (1 = open string) and thickness (0 thin .. 1 thick)
    float pk_prev[2][2];          // magnetic pickups: previous aperture displacement [pickup][pol]
    float pk_b0, pk_b1, pk_b2, pk_a1, pk_a2; // magnetic pickup resonance
    float pk_x1[2], pk_x2[2], pk_y1[2], pk_y2[2];
    float silence;                // samples of near-silence (for gb_string_is_silent)
    float scratch[GB_LINE_LEN];   // note-on pluck shape
} GbString;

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

// One output sample at the current pitch `hz` (pitch bend, vibrato, slides are just changes to
// hz). `released`: the note is off (the damper). `mute_ext` 0..1 adds to the Mute control live.
// Writes a stereo pair to out_l/out_r and returns mono.
float gb_string_process(GbString *s, const GbStringParams *sp, float hz, bool released, float mute_ext,
                        float *out_l, float *out_r);

// True once a string has fallen silent (nothing to render until the next note).
bool gb_string_is_silent(const GbString *s);

#endif // GB_STRING_H
