// gb_instrument.c -- the instrument layer (see gb_instrument.h).
//
// Each physical string of the chosen set is one GbString. A note goes to a string and fret like a
// player would put it: the forced String if it reaches the note, else the lowest fret on a string
// that isn't already holding a key (so a chord or double-stop spreads over strings), else the
// lowest fret on any string. One string plays one note: a new note on a sounding string replaces
// it (the engine damps what was ringing as it re-plucks). In Mono, the line stays on its string
// while it can -- a new overlapping note is a hammer-on (or pull-off, going down), a slide or a
// re-pluck there -- and every other string is stopped, as a bassist mutes the strings not played.
#include "instrument/gb_instrument.h"

#include <math.h>
#include <string.h>

#define GB_MAX_FRET 24
#define GB_HEADROOM 0.35f // 0 dB Volume: a hard single note peaks well under full scale

static const int OPEN[GB_SET_COUNT][GB_MAX_STRINGS] = {
    { 28, 33, 38, 43 },          // Bass 4: E A D G
    { 23, 28, 33, 38, 43 },      // Bass 5: B E A D G
    { 23, 28, 33, 38, 43, 48 },  // Bass 6: B E A D G C
    { 40, 45, 50, 55, 59, 64 },  // Guitar: E A D G B E
};
static const int COUNT[GB_SET_COUNT] = { 4, 5, 6, 6 };

static int set_of(const GbInstrument *inst) {
    int set = (int)lroundf(inst->p.string_set);
    return set < 0 ? 0 : (set >= GB_SET_COUNT ? GB_SET_COUNT - 1 : set);
}

// The open note of string `str` (0 = lowest) under the current String Set and Tuning: the set's
// standard tuning, or Drop (lowest string a whole step down), Half/Whole Down (every string down
// a semitone/tone), or Custom (each string's own note).
static int open_note(const GbInstrument *inst, int str) {
    int set = set_of(inst);
    int tuning = (int)lroundf(inst->p.tuning);
    if (tuning == GB_TUNING_CUSTOM) return (int)lroundf(inst->p.string_note[str]);
    int n = OPEN[set][str];
    if (tuning == GB_TUNING_DROP && str == 0) n -= 2;
    else if (tuning == GB_TUNING_HALF_DOWN) n -= 1;
    else if (tuning == GB_TUNING_WHOLE_DOWN) n -= 2;
    return n;
}
static float note_hz(int note) { return 440.0f * exp2f(((float)note - 69.0f) / 12.0f); }

static bool reaches(const GbInstrument *inst, int str, int note) {
    int open = open_note(inst, str);
    return note >= open && note - open <= GB_MAX_FRET;
}

int gb_inst_place(const GbInstrument *inst, int note, int *fret) {
    int n = COUNT[set_of(inst)];
    int str = -1;
    int pick = (int)lroundf(inst->p.string_pick);
    if (pick >= 1 && pick <= n && reaches(inst, pick - 1, note)) str = pick - 1;
    for (int pass = 0; pass < 2 && str < 0; pass++) {
        int best_fret = 1000;
        for (int i = 0; i < n; i++) {
            if (!reaches(inst, i, note)) continue;
            if (pass == 0 && inst->s[i].key_down) continue; // first look for a free string
            int f = note - open_note(inst, i);
            if (f < best_fret) { best_fret = f; str = i; }
        }
    }
    if (str < 0) { // out of range: the lowest-tuned string (open) if below everything, else the highest
        int lo = 0, hi = 0;
        for (int i = 1; i < n; i++) { if (open_note(inst, i) < open_note(inst, lo)) lo = i; if (open_note(inst, i) > open_note(inst, hi)) hi = i; }
        str = (note < open_note(inst, lo)) ? lo : hi;
    }
    if (fret) { int f = note - open_note(inst, str); *fret = f < 0 ? 0 : f; }
    return str;
}

static float len_frac_for(const GbInstrument *inst, int str, int note) {
    int f = note - open_note(inst, str);
    if (f < 0) f = 0;
    return exp2f(-(float)f / 12.0f);
}
// A string's thickness follows its open pitch (lower = thicker), so a detuned string behaves like
// the heavier string it really is: 1 at B0, ~0.84 at E1, ~0.4 at G2, 0 at a guitar's high E.
static float gauge_of(const GbInstrument *inst, int str) {
    float g = (55.0f - (float)open_note(inst, str)) / 32.0f;
    return g < 0.0f ? 0.0f : (g > 1.0f ? 1.0f : g);
}

