// gb_params.c -- the parameter table (see gb_params.h). Ids are stable: append new parameters
// with new ids, never renumber or reuse one.
#include "instrument/gb_params.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define GB_STATE_HEADER "GatorBass 1"

static const char *const EXCITERS[] = { "Pluck", "Pick", "Hammer", "Noise", "Bow", "Slap", "Pop" };
static const char *const PICKUP_TYPES[] = { "Displacement", "Magnetic" };
static const char *const STRING_TYPES[] = { "Roundwound", "Halfwound", "Flatwound", "Nylon" };
static const char *const STRING_SETS[] = { "Bass 4 (EADG)", "Bass 5 (BEADG)", "Bass 6 (BEADGC)", "Guitar (EADGBE)" };
static const char *const STRING_PICKS[] = { "Auto", "1", "2", "3", "4", "5", "6" };
static const char *const PLAY_MODES[] = { "Poly", "Mono" };
static const char *const LEGATO_MODES[] = { "Hammer-on", "Slide", "Re-pluck" };
static const char *const VIB_MODES[] = { "Off", "Sharp", "Centered" };
static const char *const OFF_ON[] = { "Off", "On" };
static const char *const MIDI_MODES[] = { "Omni", "Channel per String" };
static const char *const MIDI_ORDERS[] = { "Lowest string first", "Highest string first" };
static const char *const TUNINGS[] = { "Standard", "Drop", "Half Down", "Whole Down", "Custom" };

#define S(field) offsetof(GbParams, str) + offsetof(GbStringParams, field)
#define I(field) offsetof(GbParams, field)

