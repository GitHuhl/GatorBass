// test_instrument.c -- the instrument layer (src/instrument): notes placed on strings and frets,
// chords spreading over strings, one note per string, Mono legato (hammer-on, slide, re-pluck and
// falling back to a held key), the sustain pedal, live muting from a MIDI controller, and the
// parameter table / saved state. Pass/fail checks plus regression fingerprints.
#include "instrument/gb_instrument.h"
#include "test_common.h"

#include <stdlib.h>

#define SR 48000
#define BLOCK 256
#define MAX_SAMPLES (SR * 4)
static GbInstrument *g_inst;
static float g_l[MAX_SAMPLES], g_r[MAX_SAMPLES];

typedef struct { double t; int type; int a; float b; } Ev; // type 0 note on (a note, b velocity), 1 off, 2 cc (a num, b value)
// Renders `seconds` with events, block by block (events apply at the start of their block).
static void run(const Ev *ev, int nev, double seconds) {
    int n = (int)(seconds * SR), e = 0;
    memset(g_l, 0, sizeof(float) * (size_t)n); memset(g_r, 0, sizeof(float) * (size_t)n);
    for (int pos = 0; pos < n; pos += BLOCK) {
        while (e < nev && ev[e].t * SR < pos + BLOCK) {
            if (ev[e].type == 0) gb_inst_note_on(g_inst, ev[e].a, (int)ev[e].b);
            else if (ev[e].type == 1) gb_inst_note_off(g_inst, ev[e].a);
            else gb_inst_cc(g_inst, ev[e].a, ev[e].b);
            e++;
        }
        int len = (n - pos < BLOCK) ? n - pos : BLOCK;
        gb_inst_process(g_inst, g_l + pos, g_r + pos, len);
    }
}
static double mag_at(double t0, double dur, double f) {
    int a = (int)(t0 * SR), n = (int)(dur * SR); double re = 0, im = 0;
    for (int i = 0; i < n; i++) { double w = 0.5 - 0.5 * cos(2 * M_PI * i / (n - 1)); double v = 0.5 * (g_l[a + i] + g_r[a + i]);
        re += w * v * cos(2 * M_PI * f * i / SR); im += w * v * sin(2 * M_PI * f * i / SR); }
    return sqrt(re * re + im * im);
}
static double peak_freq(double t0, double dur, double near) {
    double best = 0, bf = near;
    for (double f = near * 0.95; f <= near * 1.05; f += near * 0.0005) { double m = mag_at(t0, dur, f); if (m > best) { best = m; bf = f; } }
    return bf;
}
static double rms(double t0, double dur) {
    int a = (int)(t0 * SR), n = (int)(dur * SR); double s = 0;
    for (int i = a; i < a + n; i++) s += 0.5 * ((double)g_l[i] * g_l[i] + (double)g_r[i] * g_r[i]);
    return sqrt(s / n);
}
// Instantaneous pitch (cents from `ref`) between t0 and t1: the output lowpassed to its fundamental,
// then the time between upward zero crossings (linearly interpolated). Writes min/max deviation.
static void pitch_range(double t0, double t1, double ref, double *lo, double *hi) {
    // Three cascaded 2-pole lowpasses at 1.3x the fundamental: only the fundamental is left.
    double fc = ref * 1.3, w = 2 * M_PI * fc / SR, q = 0.7071, al = sin(w) / (2 * q), cw = cos(w), a0 = 1 + al;
    double b0 = (1 - cw) / 2 / a0, b1 = (1 - cw) / a0, b2 = b0, a1 = -2 * cw / a0, a2 = (1 - al) / a0;
    double x1[3] = {0}, x2[3] = {0}, y1[3] = {0}, y2[3] = {0}, prev = 0, last_cross = -1;
    *lo = 1e9; *hi = -1e9;
    int n = (int)(t1 * SR);
    for (int i = 0; i < n; i++) {
        double y = 0.5 * (g_l[i] + g_r[i]);
        for (int st = 0; st < 3; st++) {
            double x = y;
            y = b0 * x + b1 * x1[st] + b2 * x2[st] - a1 * y1[st] - a2 * y2[st];
            x2[st] = x1[st]; x1[st] = x; y2[st] = y1[st]; y1[st] = y;
        }
        if (prev < 0 && y >= 0) {
            double t = (i - 1) + (-prev) / (y - prev);
            if (last_cross >= 0 && i > t0 * SR) {
                double c = 1200.0 * log2((SR / (t - last_cross)) / ref);
                if (c < *lo) *lo = c;
                if (c > *hi) *hi = c;
            }
            last_cross = t;
        }
        prev = y;
    }
}
static double hz(int note) { return 440.0 * pow(2.0, (note - 69) / 12.0); }
static void fresh(void) { gb_inst_free(g_inst); g_inst = gb_inst_new((float)SR); }

