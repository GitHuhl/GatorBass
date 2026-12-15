// gb_params.h -- every GatorBass parameter in one table: its stable id, its key (for state files
// and --set), its display name and group, its range and default, and how its value reads. The
// CLAP plugin, the standalone and saved state all go through this table, so they can't disagree.
// C interface to the Rust table (rust/gatorbass-dsp/src/params.rs): GbParams and GbParamInfo
// must stay identical to the Rust Params and ffi::CParamInfo.
#ifndef GB_PARAMS_H
#define GB_PARAMS_H

#include <stdbool.h>
#include <stddef.h>
#include "engine/gb_string.h"

typedef enum { GB_SET_BASS4 = 0, GB_SET_BASS5, GB_SET_BASS6, GB_SET_GUITAR6, GB_SET_COUNT } GbStringSet;
typedef enum { GB_PLAY_POLY = 0, GB_PLAY_MONO, GB_PLAY_COUNT } GbPlayMode;
typedef enum { GB_LEGATO_HAMMER = 0, GB_LEGATO_SLIDE, GB_LEGATO_REPLUCK, GB_LEGATO_COUNT } GbLegatoMode;
typedef enum { GB_MIDI_OMNI = 0, GB_MIDI_PER_STRING, GB_MIDI_MODE_COUNT } GbMidiMode;
typedef enum { GB_ORDER_LOW_FIRST = 0, GB_ORDER_HIGH_FIRST } GbChannelOrder;
typedef enum { GB_ART_NORMAL = 0, GB_ART_FINGER, GB_ART_PICK, GB_ART_SLAP, GB_ART_POP, GB_ART_MUTED, GB_ART_HARMONIC, GB_ART_DEAD, GB_ART_COUNT } GbArticulation;
typedef enum { GB_VIB_OFF = 0, GB_VIB_SHARP, GB_VIB_CENTERED, GB_VIB_COUNT } GbVibratoMode;
typedef enum { GB_TUNING_STANDARD = 0, GB_TUNING_DROP, GB_TUNING_HALF_DOWN, GB_TUNING_WHOLE_DOWN, GB_TUNING_CUSTOM, GB_TUNING_COUNT } GbTuning;

// Everything a GatorBass patch is.
typedef struct {
    GbStringParams str;   // the strings' sound (shared by every string of the instrument)
    float string_set;     // GbStringSet
    float string_pick;    // 0 = Auto (lowest fret on a free string), 1-6 = play on that string (1 = lowest)
    float play_mode;      // GbPlayMode: Poly (every string rings) or Mono (one line, with legato)
    float legato_mode;    // GbLegatoMode: what an overlapping note does in Mono
    float slide_time;     // 10-1000 ms: Slide legato's glide time
    float bend_range;     // 0-12 semitones
    float tune;           // -100..100 cents
    float mute_src;       // -1 = none, 0-127 = MIDI CC number, 128 = channel aftertouch: adds to Mute live
    float volume;         // -60..+12 dB
    float tuning;         // GbTuning: Standard / Drop / Half Down / Whole Down for the String Set, or Custom
    float string_note[6]; // Custom tuning: each string's open note (MIDI), string 1 = lowest
    // Vibrato (per string, from its note-on)
    float vib_mode;       // GbVibratoMode: Off, Sharp (a fretting finger: only ever raises the pitch), Centered
    float vib_rate;       // 0.5-12 Hz
    float vib_depth;      // 0-200 cents at full amount
    float vib_amount;     // 0-100 %: always applied
    float vib_src;        // -1 none, 0-127 CC, 128 aftertouch: adds to Amount live (default: mod wheel)
    float vib_delay;      // 0-2000 ms after the note starts
    float vib_fade;       // 0-2000 ms fade-in after the delay
    float vib_humanize;   // 0-100: cycle-to-cycle variation of rate and depth
    // MIDI
    float midi_mode;      // GbMidiMode: Omni (the default: channels are ignored), or Channel per String
                          //     -- opt-in, only for MIDI guitars/basses that send each string on its own channel
    float midi_base_ch;   // 1-16: the channel of the first string
    float midi_order;     // GbChannelOrder: is the first string the lowest or the highest?
    // Articulations
    float ks_on;          // 0/1: keyswitches (GB_ART_COUNT keys from ks_base select a GbArticulation, latching)
    float ks_base;        // MIDI note of the first keyswitch (Normal); default C0, below a 5-string's low B
    float pop_vel;        // 1-128: a Slap at or above this velocity becomes a Pop (128 = off)
    float ghost_vel;      // 0-127: notes at or below this velocity are dead (ghost) notes (0 = off)
    // Tone (on the instrument itself)
    float tone;           // 0-100: passive tone knob (100 = fully open)
    float preamp;         // 0/1: active preamp in
    float eq_bass;        // -15..15 dB, shelf at 80 Hz
    float eq_mid;         // -15..15 dB, peak at eq_mid_freq
    float eq_mid_freq;    // 200-2000 Hz
    float eq_treble;      // -15..15 dB, shelf at 4 kHz
    // Playing noises
    float squeak;         // 0-100: fret squeak (slides, position shifts on wound strings)
    float finger_noise;   // 0-100: fretting finger lifting off, strings being stopped
    float sympathetic;    // 0-100: open strings ringing along with the notes played
    float humanize;       // 0-100: each note's pluck varies a little (position, force, tone)
} GbParams;