const GbParamInfo GB_PARAMS[] = {
    // id, key, name, group, min, max, default, stepped, format, choices, offset
    {  1, "exciter",        "Exciter",        "Excitation", 0, 6, 0, true,  GB_FMT_CHOICE, EXCITERS, S(exciter) },
    {  2, "exc_hardness",   "Hardness",       "Excitation", 0, 100, 55, false, GB_FMT_NUMBER, NULL, S(exc_hardness) },
    {  3, "exc_bright",     "Brightness",     "Excitation", 0, 100, 55, false, GB_FMT_NUMBER, NULL, S(exc_bright) },
    {  4, "exc_vel_bright", "Velocity > Brightness", "Excitation", 0, 100, 50, false, GB_FMT_NUMBER, NULL, S(exc_vel_bright) },
    {  5, "exc_noise",      "Attack Noise",   "Excitation", 0, 100, 8, false, GB_FMT_NUMBER, NULL, S(exc_noise) },
    {  6, "pluck_pos",      "Plucking Position", "Excitation", 1, 50, 14, false, GB_FMT_PERCENT, NULL, S(pluck_pos) },
    {  7, "bow_pressure",   "Bow Pressure",   "Excitation", 0, 100, 50, false, GB_FMT_NUMBER, NULL, S(bow_pressure) },
    {  8, "bow_speed",      "Bow Speed",      "Excitation", 0, 100, 50, false, GB_FMT_NUMBER, NULL, S(bow_speed) },

    { 10, "decay",          "Decay",          "String", 0.05f, 30, 9, false, GB_FMT_SECONDS, NULL, S(decay) },
    { 11, "damping",        "Damping",        "String", 0, 100, 45, false, GB_FMT_NUMBER, NULL, S(damping) },
    { 12, "decay_keytrack", "Decay Key Track", "String", 0, 100, 40, false, GB_FMT_NUMBER, NULL, S(decay_keytrack) },
    { 13, "release",        "Release",        "String", 0.01f, 10, 0.08f, false, GB_FMT_SECONDS, NULL, S(release) },
    { 14, "stiffness",      "Stiffness",      "String", 0, 100, 25, false, GB_FMT_NUMBER, NULL, S(stiffness) },
    { 15, "nonlinear",      "Tension",        "String", 0, 100, 20, false, GB_FMT_NUMBER, NULL, S(nonlinear) },
    { 16, "string_type",    "String Type",    "String", 0, 3, 0, true,  GB_FMT_CHOICE, STRING_TYPES, S(string_type) },
    { 17, "string_age",     "String Age",     "String", 0, 100, 0, false, GB_FMT_NUMBER, NULL, S(string_age) },

    { 20, "pickup_type",    "Pickup Type",    "Pickups", 0, 1, 1, true,  GB_FMT_CHOICE, PICKUP_TYPES, S(pickup_type) },
    { 21, "pickup_pos",     "Bridge Pickup",  "Pickups", 1, 50, 8, false, GB_FMT_PERCENT, NULL, S(pickup_pos) },
    { 22, "pickup2_pos",    "Neck Pickup",    "Pickups", 1, 50, 22, false, GB_FMT_PERCENT, NULL, S(pickup2_pos) },
    { 23, "pickup_mix",     "Pickup Blend",   "Pickups", 0, 100, 50, false, GB_FMT_NUMBER, NULL, S(pickup_mix) },
    { 24, "pickup_res",     "Pickup Resonance", "Pickups", 500, 8000, 3000, false, GB_FMT_HZ, NULL, S(pickup_res) },
    { 25, "pickup_q",       "Resonance Peak", "Pickups", 0, 100, 35, false, GB_FMT_NUMBER, NULL, S(pickup_q) },

    { 30, "mute",           "Palm Mute",      "Muting", 0, 100, 0, false, GB_FMT_NUMBER, NULL, S(mute) },
    { 31, "mute_src",       "Mute Source",    "Muting", -1, 128, -1, true, GB_FMT_SOURCE, NULL, I(mute_src) },

    { 40, "harmonic_node",  "Harmonic",       "Touch", 0, 9, 0, true, GB_FMT_NODE, NULL, S(harmonic_node) },
    { 41, "harmonic_amt",   "Harmonic Touch", "Touch", 0, 100, 50, false, GB_FMT_NUMBER, NULL, S(harmonic_amt) },
    { 42, "buzz",           "Fret Buzz",      "Touch", 0, 100, 0, false, GB_FMT_NUMBER, NULL, S(buzz) },

    { 50, "pol_detune",     "Polarization Detune", "Character", 0, 20, 0.6f, false, GB_FMT_CENTS, NULL, S(pol_detune) },
    { 51, "pol_coupling",   "Polarization Coupling", "Character", 0, 100, 4, false, GB_FMT_NUMBER, NULL, S(pol_coupling) },
    { 52, "pol_width",      "Stereo Width",   "Character", 0, 100, 0, false, GB_FMT_NUMBER, NULL, S(pol_width) },
    { 53, "body",           "Body",           "Character", 0, 100, 0, false, GB_FMT_NUMBER, NULL, S(body) },
    { 54, "body_size",      "Body Size",      "Character", 0, 100, 50, false, GB_FMT_NUMBER, NULL, S(body_size) },

    { 60, "string_set",     "String Set",     "Instrument", 0, 3, 0, true, GB_FMT_CHOICE, STRING_SETS, I(string_set) },
    { 61, "string_pick",    "String",         "Instrument", 0, 6, 0, true, GB_FMT_CHOICE, STRING_PICKS, I(string_pick) },
    { 62, "play_mode",      "Play Mode",      "Instrument", 0, 1, 1, true, GB_FMT_CHOICE, PLAY_MODES, I(play_mode) },
    { 63, "legato_mode",    "Legato",         "Instrument", 0, 2, 0, true, GB_FMT_CHOICE, LEGATO_MODES, I(legato_mode) },
    { 64, "legato_amt",     "Hammer-on Tap",  "Instrument", 0, 100, 50, false, GB_FMT_NUMBER, NULL, S(legato_amt) },
    { 65, "slide_time",     "Slide Time",     "Instrument", 10, 1000, 120, false, GB_FMT_MS, NULL, I(slide_time) },
    { 66, "bend_range",     "Bend Range",     "Instrument", 0, 48, 2, true, GB_FMT_SEMI, NULL, I(bend_range) },
    { 67, "tune",           "Tune",           "Instrument", -100, 100, 0, false, GB_FMT_CENTS, NULL, I(tune) },
    { 68, "volume",         "Volume",         "Instrument", -60, 12, 0, false, GB_FMT_DB, NULL, I(volume) },

    { 70, "tuning",         "Tuning",         "Tuning", 0, 4, 0, true, GB_FMT_CHOICE, TUNINGS, I(tuning) },
    { 71, "string1_note",   "String 1 (lowest)", "Tuning", 0, 127, 28, true, GB_FMT_NOTE, NULL, I(string_note[0]) },
    { 72, "string2_note",   "String 2",       "Tuning", 0, 127, 33, true, GB_FMT_NOTE, NULL, I(string_note[1]) },
    { 73, "string3_note",   "String 3",       "Tuning", 0, 127, 38, true, GB_FMT_NOTE, NULL, I(string_note[2]) },
    { 74, "string4_note",   "String 4",       "Tuning", 0, 127, 43, true, GB_FMT_NOTE, NULL, I(string_note[3]) },
    { 75, "string5_note",   "String 5",       "Tuning", 0, 127, 48, true, GB_FMT_NOTE, NULL, I(string_note[4]) },
    { 76, "string6_note",   "String 6",       "Tuning", 0, 127, 53, true, GB_FMT_NOTE, NULL, I(string_note[5]) },

    { 80, "vib_mode",       "Vibrato",        "Vibrato", 0, 2, 1, true, GB_FMT_CHOICE, VIB_MODES, I(vib_mode) },
    { 81, "vib_rate",       "Vibrato Rate",   "Vibrato", 0.5f, 12, 5.5f, false, GB_FMT_HZ, NULL, I(vib_rate) },
    { 82, "vib_depth",      "Vibrato Depth",  "Vibrato", 0, 200, 40, false, GB_FMT_CENTS, NULL, I(vib_depth) },
    { 83, "vib_amount",     "Vibrato Amount", "Vibrato", 0, 100, 0, false, GB_FMT_PERCENT, NULL, I(vib_amount) },
    { 84, "vib_src",        "Vibrato Source", "Vibrato", -1, 128, 1, true, GB_FMT_SOURCE, NULL, I(vib_src) },
    { 85, "vib_delay",      "Vibrato Delay",  "Vibrato", 0, 2000, 0, false, GB_FMT_MS, NULL, I(vib_delay) },
    { 86, "vib_fade",       "Vibrato Fade-in", "Vibrato", 0, 2000, 150, false, GB_FMT_MS, NULL, I(vib_fade) },
    { 87, "vib_humanize",   "Vibrato Humanize", "Vibrato", 0, 100, 30, false, GB_FMT_NUMBER, NULL, I(vib_humanize) },

    { 90, "midi_mode",      "MIDI Mode",      "MIDI", 0, 1, 0, true, GB_FMT_CHOICE, MIDI_MODES, I(midi_mode) },
    { 91, "midi_base_ch",   "First String Channel", "MIDI", 1, 16, 1, true, GB_FMT_NUMBER, NULL, I(midi_base_ch) },
    { 100, "ks_on",         "Keyswitches",    "Articulation", 0, 1, 1, true, GB_FMT_CHOICE, OFF_ON, I(ks_on) },
    { 101, "ks_base",       "Keyswitch Start", "Articulation", 0, 120, 12, true, GB_FMT_NOTE, NULL, I(ks_base) },
    { 102, "pop_vel",       "Slap to Pop Velocity", "Articulation", 1, 128, 128, true, GB_FMT_NUMBER, NULL, I(pop_vel) },
    { 103, "ghost_vel",     "Ghost Note Velocity", "Articulation", 0, 127, 0, true, GB_FMT_NUMBER, NULL, I(ghost_vel) },
    { 110, "tone",          "Tone",           "Tone", 0, 100, 100, false, GB_FMT_NUMBER, NULL, I(tone) },
    { 111, "preamp",        "Active Preamp",  "Tone", 0, 1, 0, true, GB_FMT_CHOICE, OFF_ON, I(preamp) },
    { 112, "eq_bass",       "Bass",           "Tone", -15, 15, 0, false, GB_FMT_DB, NULL, I(eq_bass) },
    { 113, "eq_mid",        "Mid",            "Tone", -15, 15, 0, false, GB_FMT_DB, NULL, I(eq_mid) },
    { 114, "eq_mid_freq",   "Mid Frequency",  "Tone", 200, 2000, 500, false, GB_FMT_HZ, NULL, I(eq_mid_freq) },
    { 115, "eq_treble",     "Treble",         "Tone", -15, 15, 0, false, GB_FMT_DB, NULL, I(eq_treble) },
    { 120, "squeak",        "Fret Squeak",    "Noises", 0, 100, 35, false, GB_FMT_NUMBER, NULL, I(squeak) },
    { 121, "finger_noise",  "Finger Noise",   "Noises", 0, 100, 35, false, GB_FMT_NUMBER, NULL, I(finger_noise) },
    { 122, "sympathetic",   "Sympathetic",    "Noises", 0, 100, 20, false, GB_FMT_NUMBER, NULL, I(sympathetic) },
    { 92, "midi_order",     "Channel Order",  "MIDI", 0, 1, 1, true, GB_FMT_CHOICE, MIDI_ORDERS, I(midi_order) },
};
const int GB_PARAM_COUNT = (int)(sizeof GB_PARAMS / sizeof GB_PARAMS[0]);