// Sympathetic resonance. Each string of the set that isn't sounding is an open string, free to
// ring: a comb loop at its open pitch (with a one-pole loss: ~4 s at the fundamental, the highs
// shorter) driven by the bridge signal of the strings that are. It only builds up where a played
// note shares partials with an open string -- an A rings the open A and E, not the B.
static void sympathetic(GbInstrument *inst, const float *drive, int n, float *out_l, float *out_r, float amt) {
    float D[GB_MAX_STRINGS], fb[GB_MAX_STRINGS]; bool on[GB_MAX_STRINGS];
    for (int i = 0; i < GB_MAX_STRINGS; i++) {
        on[i] = i < inst->nstrings && gb_string_is_silent(&inst->s[i].str);
        if (!on[i]) { inst->sym_lp[i] = 0.0f; continue; }
        float hz = 440.0f * exp2f(((float)open_note(inst, i) - 69.0f) / 12.0f);
        D[i] = fminf((float)(GB_SYM_LEN - 4), inst->sr / hz - 0.5f); // the loss filter's half sample
        fb[i] = powf(10.0f, -3.0f / (4.0f * hz));
    }
    float in_k = 0.02f * amt, out_k = 0.6f * amt * inst->gain;
    for (int k = 0; k < n; k++) {
        float y = 0.0f;
        int w = inst->sym_w;
        for (int i = 0; i < GB_MAX_STRINGS; i++) {
            float *L = inst->sym_line[i];
            if (!on[i]) { L[w] *= 0.99f; continue; } // a string being played (or not in the set) holds nothing
            float rp = (float)w - D[i]; if (rp < 0.0f) rp += (float)GB_SYM_LEN;
            int i0 = (int)rp; float fr = rp - (float)i0;
            float d = L[i0] + fr * (L[(i0 + 1) & (GB_SYM_LEN - 1)] - L[i0]);
            float lp = inst->sym_lp[i] = 0.5f * (d + inst->sym_lp[i]);
            float v = fb[i] * lp + in_k * drive[k];
            L[w] = v;
            y += fb[i] * lp; // the ring only, not the drive passing through
        }
        inst->sym_w = (w + 1) & (GB_SYM_LEN - 1);
        out_l[k] += y * out_k; out_r[k] += y * out_k;
    }
}

void gb_inst_set_sample_rate(GbInstrument *inst, float sample_rate) {
    inst->sr = sample_rate;
    for (int i = 0; i < GB_MAX_STRINGS; i++) {
        gb_string_init(&inst->s[i].str, sample_rate, (unsigned int)i + 1u);
        inst->s[i].note = -1; inst->s[i].key_down = false; inst->s[i].sustained = false;
        inst->s[i].hz = inst->s[i].hz_target = 0.0f;
        inst->s[i].rng = 0x51ED2701u * (unsigned int)(i + 1);
    }
    inst->nheld = 0; inst->mono_string = -1;
    gb_noise_init(&inst->noise, sample_rate);
    memset(inst->sym_line, 0, sizeof(inst->sym_line)); memset(inst->sym_lp, 0, sizeof(inst->sym_lp)); inst->sym_w = 0;
}

// How much a string squeaks under a sliding finger: a roundwound's ridges the most, a flatwound's
// smooth ribbon hardly at all.
static float squeak_amt(const GbInstrument *inst) {
    static const float TYPE[GB_STRTYPE_COUNT] = { 1.0f, 0.45f, 0.15f, 0.3f };
    int t = (int)lroundf(inst->p.str.string_type);
    return inst->p.squeak / 100.0f * TYPE[t < 0 ? 0 : (t >= GB_STRTYPE_COUNT ? 0 : t)];
}
static void finger_lift(GbInstrument *inst, const GbStringSlot *s, int type) {
    if (gb_string_is_silent(&s->str)) return;
    float v = (float)s->velocity / 127.0f;
    gb_noise_thump(&inst->noise, type, inst->p.finger_noise / 100.0f * (0.4f + 0.6f * v));
}

void gb_inst_init(GbInstrument *inst, float sample_rate) {
    memset(inst, 0, sizeof(*inst));
    gb_params_default(&inst->p);
    gb_inst_set_sample_rate(inst, sample_rate);
    inst->gain = GB_HEADROOM;
}