typedef enum {
    GB_FMT_NUMBER,   // plain number
    GB_FMT_PERCENT,  // "18%"
    GB_FMT_SECONDS,  // "250 ms" / "4.00 s"
    GB_FMT_MS,       // "120 ms"
    GB_FMT_HZ,       // "3.5 kHz"
    GB_FMT_CENTS,    // "+1.5 c"
    GB_FMT_DB,       // "-6.0 dB"
    GB_FMT_SEMI,     // "2 st"
    GB_FMT_CHOICE,   // one of `choices`
    GB_FMT_NODE,     // "Off" / "1/3"
    GB_FMT_SOURCE,   // "Off" / "CC 7" / "Mod Wheel" / "Aftertouch"
    GB_FMT_NOTE,     // "E1" (MIDI note, 60 = C4)
} GbParamFmt;

typedef struct {
    unsigned int id;          // stable across versions (CLAP param id, state key fallback)
    const char *key;          // stable machine name ("decay", "pickup_mix", ...)
    const char *name;         // display name
    const char *group;        // display group ("String", "Pickups", ...)
    float min, max, def;
    bool stepped;             // integer steps (choices, counts)
    GbParamFmt fmt;
    const char *const *choices; // GB_FMT_CHOICE labels, (max - min + 1) of them
    size_t offset;            // into GbParams
} GbParamInfo;

// The table lives in the Rust DSP (rust/gatorbass-dsp/src/params.rs).
const GbParamInfo *gb_params_table(void);
int gb_params_count(void);
#define GB_PARAMS (gb_params_table())
#define GB_PARAM_COUNT (gb_params_count())

const GbParamInfo *gb_param_by_id(unsigned int id);
const GbParamInfo *gb_param_by_key(const char *key);
float *gb_param_ptr(GbParams *p, const GbParamInfo *info);
void gb_params_default(GbParams *p);
// Sets a parameter, clamped (and rounded when stepped). Returns false for an unknown key.
bool gb_param_set_key(GbParams *p, const char *key, float value);
void gb_param_set(GbParams *p, const GbParamInfo *info, float value);
// Formats a value for display ("18%", "Slap", ...).
void gb_param_format(const GbParamInfo *info, float value, char *buf, size_t n);
// Parses display text back into a value (a choice label, or a number with or without its unit).
bool gb_param_parse(const GbParamInfo *info, const char *text, float *out);

// State: "key=value" lines, one per parameter, under a "GatorBass <version>" header line. Unknown
// keys are ignored and missing ones keep their defaults, so state survives added parameters.
// Returns the bytes written (excluding the NUL), or what it would need if `n` is too small.
size_t gb_params_save(const GbParams *p, char *buf, size_t n);
bool gb_params_load(GbParams *p, const char *text);

#endif // GB_PARAMS_H