// Reserved table rows (key but no name) are skipped by everything below.
static bool live(const GbParamInfo *p) { return p->name != NULL; }

const GbParamInfo *gb_param_by_id(unsigned int id) {
    for (int i = 0; i < GB_PARAM_COUNT; i++) if (GB_PARAMS[i].id == id && live(&GB_PARAMS[i])) return &GB_PARAMS[i];
    return NULL;
}
const GbParamInfo *gb_param_by_key(const char *key) {
    for (int i = 0; i < GB_PARAM_COUNT; i++) if (live(&GB_PARAMS[i]) && strcmp(GB_PARAMS[i].key, key) == 0) return &GB_PARAMS[i];
    return NULL;
}
float *gb_param_ptr(GbParams *p, const GbParamInfo *info) { return (float *)((char *)p + info->offset); }

void gb_param_set(GbParams *p, const GbParamInfo *info, float value) {
    if (!isfinite(value)) value = info->def;
    if (value < info->min) value = info->min;
    if (value > info->max) value = info->max;
    if (info->stepped) value = roundf(value);
    *gb_param_ptr(p, info) = value;
}

void gb_params_default(GbParams *p) {
    memset(p, 0, sizeof(*p));
    gb_string_default_params(&p->str);
    for (int i = 0; i < GB_PARAM_COUNT; i++) if (live(&GB_PARAMS[i])) gb_param_set(p, &GB_PARAMS[i], GB_PARAMS[i].def);
}