// --- Articulations ---
// A string's sound for the note it plays: the shared controls, with its articulation on top.
static void slot_params(const GbInstrument *inst, const GbStringSlot *s, GbStringParams *sp) {
    *sp = inst->p.str;
    // Passive tone with magnetic pickups: the tone pot and capacitor load the pickup, pulling its
    // resonant peak down and flattening it (the real interaction, not a separate filter).
    float t = inst->p.tone / 100.0f;
    if (t < 0.999f && sp->pickup_type >= 0.5f) {
        sp->pickup_res *= 0.18f + 0.82f * t * t;
        sp->pickup_q *= 0.2f + 0.8f * t;
    }
    switch (s->artic) {
        case GB_ART_FINGER: sp->exciter = GB_EXC_PLUCK; break;
        case GB_ART_PICK:   sp->exciter = GB_EXC_PICK; break;
        case GB_ART_SLAP:   sp->exciter = GB_EXC_SLAP; break;
        case GB_ART_POP:    sp->exciter = GB_EXC_POP; break;
        case GB_ART_MUTED:  sp->mute = fmaxf(sp->mute, 70.0f); break;    // palm-muted note
        case GB_ART_DEAD:   sp->mute = 100.0f; break;                    // fretting hand resting on the string
        case GB_ART_HARMONIC:
            // A finger touches the node while the string is plucked, then lifts: the fundamental is
            // gone and the harmonic rings on.
            if (s->harm_left > 0) { sp->harmonic_node = (float)s->harm_node; sp->harmonic_amt = 100.0f; }
            else sp->harmonic_node = 0.0f;
            break;
        default: break;
    }
}

// The articulation a new note gets: the latched one, then the velocity rules (a hard Slap pops;
// a soft enough note is a ghost/dead note).
static int choose_articulation(const GbInstrument *inst, int velocity) {
    int art = inst->artic;
    bool slap = art == GB_ART_SLAP || (art == GB_ART_NORMAL && (int)lroundf(inst->p.str.exciter) == GB_EXC_SLAP);
    if (slap && velocity >= (int)lroundf(inst->p.pop_vel)) art = GB_ART_POP;
    if (inst->p.ghost_vel >= 1.0f && velocity <= (int)lroundf(inst->p.ghost_vel)) art = GB_ART_DEAD;
    return art;
}

// Natural harmonics: touching 1/n of an open string sounds partial n, which is this many
// semitones above it.
static const int HARM_NODES[5] = { 2, 3, 4, 5, 6 };
static const int HARM_SEMIS[5] = { 12, 19, 24, 28, 31 };
// Finds the string whose natural harmonic is `note` (lowest node first, a free string preferred).
static bool harmonic_place(const GbInstrument *inst, int note, int *str, int *node) {
    int n = COUNT[set_of(inst)];
    for (int pass = 0; pass < 2; pass++)
        for (int h = 0; h < 5; h++)
            for (int i = 0; i < n; i++) {
                if (pass == 0 && inst->s[i].key_down) continue;
                if (open_note(inst, i) + HARM_SEMIS[h] == note) { *str = i; *node = HARM_NODES[h]; return true; }
            }
    return false;
}

// Keyswitch keys select an articulation (latching) and never sound. True if `note` was one.
static bool keyswitch(GbInstrument *inst, int note, bool on) {
    if (inst->p.ks_on < 0.5f) return false;
    int k = note - (int)lroundf(inst->p.ks_base);
    if (k < 0 || k >= GB_ART_COUNT) return false;
    if (on) inst->artic = k;
    return true;
}

static void pluck_at(GbInstrument *inst, int str, int note, int velocity, int art, int harm_node);
static void pluck(GbInstrument *inst, int str, int note, int velocity) {
    pluck_at(inst, str, note, velocity, choose_articulation(inst, velocity), 0);
}

static void pluck_at(GbInstrument *inst, int str, int note, int velocity, int art, int harm_node) {
    GbStringSlot *s = &inst->s[str];
    s->artic = art; s->harm_node = harm_node;
    s->harm_left = harm_node ? (int)(0.15f * inst->sr) : 0; // the touching finger lifts after ~150 ms
    s->vib_phase = 0.0f; s->vib_time = 0.0f; s->vib_rate_k = 1.0f; s->vib_depth_k = 1.0f;
    s->note = note; s->key_down = true; s->sustained = false; s->velocity = velocity;
    // A harmonic is the open string plucked while touched at a node: it vibrates at the open
    // string's pitch and the touch leaves partial n (`note`).
    int fretted = harm_node ? open_note(inst, str) : note;
    s->hz = s->hz_target = note_hz(fretted);
    s->semis_sm = (inst->bend + s->bend) * inst->p.bend_range + inst->p.tune / 100.0f; // starts at the current bend, no glide in
    GbStringParams sp; slot_params(inst, s, &sp);
    gb_string_note_on(&s->str, &sp, s->hz, velocity, len_frac_for(inst, str, fretted), gauge_of(inst, str));
}