int main(void) {
    // Placement: 4-string bass, Auto. E1 open E string; A1 open A string; C2 A string fret 3;
    // G3 G string fret 12; a note below the lowest string plays the open E string.
    {
        fresh();
        int f1, f2, f3, f4, f5;
        int s1 = gb_inst_place(g_inst, 28, &f1), s2 = gb_inst_place(g_inst, 33, &f2), s3 = gb_inst_place(g_inst, 36, &f3);
        int s4 = gb_inst_place(g_inst, 55, &f4), s5 = gb_inst_place(g_inst, 20, &f5);
        test_check(s1 == 0 && f1 == 0 && s2 == 1 && f2 == 0 && s3 == 1 && f3 == 3 && s4 == 3 && f4 == 12 && s5 == 0 && f5 == 0,
                   "instrument/placement/auto", "E1 %d/%d A1 %d/%d C2 %d/%d G3 %d/%d low %d/%d (string/fret)", s1, f1, s2, f2, s3, f3, s4, f4, s5, f5);
        gb_param_set_key(gb_inst_params(g_inst), "string_pick", 1); // force the E string
        int fe; int se = gb_inst_place(g_inst, 36, &fe);
        int fa; int sa = gb_inst_place(g_inst, 26, &fa); // below the E string: falls back
        test_check(se == 0 && fe == 8 && sa == 0 && fa == 0, "instrument/placement/forced", "C2 forced onto string %d fret %d; D1 -> %d/%d", se, fe, sa, fa);
        gb_param_set_key(gb_inst_params(g_inst), "string_set", GB_SET_BASS5);
        gb_param_set_key(gb_inst_params(g_inst), "string_pick", 0);
        int fb; int sb = gb_inst_place(g_inst, 23, &fb);
        test_check(sb == 0 && fb == 0, "instrument/placement/bass5_low_b", "B0 on string %d fret %d", sb, fb);
    }
    // Tunings: Drop (D1 on the open lowest string), Half Down (Eb1 open, E1 at fret 1), Custom
    // BEAD on a 4-string (B0 open on string 1, E1 open on string 2); note names both ways.
    {
        fresh();
        int f, s;
        gb_param_set_key(gb_inst_params(g_inst), "tuning", GB_TUNING_DROP);
        s = gb_inst_place(g_inst, 26, &f); int dropok = (s == 0 && f == 0);
        gb_param_set_key(gb_inst_params(g_inst), "tuning", GB_TUNING_HALF_DOWN);
        int fe; int se = gb_inst_place(g_inst, 28, &fe); int s2 = gb_inst_place(g_inst, 27, &f); int halfok = (se == 0 && fe == 1 && s2 == 0 && f == 0);
        gb_param_set_key(gb_inst_params(g_inst), "tuning", GB_TUNING_CUSTOM);
        const GbParamInfo *n1 = gb_param_by_key("string1_note"); float v;
        bool parsed = gb_param_parse(n1, "B0", &v) && v == 23.0f; gb_param_set(gb_inst_params(g_inst), n1, v);
        gb_param_set_key(gb_inst_params(g_inst), "string2_note", 28); gb_param_set_key(gb_inst_params(g_inst), "string3_note", 33); gb_param_set_key(gb_inst_params(g_inst), "string4_note", 38);
        int fb; int sb = gb_inst_place(g_inst, 23, &fb); int fE; int sE = gb_inst_place(g_inst, 28, &fE);
        char name[16]; gb_param_format(n1, 23.0f, name, sizeof name);
        float fl; bool flat = gb_param_parse(n1, "Bb0", &fl) && fl == 22.0f;
        test_check(dropok && halfok && parsed && sb == 0 && fb == 0 && sE == 1 && fE == 0 && !strcmp(name, "B0") && flat,
                   "instrument/tunings", "drop %d half %d parse %d BEAD: B0 -> %d/%d, E1 -> %d/%d; 23 shows \"%s\"; Bb0 %d", dropok, halfok, parsed, sb, fb, sE, fE, name, flat);
        // The detuned string sounds at its new pitch: Drop D, open low string, plays D1.
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "tuning", GB_TUNING_DROP);
        gb_param_set_key(gb_inst_params(g_inst), "nonlinear", 0);
        Ev ev[] = { {0.0, 0, 26, 100} };
        run(ev, 1, 1.0);
        double fd = peak_freq(0.3, 0.6, hz(26));
        test_check(fabs(1200 * log2(fd / hz(26))) < 3.0 && gb_inst_string_note(g_inst, 0) == 26, "instrument/drop_d_sounds", "D1 on the dropped string: %.2f Hz (want %.2f)", fd, hz(26));
    }
    // Vibrato: Sharp never goes below the note and reaches Depth above it; Centered swings both
    // ways; Delay holds it off; the mod wheel (the default source) brings it in.
    {
        double lo, hi, lo_c, hi_c, lo_d, hi_d, lo_w0, hi_w0, lo_w1, hi_w1;
        #define VIB_SETUP(mode) fresh(); gb_param_set_key(gb_inst_params(g_inst), "nonlinear", 0); gb_param_set_key(gb_inst_params(g_inst), "pol_detune", 0); \
            gb_param_set_key(gb_inst_params(g_inst), "vib_mode", mode); gb_param_set_key(gb_inst_params(g_inst), "vib_depth", 50); gb_param_set_key(gb_inst_params(g_inst), "vib_rate", 5); \
            gb_param_set_key(gb_inst_params(g_inst), "vib_fade", 0); gb_param_set_key(gb_inst_params(g_inst), "vib_humanize", 0); gb_param_set_key(gb_inst_params(g_inst), "decay", 20);
        Ev on[] = { {0.0, 0, 45, 100} };
        VIB_SETUP(GB_VIB_SHARP); gb_param_set_key(gb_inst_params(g_inst), "vib_amount", 100); run(on, 1, 2.0); pitch_range(0.3, 2.0, hz(45), &lo, &hi);
        VIB_SETUP(GB_VIB_CENTERED); gb_param_set_key(gb_inst_params(g_inst), "vib_amount", 100); run(on, 1, 2.0); pitch_range(0.3, 2.0, hz(45), &lo_c, &hi_c);
        VIB_SETUP(GB_VIB_SHARP); gb_param_set_key(gb_inst_params(g_inst), "vib_amount", 100); gb_param_set_key(gb_inst_params(g_inst), "vib_delay", 1000);
        run(on, 1, 2.0); pitch_range(0.2, 0.95, hz(45), &lo_d, &hi_d);
        VIB_SETUP(GB_VIB_SHARP); run(on, 1, 2.0); pitch_range(0.3, 2.0, hz(45), &lo_w0, &hi_w0);
        Ev wheel[] = { {0.0, 2, 1, 1.0f}, {0.0, 0, 45, 100} };
        VIB_SETUP(GB_VIB_SHARP); run(wheel, 2, 2.0); pitch_range(0.3, 2.0, hz(45), &lo_w1, &hi_w1);
        test_check(lo > -3.0 && hi > 42.0 && hi < 58.0, "instrument/vibrato/sharp_only", "Sharp, Depth 50 c: pitch %+.1f .. %+.1f c", lo, hi);
        test_check(lo_c < -42.0 && hi_c > 42.0, "instrument/vibrato/centered", "Centered, Depth 50 c: pitch %+.1f .. %+.1f c", lo_c, hi_c);
        test_check(hi_d - lo_d < 4.0, "instrument/vibrato/delay", "during a 1 s delay the pitch moved %+.1f .. %+.1f c", lo_d, hi_d);
        test_check(hi_w0 - lo_w0 < 4.0 && hi_w1 > 42.0 && lo_w1 > -3.0, "instrument/vibrato/mod_wheel",
                   "wheel down %+.1f .. %+.1f c; wheel up %+.1f .. %+.1f c", lo_w0, hi_w0, lo_w1, hi_w1);
    }
    // MIDI channels. Omni (the default): channels are ignored -- notes on channels 1 and 5 both
    // play normally and a bend on any channel bends everything. Channel per String (opt-in, base
    // channel 1, highest string first like most MIDI guitars): channel 1 = G string, channel 4 =
    // E string, whatever the note; a bend on channel 4 bends only the E string.
    {
        fresh();
        int s_om = -1;
        gb_inst_midi(g_inst, 0x94, 33, 100);          // channel 5, Omni: A1 placed normally (A string)
        s_om = gb_inst_string_note(g_inst, 1) == 33 ? 1 : -1;
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "midi_mode", GB_MIDI_PER_STRING);
        gb_param_set_key(gb_inst_params(g_inst), "play_mode", GB_PLAY_POLY);
        gb_inst_midi(g_inst, 0x90, 50, 100);          // channel 1 -> highest string (G), D3 at fret 7
        gb_inst_midi(g_inst, 0x93, 36, 100);          // channel 4 -> lowest string (E), C2 at fret 8
        gb_inst_midi(g_inst, 0x97, 40, 100);          // channel 8 -> no string: ignored
        int g_ok = gb_inst_string_note(g_inst, 3) == 50, e_ok = gb_inst_string_note(g_inst, 0) == 36, none = gb_inst_string_note(g_inst, 1) < 0 && gb_inst_string_note(g_inst, 2) < 0;
        gb_inst_midi(g_inst, 0xE3, 0x7F, 0x7F);       // full bend up on channel 4 only
        test_check(s_om == 1 && g_ok && e_ok && none && gb_inst_string_bend(g_inst, 0) > 0.99f && gb_inst_string_bend(g_inst, 3) == 0.0f && gb_inst_bend(g_inst) == 0.0f,
                   "instrument/midi/channel_per_string", "omni A1 on string %d; per-string: G plays %d, E plays %d, others idle %d; bends E %.2f G %.2f global %.2f",
                   s_om, gb_inst_string_note(g_inst, 3), gb_inst_string_note(g_inst, 0), none, gb_inst_string_bend(g_inst, 0), gb_inst_string_bend(g_inst, 3), gb_inst_bend(g_inst));
        GbParams d; gb_params_default(&d);
        test_check((int)d.midi_mode == GB_MIDI_OMNI, "instrument/midi/omni_by_default", "MIDI Mode defaults to %d", (int)d.midi_mode);
    }
    // Articulations (keyswitches from C0 = 12: Normal, Finger, Pick, Slap, Pop, Muted, Harmonic, Dead).
    {
        // A keyswitch latches and makes no sound.
        fresh();
        Ev ks[] = { {0.0, 0, 15, 100}, {0.1, 1, 15, 0} };
        run(ks, 2, 0.5);
        double silent = rms(0.0, 0.5);
        int latched = gb_inst_articulation(g_inst);
        // Harmonic: E2 (40) is the E string's octave harmonic (node 2), B2 (47) its octave+fifth
        // (node 3); each sounds its pitch with the open string's fundamental gone.
        double h2_ratio, h3_ratio; int h2_str, h3_node;
        fresh();
        Ev harm[] = { {0.0, 0, 18, 100}, {0.0, 1, 18, 0}, {0.05, 0, 40, 100} };
        run(harm, 3, 1.0);
        h2_str = gb_inst_string_note(g_inst, 0) == 40 ? 0 : -1;
        h2_ratio = mag_at(0.3, 0.5, hz(28)) / mag_at(0.3, 0.5, hz(40));
        fresh();
        Ev harm3[] = { {0.0, 0, 18, 100}, {0.0, 1, 18, 0}, {0.05, 0, 47, 100} };
        run(harm3, 3, 1.0);
        h3_node = gb_inst_string_harm_node(g_inst, 0);
        h3_ratio = mag_at(0.3, 0.5, hz(28)) / mag_at(0.3, 0.5, hz(47));
        test_check(silent == 0.0 && latched == GB_ART_SLAP, "instrument/artic/keyswitch_latches", "keyswitch output rms %g, latched %d (want %d)", silent, latched, GB_ART_SLAP);
        test_check(h2_str == 0 && h2_ratio < 0.1 && h3_node == 3 && h3_ratio < 0.1, "instrument/artic/harmonics",
                   "E2 harmonic on string %d, fundamental/harmonic %.3f; B2 node %d, ratio %.3f", h2_str, h2_ratio, h3_node, h3_ratio);
        // Muted and dead notes die much sooner than a normal one.
        double lvl[3]; int keys[3] = { 12, 17, 19 }; // Normal, Muted, Dead
        for (int k = 0; k < 3; k++) {
            fresh();
            Ev ev[] = { {0.0, 0, keys[k], 100}, {0.0, 1, keys[k], 0}, {0.05, 0, 33, 100} };
            run(ev, 3, 1.0);
            lvl[k] = rms(0.5, 0.1) / rms(0.06, 0.05);
        }
        test_check(lvl[1] < lvl[0] * 0.1 && lvl[2] < lvl[1], "instrument/artic/muted_and_dead",
                   "level at 0.5 s vs the attack: normal %.4f, muted %.5f, dead %.6f", lvl[0], lvl[1], lvl[2]);
        // Velocity rules: Slap at or above Pop Velocity pops; at or below Ghost Velocity is dead.
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "play_mode", GB_PLAY_POLY);
        gb_param_set_key(gb_inst_params(g_inst), "pop_vel", 100);
        gb_param_set_key(gb_inst_params(g_inst), "ghost_vel", 30);
        gb_inst_note_on(g_inst, 15, 100); // Slap
        gb_inst_note_on(g_inst, 28, 110); int a_hard = gb_inst_string_artic(g_inst, 0);
        gb_inst_note_on(g_inst, 33, 80);  int a_mid = gb_inst_string_artic(g_inst, 1);
        gb_inst_note_on(g_inst, 38, 20);  int a_soft = gb_inst_string_artic(g_inst, 2);
        test_check(a_hard == GB_ART_POP && a_mid == GB_ART_SLAP && a_soft == GB_ART_DEAD, "instrument/artic/velocity",
                   "Slap at velocity 110 -> %d (pop %d), 80 -> %d (slap %d), 20 -> %d (dead %d)", a_hard, GB_ART_POP, a_mid, GB_ART_SLAP, a_soft, GB_ART_DEAD);
        // Keyswitches off: those keys are ordinary notes.
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "ks_on", 0);
        Ev low[] = { {0.0, 0, 26, 100} }; // D1 is below a 4-string's E, still plays (open E): any sound proves it isn't swallowed
        run(low, 1, 0.3);
        double sound = rms(0.05, 0.2);
        gb_inst_note_on(g_inst, 15, 100);
        test_check(sound > 0.01 && gb_inst_articulation(g_inst) == GB_ART_NORMAL, "instrument/artic/keyswitches_off", "rms %.4f, articulation %d", sound, gb_inst_articulation(g_inst));
    }
    // Pickups: a humbucker (the default) is darker than a single coil at the same place -- its two
    // coils cancel the partials they see in opposite phase -- and louder at the fundamental (two coils in series).
    {
        double share[2], fund[2];
        for (int k = 0; k < 2; k++) {
            fresh();
            if (k == 0) gb_param_set_key(gb_inst_params(g_inst), "pickup_type", 1); // single coil; k == 1: the default
            Ev ev[] = { {0.0, 0, 33, 110} };
            run(ev, 1, 0.4);
            double h = 0, lo = 0;
            for (double f = 1000; f < 4000; f *= 1.05) h += mag_at(0.02, 0.3, f);
            for (double f = 50; f < 300; f *= 1.05) lo += mag_at(0.02, 0.3, f);
            share[k] = h / lo; fund[k] = mag_at(0.02, 0.3, 55.0);
        }
        test_check(share[1] < share[0] * 0.85 && fund[1] > fund[0] * 1.25, "instrument/pickup/humbucker",
                   "1-4 kHz share single %.4f, humbucker %.4f; A1 level single %.4f, humbucker %.4f", share[0], share[1], fund[0], fund[1]);
    }
    // Tone stage: Tone 0 is darker (single-coil and displacement pickups); each preamp band moves
    // its own frequency by about its gain; the preamp off changes nothing.
    {
        double hi[2][2]; // [pickup type][tone 100/0]: share of 1-4 kHz in the first 0.3 s
        for (int pt = 0; pt < 2; pt++) for (int t = 0; t < 2; t++) {
            fresh();
            gb_param_set_key(gb_inst_params(g_inst), "pickup_type", pt);
            gb_param_set_key(gb_inst_params(g_inst), "tone", t ? 0 : 100);
            Ev ev[] = { {0.0, 0, 33, 110} };
            run(ev, 1, 0.4);
            double h = 0, lo = 0;
            for (double f = 1000; f < 4000; f *= 1.05) h += mag_at(0.02, 0.3, f);
            for (double f = 50; f < 300; f *= 1.05) lo += mag_at(0.02, 0.3, f);
            hi[pt][t] = h / lo;
        }
        test_check(hi[0][1] < hi[0][0] * 0.5 && hi[1][1] < hi[1][0] * 0.5, "instrument/tone/passive",
                   "1-4 kHz share, tone 100 -> 0: displacement %.4f -> %.4f, single coil %.4f -> %.4f", hi[0][0], hi[0][1], hi[1][0], hi[1][1]);
        // Each band against the flat preamp: A1 (55 Hz, under the 80 Hz bass shelf), its 9th
        // partial (495 Hz, at the 500 Hz mid), its 91st (5 kHz, in the 4 kHz treble shelf).
        double ref[3], got[3]; const char *keys[3] = { "eq_bass", "eq_mid", "eq_treble" }; double fr[3] = { 55.0, 495.0, 5005.0 };
        for (int b = 0; b < 4; b++) {
            fresh();
            gb_param_set_key(gb_inst_params(g_inst), "pickup_type", 0);
            gb_param_set_key(gb_inst_params(g_inst), "preamp", 1);
            if (b > 0) gb_param_set_key(gb_inst_params(g_inst), keys[b - 1], 12);
            Ev ev[] = { {0.0, 0, 33, 110} };
            run(ev, 1, 0.6);
            for (int k = 0; k < 3; k++) { double m = mag_at(0.05, 0.5, fr[k]); if (b == 0) ref[k] = m; else if (k == b - 1) got[k] = m; }
        }
        double db[3]; for (int k = 0; k < 3; k++) db[k] = 20 * log10(got[k] / ref[k]);
        test_check(db[0] > 8 && db[0] < 14 && db[1] > 8 && db[1] < 14 && db[2] > 8 && db[2] < 14, "instrument/tone/preamp_bands",
                   "+12 dB bands measured: bass %+.1f dB at 55 Hz, mid %+.1f dB at 495 Hz, treble %+.1f dB at 5 kHz", db[0], db[1], db[2]);
        // Preamp off: bit-identical to never touching the EQ controls.
        fresh(); Ev ev[] = { {0.0, 0, 33, 110} }; run(ev, 1, 0.3);
        static float ref_l[SR]; memcpy(ref_l, g_l, sizeof(float) * (SR * 3 / 10));
        fresh(); gb_param_set_key(gb_inst_params(g_inst), "eq_bass", 15); gb_param_set_key(gb_inst_params(g_inst), "eq_treble", -15); run(ev, 1, 0.3);
        test_check(memcmp(ref_l, g_l, sizeof(float) * (SR * 3 / 10)) == 0, "instrument/tone/preamp_off_bypasses", "the EQ controls changed the sound with the preamp off");
    }
    // Playing noises: a release thump after note-off; squeak during a slide on a roundwound
    // (far less on a flatwound) and on a 5-fret hammer-on jump; all well below the note.
    {
        // Release: noise energy in the 15 ms after note-off, with Finger Noise 100 vs 0.
        double rel[2];
        for (int k = 0; k < 2; k++) {
            fresh();
            gb_param_set_key(gb_inst_params(g_inst), "finger_noise", k ? 100 : 0);
            Ev ev[] = { {0.0, 0, 33, 110}, {0.5, 1, 33, 0} };
            run(ev, 2, 0.6);
            static float keep[SR]; if (!k) memcpy(keep, g_l, sizeof(float) * SR * 6 / 10);
            if (k) { double d = 0; for (int i = (int)(0.5 * SR); i < (int)(0.515 * SR); i++) d += (g_l[i] - keep[i]) * (g_l[i] - keep[i]); rel[1] = sqrt(d / (0.015 * SR)); }
            rel[0] = rms(0.3, 0.1); // the note itself, for scale (same for both)
        }
        double rel_db = 20 * log10(rel[1] / rel[0]);
        // Slide squeak: 2-5 kHz energy during a Mono slide (E2 -> A2 over ~300 ms), squeak 100 vs 0, round vs flat.
        double sq[3]; // [round squeak 100, round squeak 0, flat squeak 100]
        for (int k = 0; k < 3; k++) {
            fresh();
            gb_param_set_key(gb_inst_params(g_inst), "legato_mode", GB_LEGATO_SLIDE);
            gb_param_set_key(gb_inst_params(g_inst), "slide_time", 300);
            gb_param_set_key(gb_inst_params(g_inst), "squeak", k == 1 ? 0 : 100);
            if (k == 2) gb_param_set_key(gb_inst_params(g_inst), "string_type", GB_STRTYPE_FLAT);
            Ev ev[] = { {0.0, 0, 40, 100}, {0.3, 0, 45, 100} };
            run(ev, 2, 0.7);
            double e = 0; for (double f = 2000; f < 5000; f *= 1.03) e += mag_at(0.32, 0.15, f);
            sq[k] = e;
        }
        // Hammer-on jump of 5 frets: the squeak burst is the difference between squeak 100 and 0.
        double hj_db;
        {
            static float keep[SR];
            for (int k = 0; k < 2; k++) {
                fresh();
                gb_param_set_key(gb_inst_params(g_inst), "squeak", k ? 100 : 0);
                Ev ev[] = { {0.0, 0, 40, 100}, {0.3, 0, 45, 100} };
                run(ev, 2, 0.5);
                if (!k) memcpy(keep, g_l, sizeof(float) * SR / 2);
            }
            double d = 0; for (int i = (int)(0.3 * SR); i < (int)(0.37 * SR); i++) d += (g_l[i] - keep[i]) * (g_l[i] - keep[i]);
            hj_db = 20 * log10(sqrt(d / (0.07 * SR)) / rms(0.3, 0.07) + 1e-12);
        }
        test_check(rel_db < -20 && rel_db > -60, "instrument/noise/release", "release thump %.1f dB relative to the note", rel_db);
        test_check(sq[0] > 3 * sq[1] && sq[2] < 0.5 * sq[0], "instrument/noise/slide_squeak",
                   "2-5 kHz during a slide: round %.4f, no squeak %.4f, flat %.4f", sq[0], sq[1], sq[2]);
        test_check(hj_db < -15 && hj_db > -60, "instrument/noise/shift_squeak", "squeak burst after a 5-fret hammer-on: %.1f dB relative to the note", hj_db);
    }
    // Hammer-ons and pull-offs on one string, small jumps to two octaves: the attack is no louder
    // than a fresh note's, and no sample-to-sample step stands out (the loop's content is resampled
    // to the new length rather than cut, which left a seam that clicked every period).
    {
        int jumps[][2] = { {28, 33}, {28, 40}, {28, 52}, {52, 28} };
        double worst_ratio = 0, worst_step = 0;
        for (int j = 0; j < 4; j++) {
            fresh();
            gb_param_set_key(gb_inst_params(g_inst), "string_pick", 1);
            Ev ev[] = { {0.0, 0, jumps[j][0], 100}, {0.5, 0, jumps[j][1], 100} };
            run(ev, 2, 1.0);
            float pk = 0, later = 0, step = 0;
            for (int i = (int)(0.5 * SR); i < (int)(0.53 * SR); i++) { if (fabsf(g_l[i]) > pk) pk = fabsf(g_l[i]); float d = fabsf(g_l[i] - g_l[i - 1]); if (d > step) step = d; }
            for (int i = (int)(0.6 * SR); i < (int)(1.0 * SR); i++) if (fabsf(g_l[i]) > later) later = fabsf(g_l[i]);
            if (pk / later > worst_ratio) worst_ratio = pk / later;
            if (step / later > worst_step) worst_step = step / later;
        }
        test_check(worst_ratio < 1.6 && worst_step < 0.4, "instrument/legato/no_spike",
                   "worst attack peak %.2fx the note's later peak, worst step %.2fx", worst_ratio, worst_step);
    }
    // Sympathetic resonance: after a short A1 (on the open A string), the open E and D strings
    // ring on (shared partials); after a Bb1 far less does. Measured as the difference between
    // Sympathetic 100 and 0, after the note has been stopped.
    {
        double ring[2];
        static float keep[SR * 2];
        for (int t = 0; t < 2; t++) {
            int note = t ? 34 : 33;
            for (int k = 0; k < 2; k++) {
                fresh();
                gb_param_set_key(gb_inst_params(g_inst), "sympathetic", k ? 100 : 0);
                gb_param_set_key(gb_inst_params(g_inst), "finger_noise", 0);
                Ev ev[] = { {0.0, 0, note, 110}, {0.4, 1, note, 0} };
                run(ev, 2, 1.2);
                if (!k) memcpy(keep, g_l, sizeof(float) * (size_t)(1.2 * SR));
            }
            double d = 0; for (int i = (int)(0.8 * SR); i < (int)(1.2 * SR); i++) d += (g_l[i] - keep[i]) * (g_l[i] - keep[i]);
            ring[t] = sqrt(d / (0.4 * SR));
        }
        test_check(ring[0] > 1e-4 && ring[0] > 2 * ring[1], "instrument/sympathetic",
                   "open strings ringing after the note: A1 %.5f, Bb1 %.5f", ring[0], ring[1]);
    }
    // Poly: with A1 held, C2 (A string fret 3 when free) goes to the E string fret 8, and both
    // ring; a new note forced onto a ringing string replaces it.
    {
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "play_mode", GB_PLAY_POLY);
        Ev ev[] = { {0.0, 0, 33, 100}, {0.3, 0, 36, 100} };
        run(ev, 2, 1.0);
        double a1 = mag_at(0.5, 0.4, hz(33)), c2 = mag_at(0.5, 0.4, hz(36));
        test_check(gb_inst_string_note(g_inst, 0) == 36 && gb_inst_string_note(g_inst, 1) == 33 && a1 > 0.1 * c2,
                   "instrument/poly/chord_spreads", "E string plays %d, A string %d; A1 %.3f, C2 %.3f", gb_inst_string_note(g_inst, 0), gb_inst_string_note(g_inst, 1), a1, c2);
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "play_mode", GB_PLAY_POLY);
        gb_param_set_key(gb_inst_params(g_inst), "string_pick", 1);
        Ev ev2[] = { {0.0, 0, 28, 100}, {0.6, 0, 36, 100} }; // E1 held, then C2 forced onto the E string
        run(ev2, 2, 1.4);
        double before = mag_at(0.1, 0.45, hz(28)), after = mag_at(0.85, 0.45, hz(28));
        test_check(after < before * 0.1, "instrument/poly/one_note_per_string", "E1 %.4f before C2 on its string, %.4f after", before, after);
    }
    // Mono legato: E2 held, G2 hammered on (pitch at once), released back to E2 (pull-off), all on
    // one string; Slide glides instead.
    {
        double up_hammer = 0, up_slide_early = 0;
        for (int mode = 0; mode < 2; mode++) {
            fresh();
            gb_param_set_key(gb_inst_params(g_inst), "play_mode", GB_PLAY_MONO);
            gb_param_set_key(gb_inst_params(g_inst), "legato_mode", mode ? GB_LEGATO_SLIDE : GB_LEGATO_HAMMER);
            gb_param_set_key(gb_inst_params(g_inst), "slide_time", 300);
            gb_param_set_key(gb_inst_params(g_inst), "nonlinear", 0);
            Ev ev[] = { {0.0, 0, 40, 100}, {0.5, 0, 43, 100}, {1.0, 1, 43, 0} };
            run(ev, 3, 1.5);
            double f = peak_freq(0.52, 0.06, hz(42));
            if (mode) up_slide_early = f;
            else {
                up_hammer = peak_freq(0.52, 0.2, hz(43));
                double back = peak_freq(1.05, 0.3, hz(40));
                int str = gb_inst_mono_string(g_inst);
                test_check(fabs(1200 * log2(up_hammer / hz(43))) < 15 && fabs(1200 * log2(back / hz(40))) < 15 && gb_inst_string_note(g_inst, str) == 40,
                           "instrument/mono/hammer_and_pull_off", "after hammer-on %.2f Hz (want %.2f), after pull-off %.2f Hz (want %.2f), string %d plays %d",
                           up_hammer, hz(43), back, hz(40), str, gb_inst_string_note(g_inst, str));
            }
        }
        test_check(up_slide_early < hz(43) * 0.985, "instrument/mono/slide_glides", "20-80 ms into a 300 ms slide: %.2f Hz (target %.2f)", up_slide_early, hz(43));
    }
    // Sustain pedal holds a released note; lifting it releases.
    {
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "play_mode", GB_PLAY_POLY);
        Ev ev[] = { {0.0, 2, 64, 1.0f}, {0.0, 0, 33, 100}, {0.1, 1, 33, 0}, {1.0, 2, 64, 0.0f} };
        run(ev, 4, 1.6);
        double held = rms(0.6, 0.2), after = rms(1.4, 0.1);
        test_check(held > 0.02 && after < held * 0.05, "instrument/sustain_pedal", "level with the pedal %.4f, after lifting %.4f", held, after);
    }
    // Live mute: Mute Source = Mod Wheel; pushing the wheel mid-note chokes it.
    {
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "mute_src", 1);
        Ev ev[] = { {0.0, 0, 33, 100}, {0.5, 2, 1, 1.0f} };
        run(ev, 2, 1.0);
        double before = rms(0.3, 0.1), after = rms(0.8, 0.1);
        test_check(after < before * 0.05, "instrument/live_mute", "level %.4f before the wheel, %.4f 0.3 s after", before, after);
    }
    // Parameters: every key and id resolves, and every value round-trips through saved state.
    {
        GbParams a, b;
        gb_params_default(&a);
        int bad = 0;
        for (int i = 0; i < GB_PARAM_COUNT; i++) {
            const GbParamInfo *pi = &GB_PARAMS[i];
            if (gb_param_by_key(pi->key) != pi || gb_param_by_id(pi->id) != pi) bad++;
            gb_param_set(&a, pi, pi->min + (pi->max - pi->min) * 0.37f);
        }
        char buf[8192];
        size_t len = gb_params_save(&a, buf, sizeof buf);
        bool ok = len < sizeof buf && gb_params_load(&b, buf) && memcmp(&a, &b, sizeof a) == 0;
        test_check(bad == 0 && ok, "instrument/params/state_round_trip", "%d table lookups failed; round trip %s (%zu bytes)", bad, ok ? "ok" : "differs", len);
        float v = -1; const GbParamInfo *ex = gb_param_by_key("exciter");
        test_check(gb_param_parse(ex, "Slap", &v) && v == GB_EXC_SLAP, "instrument/params/parse_choice", "\"Slap\" parsed to %g", v);
    }
    // Fingerprints: a short Mono bass line (hammer-ons) and a Poly slapped octave, at defaults.
    {
        fresh();
        Ev line[] = { {0.0, 0, 28, 110}, {0.25, 0, 31, 100}, {0.5, 1, 31, 0}, {0.75, 1, 28, 0}, {0.9, 0, 33, 90}, {1.2, 1, 33, 0} };
        run(line, 6, 1.6);
        TestHash h; test_hash_init(&h); test_hash_bytes(&h, g_l, sizeof(float) * (SR * 16 / 10)); test_hash_print(&h, "instrument/render/mono_line");
        fresh();
        gb_param_set_key(gb_inst_params(g_inst), "play_mode", GB_PLAY_POLY);
        gb_param_set_key(gb_inst_params(g_inst), "exciter", GB_EXC_SLAP);
        Ev chord[] = { {0.0, 0, 28, 120}, {0.0, 0, 40, 100}, {0.5, 1, 28, 0}, {0.5, 1, 40, 0} };
        run(chord, 4, 1.0);
        test_hash_init(&h); test_hash_bytes(&h, g_l, sizeof(float) * SR); test_hash_print(&h, "instrument/render/slap_octave");
        int bad = 0; for (int i = 0; i < SR; i++) if (!isfinite(g_l[i]) || fabsf(g_l[i]) > 1.0f) bad++;
        test_check(bad == 0, "instrument/render/bounded", "%d samples non-finite or over full scale", bad);
    }
    return test_exit_code();
}