bool gb_param_set_key(GbParams *p, const char *key, float value) {
    const GbParamInfo *info = gb_param_by_key(key);
    if (!info) return false;
    gb_param_set(p, info, value);
    return true;
}

void gb_param_format(const GbParamInfo *info, float v, char *buf, size_t n) {
    switch (info->fmt) {
        case GB_FMT_PERCENT: snprintf(buf, n, "%d%%", (int)lroundf(v)); break;
        case GB_FMT_SECONDS: if (v < 1.0f) snprintf(buf, n, "%d ms", (int)lroundf(v * 1000.0f)); else snprintf(buf, n, "%.2f s", v); break;
        case GB_FMT_MS: snprintf(buf, n, "%d ms", (int)lroundf(v)); break;
        case GB_FMT_HZ: if (v >= 1000.0f) snprintf(buf, n, "%.2f kHz", v / 1000.0f); else if (v < 20.0f) snprintf(buf, n, "%.1f Hz", v); else snprintf(buf, n, "%d Hz", (int)lroundf(v)); break;
        case GB_FMT_CENTS: snprintf(buf, n, "%+.1f c", v); break;
        case GB_FMT_DB: snprintf(buf, n, "%+.1f dB", v); break;
        case GB_FMT_SEMI: snprintf(buf, n, "%d st", (int)lroundf(v)); break;
        case GB_FMT_CHOICE: {
            int i = (int)lroundf(v - info->min), count = (int)(info->max - info->min) + 1;
            snprintf(buf, n, "%s", info->choices[i < 0 ? 0 : (i >= count ? count - 1 : i)]);
            break;
        }
        case GB_FMT_NODE: { int node = (int)lroundf(v); if (node < 2) snprintf(buf, n, "Off"); else snprintf(buf, n, "1/%d", node); break; }
        case GB_FMT_SOURCE: {
            int c = (int)lroundf(v);
            if (c < 0) snprintf(buf, n, "Off");
            else if (c == 128) snprintf(buf, n, "Aftertouch");
            else if (c == 1) snprintf(buf, n, "Mod Wheel");
            else if (c == 2) snprintf(buf, n, "Breath");
            else if (c == 4) snprintf(buf, n, "Foot");
            else if (c == 11) snprintf(buf, n, "Expression");
            else snprintf(buf, n, "CC %d", c);
            break;
        }
        case GB_FMT_NOTE: {
            static const char *const NAMES[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            int note = (int)lroundf(v);
            snprintf(buf, n, "%s%d", NAMES[((note % 12) + 12) % 12], note / 12 - 1);
            break;
        }
        default: snprintf(buf, n, "%.1f", v); break;
    }
}

// "E1", "F#2", "Bb0", "c4" -> MIDI note (60 = C4). Returns false if `t` isn't a note name.
static bool parse_note_name(const char *t, float *out) {
    static const int BASE[7] = { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    char c = t[0];
    if (c >= 'a' && c <= 'g') c = (char)(c - 32);
    if (c < 'A' || c > 'G') return false;
    int note = BASE[c - 'A'];
    t++;
    if (*t == '#') { note++; t++; } else if (*t == 'b') { note--; t++; }
    char *end; long oct = strtol(t, &end, 10);
    if (end == t || *end != '\0') return false;
    *out = (float)((oct + 1) * 12 + note);
    return true;
}

bool gb_param_parse(const GbParamInfo *info, const char *text, float *out) {
    while (*text == ' ') text++;
    if (info->fmt == GB_FMT_NOTE && parse_note_name(text, out)) return true;
    if (info->fmt == GB_FMT_CHOICE) {
        int count = (int)(info->max - info->min) + 1;
        for (int i = 0; i < count; i++) if (strncasecmp(text, info->choices[i], strlen(text)) == 0 && text[0]) { *out = info->min + (float)i; return true; }
    }
    if (info->fmt == GB_FMT_SOURCE || info->fmt == GB_FMT_NODE) {
        if (strcasecmp(text, "off") == 0) { *out = info->fmt == GB_FMT_SOURCE ? -1.0f : 0.0f; return true; }
        if (info->fmt == GB_FMT_SOURCE && strncasecmp(text, "after", 5) == 0) { *out = 128.0f; return true; }
        if (info->fmt == GB_FMT_SOURCE && strncasecmp(text, "cc", 2) == 0) text += 2;
        if (info->fmt == GB_FMT_NODE && strncmp(text, "1/", 2) == 0) text += 2;
    }
    char *end = NULL;
    float v = strtof(text, &end);
    if (end == text) return false;
    while (*end == ' ') end++;
    if (info->fmt == GB_FMT_SECONDS && strncasecmp(end, "ms", 2) == 0) v /= 1000.0f;
    if (info->fmt == GB_FMT_HZ && (*end == 'k' || *end == 'K')) v *= 1000.0f;
    *out = v;
    return true;
}

size_t gb_params_save(const GbParams *p, char *buf, size_t n) {
    size_t len = 0;
    int w = snprintf(buf, n, "%s\n", GB_STATE_HEADER);
    len += (size_t)(w > 0 ? w : 0);
    for (int i = 0; i < GB_PARAM_COUNT; i++) {
        if (!live(&GB_PARAMS[i])) continue;
        float v = *(const float *)((const char *)p + GB_PARAMS[i].offset);
        w = snprintf(len < n ? buf + len : NULL, len < n ? n - len : 0, "%s=%.9g\n", GB_PARAMS[i].key, (double)v);
        len += (size_t)(w > 0 ? w : 0);
    }
    return len;
}

bool gb_params_load(GbParams *p, const char *text) {
    if (strncmp(text, "GatorBass ", 10) != 0) return false;
    GbParams loaded;
    gb_params_default(&loaded);
    const char *line = strchr(text, '\n');
    while (line && *line) {
        line++;
        const char *eol = strchr(line, '\n');
        size_t len = eol ? (size_t)(eol - line) : strlen(line);
        char tmp[160];
        if (len > 0 && len < sizeof tmp) {
            memcpy(tmp, line, len); tmp[len] = '\0';
            char *eq = strchr(tmp, '=');
            if (eq) { *eq = '\0'; gb_param_set_key(&loaded, tmp, strtof(eq + 1, NULL)); }
        }
        line = eol;
    }
    *p = loaded;
    return true;
}