static void stop_other_strings(GbInstrument *inst, int keep) {
    for (int i = 0; i < GB_MAX_STRINGS; i++) {
        if (i == keep) continue;
        if (!gb_string_is_silent(&inst->s[i].str) && !inst->s[i].str.choked) finger_lift(inst, &inst->s[i], 3);
        inst->s[i].key_down = false; inst->s[i].sustained = false;
        gb_string_choke(&inst->s[i].str);
    }
}

// Mono: move the line on string `str` from what it plays to `note` without a new pluck.
static void legato_to(GbInstrument *inst, int str, int note, int velocity) {
    GbStringSlot *s = &inst->s[str];
    int mode = (int)lroundf(inst->p.legato_mode);
    int from = s->note;
    s->note = note; s->key_down = true; s->sustained = false;
    // A jump of a few frets drags the fingertip along the winding (a slide squeaks all the way, in
    // gb_inst_process).
    int jump = note > from ? note - from : from - note;
    if (mode != GB_LEGATO_SLIDE && jump >= 4) gb_noise_squeak(&inst->noise, (float)jump, squeak_amt(inst));
    if (mode == GB_LEGATO_REPLUCK) { pluck(inst, str, note, velocity); return; }
    s->hz_target = note_hz(note);
    GbStringParams sp; slot_params(inst, s, &sp);
    if (mode == GB_LEGATO_SLIDE) {
        gb_string_legato(&s->str, &sp, s->hz, velocity, len_frac_for(inst, str, note), 0);
    } else {
        s->hz = s->hz_target;
        gb_string_legato(&s->str, &sp, s->hz, velocity, len_frac_for(inst, str, note), note > from ? 1 : 2);
    }
}

static void held_push(GbInstrument *inst, int note, int velocity) {
    for (int i = 0; i < inst->nheld; i++) if (inst->held[i] == note) { // re-pressed: move to the top
        memmove(&inst->held[i], &inst->held[i + 1], sizeof(int) * (size_t)(inst->nheld - i - 1));
        memmove(&inst->held_vel[i], &inst->held_vel[i + 1], sizeof(int) * (size_t)(inst->nheld - i - 1));
        inst->nheld--; break;
    }
    if (inst->nheld == GB_MAX_HELD) { // drop the oldest
        memmove(&inst->held[0], &inst->held[1], sizeof(int) * (GB_MAX_HELD - 1));
        memmove(&inst->held_vel[0], &inst->held_vel[1], sizeof(int) * (GB_MAX_HELD - 1));
        inst->nheld--;
    }
    inst->held[inst->nheld] = note; inst->held_vel[inst->nheld] = velocity; inst->nheld++;
}
static void held_remove(GbInstrument *inst, int note) {
    for (int i = 0; i < inst->nheld; i++) if (inst->held[i] == note) {
        memmove(&inst->held[i], &inst->held[i + 1], sizeof(int) * (size_t)(inst->nheld - i - 1));
        memmove(&inst->held_vel[i], &inst->held_vel[i + 1], sizeof(int) * (size_t)(inst->nheld - i - 1));
        inst->nheld--; return;
    }
}

static void release_slot(GbInstrument *inst, GbStringSlot *s);

// Channel per String: which string a MIDI channel (0-15) plays, or -1 for none.
static int channel_string(const GbInstrument *inst, int channel) {
    if ((int)lroundf(inst->p.midi_mode) != GB_MIDI_PER_STRING || channel < 0) return -1;
    int idx = channel - ((int)lroundf(inst->p.midi_base_ch) - 1), n = COUNT[set_of(inst)];
    if (idx < 0 || idx >= n) return -1;
    return (int)lroundf(inst->p.midi_order) == GB_ORDER_HIGH_FIRST ? n - 1 - idx : idx;
}
static bool per_string(const GbInstrument *inst) { return (int)lroundf(inst->p.midi_mode) == GB_MIDI_PER_STRING; }

void gb_inst_note_on_ch(GbInstrument *inst, int channel, int note, int velocity) {
    if (!per_string(inst)) { gb_inst_note_on(inst, note, velocity); return; }
    if (velocity > 0 && keyswitch(inst, note, true)) return;
    if (velocity <= 0) { gb_inst_note_off_ch(inst, channel, note); return; }
    int str = channel_string(inst, channel);
    if (str >= 0) pluck(inst, str, note, velocity); // that string, whatever fret the note needs
}

void gb_inst_note_off_ch(GbInstrument *inst, int channel, int note) {
    if (!per_string(inst)) { gb_inst_note_off(inst, note); return; }
    if (keyswitch(inst, note, false)) return;
    int str = channel_string(inst, channel);
    if (str >= 0 && inst->s[str].note == note && inst->s[str].key_down) release_slot(inst, &inst->s[str]);
}

void gb_inst_midi(GbInstrument *inst, unsigned char status, unsigned char d1, unsigned char d2) {
    int st = status & 0xF0, ch = status & 0x0F;
    d1 &= 0x7F; d2 &= 0x7F;
    if (st == 0x90) gb_inst_note_on_ch(inst, ch, d1, d2);
    else if (st == 0x80) gb_inst_note_off_ch(inst, ch, d1);
    else if (st == 0xB0) gb_inst_cc(inst, d1, (float)d2 / 127.0f);
    else if (st == 0xE0 || st == 0xD0) {
        float v = st == 0xE0 ? (float)((d2 << 7 | d1) - 8192) / 8192.0f : (float)d1 / 127.0f;
        int str = channel_string(inst, ch);
        if (per_string(inst)) {
            if (str < 0) return;
            if (st == 0xE0) inst->s[str].bend = v < -1.0f ? -1.0f : v; else inst->s[str].pressure = v;
        } else if (st == 0xE0) gb_inst_pitch_bend(inst, v);
        else gb_inst_pressure(inst, v);
    }
}

void gb_inst_note_on(GbInstrument *inst, int note, int velocity) {
    if (velocity <= 0) { gb_inst_note_off(inst, note); return; }
    if (keyswitch(inst, note, true)) return;
    // Harmonic: on the string where `note` is a natural harmonic, if there is one.
    if (choose_articulation(inst, velocity) == GB_ART_HARMONIC) {
        int hs, hn;
        if (harmonic_place(inst, note, &hs, &hn)) {
            if ((int)lroundf(inst->p.play_mode) == GB_PLAY_MONO) { held_push(inst, note, velocity); stop_other_strings(inst, hs); inst->mono_string = hs; }
            pluck_at(inst, hs, note, velocity, GB_ART_HARMONIC, hn);
            inst->s[hs].note = note;
            return;
        }
    }
    if ((int)lroundf(inst->p.play_mode) == GB_PLAY_MONO) {
        int str = inst->mono_string;
        bool line = inst->nheld > 0 && str >= 0 && inst->s[str].key_down && !gb_string_is_silent(&inst->s[str].str);
        held_push(inst, note, velocity);
        if (line && reaches(inst, str, note)) { legato_to(inst, str, note, velocity); return; }
        str = gb_inst_place(inst, note, NULL);
        stop_other_strings(inst, str);
        pluck(inst, str, note, velocity);
        inst->mono_string = str;
        return;
    }
    int str = gb_inst_place(inst, note, NULL);
    pluck(inst, str, note, velocity);
}

static void release_slot(GbInstrument *inst, GbStringSlot *s) {
    s->key_down = false;
    s->sustained = inst->sustain;
    if (!s->sustained) finger_lift(inst, s, 2);
}

void gb_inst_note_off(GbInstrument *inst, int note) {
    if (keyswitch(inst, note, false)) return;
    if ((int)lroundf(inst->p.play_mode) == GB_PLAY_MONO) {
        held_remove(inst, note);
        int str = inst->mono_string;
        if (str < 0 || inst->s[str].note != note || !inst->s[str].key_down) return; // not the sounding note
        if (inst->nheld > 0) { // fall back to the most recent key still held
            int back = inst->held[inst->nheld - 1], vel = inst->held_vel[inst->nheld - 1];
            if (reaches(inst, str, back)) { legato_to(inst, str, back, vel); return; }
            int ns = gb_inst_place(inst, back, NULL);
            stop_other_strings(inst, ns);
            pluck(inst, ns, back, vel);
            inst->mono_string = ns;
            return;
        }
        release_slot(inst, &inst->s[str]);
        return;
    }
    for (int i = 0; i < GB_MAX_STRINGS; i++) {
        GbStringSlot *s = &inst->s[i];
        if (s->note == note && s->key_down) release_slot(inst, s);
    }
}

void gb_inst_all_notes_off(GbInstrument *inst) {
    for (int i = 0; i < GB_MAX_STRINGS; i++) { inst->s[i].key_down = false; inst->s[i].sustained = false; }
    inst->nheld = 0;
}

void gb_inst_cc(GbInstrument *inst, int cc, float v) {
    if (cc < 0 || cc > 127) return;
    inst->cc[cc] = v;
    if (cc == 64) {
        bool down = v >= 0.5f;
        if (inst->sustain && !down) for (int i = 0; i < GB_MAX_STRINGS; i++) inst->s[i].sustained = false;
        inst->sustain = down;
    } else if (cc == 120) { // all sound off
        for (int i = 0; i < GB_MAX_STRINGS; i++) gb_string_choke(&inst->s[i].str);
        gb_inst_all_notes_off(inst);
    } else if (cc == 123) {
        gb_inst_all_notes_off(inst);
    }
}

void gb_inst_pitch_bend(GbInstrument *inst, float bend) { inst->bend = bend < -1.0f ? -1.0f : (bend > 1.0f ? 1.0f : bend); }
void gb_inst_pressure(GbInstrument *inst, float v) { inst->pressure = v; }

// --- Tone stage (after the strings): passive roll-off for displacement pickups, active preamp ---
static void biquad_shelf(float *c, float sr, float f, float gain_db, bool high) {
    float A = powf(10.0f, gain_db / 40.0f), w = 2.0f * 3.14159265f * f / sr, cw = cosf(w), sw = sinf(w);
    float al = sw / 2.0f * sqrtf(2.0f), sa = 2.0f * sqrtf(A) * al;
    float b0, b1, b2, a0, a1, a2;
    if (!high) {
        b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - sa);
        a0 = (A + 1) + (A - 1) * cw + sa; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sa;
    } else {
        b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - sa);
        a0 = (A + 1) - (A - 1) * cw + sa; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sa;
    }
    c[0] = b0 / a0; c[1] = b1 / a0; c[2] = b2 / a0; c[3] = a1 / a0; c[4] = a2 / a0;
}
static void biquad_peak(float *c, float sr, float f, float gain_db, float q) {
    float A = powf(10.0f, gain_db / 40.0f), w = 2.0f * 3.14159265f * f / sr, al = sinf(w) / (2.0f * q), cw = cosf(w);
    float a0 = 1 + al / A;
    c[0] = (1 + al * A) / a0; c[1] = -2 * cw / a0; c[2] = (1 - al * A) / a0; c[3] = -2 * cw / a0; c[4] = (1 - al / A) / a0;
}
static void tone_stage(GbInstrument *inst, float *out_l, float *out_r, int n) {
    float *ch[2] = { out_l, out_r };
    // Passive tone with a displacement pickup: a gentle roll-off (with magnetic pickups the tone
    // knob works on the pickup's own resonance instead, in slot_params).
    float t = inst->p.tone / 100.0f;
    if (t < 0.999f && inst->p.str.pickup_type < 0.5f) {
        float fc = 300.0f * powf(60.0f, t), k = 1.0f - expf(-2.0f * 3.14159265f * fc / inst->sr);
        for (int c = 0; c < 2; c++) { float z = inst->tone_lp[c]; for (int i = 0; i < n; i++) { z += k * (ch[c][i] - z); ch[c][i] = z; } inst->tone_lp[c] = z; }
    }
    if (inst->p.preamp < 0.5f) return;
    float key[5] = { inst->p.eq_bass, inst->p.eq_mid, inst->p.eq_mid_freq, inst->p.eq_treble, inst->sr };
    if (memcmp(key, inst->eq_key, sizeof key) != 0) {
        memcpy(inst->eq_key, key, sizeof key);
        biquad_shelf(inst->eq_c[0], inst->sr, 80.0f, inst->p.eq_bass, false);
        biquad_peak(inst->eq_c[1], inst->sr, inst->p.eq_mid_freq, inst->p.eq_mid, 0.8f);
        biquad_shelf(inst->eq_c[2], inst->sr, 4000.0f, inst->p.eq_treble, true);
    }
    for (int b = 0; b < 3; b++) {
        const float *q = inst->eq_c[b];
        for (int c = 0; c < 2; c++) {
            float z1 = inst->eq_z[b][c][0], z2 = inst->eq_z[b][c][1];
            for (int i = 0; i < n; i++) { // transposed direct form II
                float x = ch[c][i], y = q[0] * x + z1;
                z1 = q[1] * x - q[3] * y + z2; z2 = q[2] * x - q[4] * y;
                ch[c][i] = y;
            }
            if (fabsf(z1) < 1e-20f) z1 = 0.0f; // no denormals once the strings fall silent
            if (fabsf(z2) < 1e-20f) z2 = 0.0f;
            inst->eq_z[b][c][0] = z1; inst->eq_z[b][c][1] = z2;
        }
    }
}

bool gb_inst_key_sounding(const GbInstrument *inst, int key) {
    for (int i = 0; i < GB_MAX_STRINGS; i++)
        if (inst->s[i].note == key && !gb_string_is_silent(&inst->s[i].str)) return true;
    return false;
}
static void process_block(GbInstrument *inst, float *out_l, float *out_r, int n);
void gb_inst_process(GbInstrument *inst, float *out_l, float *out_r, int n) {
    for (int pos = 0; pos < n; pos += 512) // in pieces of at most 512 frames (the per-block scratch buffers)
        process_block(inst, out_l + pos, out_r + pos, n - pos < 512 ? n - pos : 512);
}
static void process_block(GbInstrument *inst, float *out_l, float *out_r, int n) {
    inst->nstrings = COUNT[set_of(inst)];
    // Live controls for this block.
    // Bend and Tune reach the strings smoothed (~3 ms), so a stream of MIDI bend messages -- each
    // one a small step -- bends the strings without zipper noise.
    float bend_k = 1.0f - expf(-1.0f / (0.003f * inst->sr));
    int src = (int)lroundf(inst->p.mute_src);
    float slide_k = 1.0f - expf(-3.0f / (fmaxf(inst->p.slide_time, 1.0f) * 0.001f * inst->sr));
    float target_gain = GB_HEADROOM * powf(10.0f, inst->p.volume / 20.0f);
    float gain_k = 1.0f - expf(-1.0f / (0.01f * inst->sr));

    // Vibrato. Sharp: a fretting finger pushes the string sideways, which can only raise its
    // pitch -- the pitch swings between the note and Depth above it (a raised cosine starting at
    // the note), never below. Centered: a sine around the note. Amount = the knob plus the live
    // source, smoothed.
    int vmode = (int)lroundf(inst->p.vib_mode);
    int vsrc = (int)lroundf(inst->p.vib_src);

    float amt_k = 1.0f - expf(-1.0f / (0.01f * inst->sr));
    float dt = 1.0f / inst->sr;
    float vdelay = inst->p.vib_delay * 0.001f, vfade = inst->p.vib_fade * 0.001f;
    float human = inst->p.vib_humanize / 100.0f;
    float sq_amt = squeak_amt(inst);
    float k_last_vib_amt = 0.0f; // the vibrato amount (largest over the sounding strings) the shared smoother follows
    { // with nothing sounding the smoother still has to follow the controls
        float press = inst->pressure;
        float a = inst->p.vib_amount / 100.0f + ((vsrc >= 0 && vsrc < 128) ? inst->cc[vsrc] : (vsrc == 128 ? press : 0.0f));
        k_last_vib_amt = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
    }

    float sym_amt = inst->p.sympathetic / 100.0f;
    float drive[512]; // what the sounding strings put into the bridge (mono)
    int nd = n;
    memset(drive, 0, sizeof(float) * (size_t)nd);
    for (int i = 0; i < GB_MAX_STRINGS; i++) {
        GbStringSlot *s = &inst->s[i];
        if (gb_string_is_silent(&s->str)) continue;
        bool released = !s->key_down && !s->sustained;
        // This string's bend, aftertouch-driven sources (its own channel's in Channel per String).
        float semis = (inst->bend + s->bend) * inst->p.bend_range + inst->p.tune / 100.0f;
        float press = fminf(1.0f, inst->pressure + s->pressure);
        float mute_ext = (src >= 0 && src < 128) ? inst->cc[src] : (src == 128 ? press : 0.0f);
        float vib_amt = inst->p.vib_amount / 100.0f + ((vsrc >= 0 && vsrc < 128) ? inst->cc[vsrc] : (vsrc == 128 ? press : 0.0f));
        vib_amt = vib_amt < 0.0f ? 0.0f : (vib_amt > 1.0f ? 1.0f : vib_amt);
        float g = inst->gain, sm = s->semis_sm, va = inst->vib_amt_smooth;
        GbStringParams sp; slot_params(inst, s, &sp);
        for (int k = 0; k < n; k++) {
            sm += (semis - sm) * bend_k;
            va += (vib_amt - va) * amt_k;
            float cents = 0.0f;
            if (vmode != GB_VIB_OFF) {
                s->vib_time += dt;
                float env = s->vib_time <= vdelay ? 0.0f : (vfade > 0.0f ? fminf(1.0f, (s->vib_time - vdelay) / vfade) : 1.0f);
                float depth = inst->p.vib_depth * va * env * s->vib_depth_k;
                if (depth > 0.0f) {
                    float c = cosf(6.2831853f * s->vib_phase);
                    cents = (vmode == GB_VIB_SHARP) ? depth * 0.5f * (1.0f - c) : depth * sinf(6.2831853f * s->vib_phase);
                }
                s->vib_phase += inst->p.vib_rate * s->vib_rate_k * dt;
                if (s->vib_phase >= 1.0f) { // a new cycle: humanize its rate and depth a little
                    s->vib_phase -= 1.0f;
                    s->rng = s->rng * 1664525u + 1013904223u; float r1 = (float)(s->rng >> 8) / 16777216.0f - 0.5f;
                    s->rng = s->rng * 1664525u + 1013904223u; float r2 = (float)(s->rng >> 8) / 16777216.0f - 0.5f;
                    s->vib_rate_k = 1.0f + 0.3f * human * r1;
                    s->vib_depth_k = 1.0f + 0.5f * human * r2;
                }
            }
            float pitch_mult = exp2f(sm * (1.0f / 12.0f) + cents * (1.0f / 1200.0f));
            if (s->hz != s->hz_target) {
                float before = s->hz;
                s->hz *= powf(s->hz_target / s->hz, slide_k); // glide in pitch (log) space
                if (fabsf(s->hz / s->hz_target - 1.0f) < 1e-5f) s->hz = s->hz_target;
                float speed = fabsf(log2f(s->hz / before)) * 12.0f * inst->sr; // semitones per second
                float sq = gb_noise_slide(&inst->noise, i, speed, sq_amt);
                out_l[k] += sq * g; out_r[k] += sq * g;
            }
            if (s->harm_left > 0 && --s->harm_left == 0) slot_params(inst, s, &sp); // the finger lifts
            float l, r;
            gb_string_process(&s->str, &sp, s->hz * pitch_mult, released, mute_ext, &l, &r);
            g += (target_gain - g) * gain_k;
            out_l[k] += l * g; out_r[k] += r * g;
            if (k < nd) drive[k] += 0.5f * (l + r);
        }
        s->semis_sm = sm;
        if (k_last_vib_amt < vib_amt) k_last_vib_amt = vib_amt;
    }
    { // the event noises, at the output gain (heard through the pickups, so before the tone stage)
        float tmp_l[512], tmp_r[512];
        for (int pos = 0; pos < n; pos += 512) {
            int m = n - pos < 512 ? n - pos : 512;
            memset(tmp_l, 0, sizeof(float) * (size_t)m); memset(tmp_r, 0, sizeof(float) * (size_t)m);
            gb_noise_process(&inst->noise, tmp_l, tmp_r, m);
            for (int k = 0; k < m; k++) { out_l[pos + k] += tmp_l[k] * inst->gain; out_r[pos + k] += tmp_r[k] * inst->gain; }
        }
    }
    if (sym_amt > 0.0f) sympathetic(inst, drive, nd, out_l, out_r, sym_amt);
    tone_stage(inst, out_l, out_r, n);
    // The shared smoothers advance once per block regardless of how many strings sound.
    inst->vib_amt_smooth += (k_last_vib_amt - inst->vib_amt_smooth) * (1.0f - powf(1.0f - amt_k, (float)n));
    inst->gain += (target_gain - inst->gain) * (1.0f - powf(1.0f - gain_k, (float)n));
}
