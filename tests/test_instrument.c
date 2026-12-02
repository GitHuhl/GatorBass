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
static GbInstrument g_inst;
static float g_l[MAX_SAMPLES], g_r[MAX_SAMPLES];

typedef struct { double t; int type; int a; float b; } Ev; // type 0 note on (a note, b velocity), 1 off, 2 cc (a num, b value)
// Renders `seconds` with events, block by block (events apply at the start of their block).
static void run(const Ev *ev, int nev, double seconds) {
    int n = (int)(seconds * SR), e = 0;
    memset(g_l, 0, sizeof(float) * (size_t)n); memset(g_r, 0, sizeof(float) * (size_t)n);
    for (int pos = 0; pos < n; pos += BLOCK) {
        while (e < nev && ev[e].t * SR < pos + BLOCK) {
            if (ev[e].type == 0) gb_inst_note_on(&g_inst, ev[e].a, (int)ev[e].b);
            else if (ev[e].type == 1) gb_inst_note_off(&g_inst, ev[e].a);
            else gb_inst_cc(&g_inst, ev[e].a, ev[e].b);
            e++;
        }
        int len = (n - pos < BLOCK) ? n - pos : BLOCK;
        gb_inst_process(&g_inst, g_l + pos, g_r + pos, len);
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
static double hz(int note) { return 440.0 * pow(2.0, (note - 69) / 12.0); }
static void fresh(void) { gb_inst_init(&g_inst, (float)SR); }

int main(void) {
    // Placement: 4-string bass, Auto. E1 open E string; A1 open A string; C2 A string fret 3;
    // G3 G string fret 12; a note below the lowest string plays the open E string.
    {
        fresh();
        int f1, f2, f3, f4, f5;
        int s1 = gb_inst_place(&g_inst, 28, &f1), s2 = gb_inst_place(&g_inst, 33, &f2), s3 = gb_inst_place(&g_inst, 36, &f3);
        int s4 = gb_inst_place(&g_inst, 55, &f4), s5 = gb_inst_place(&g_inst, 20, &f5);
        test_check(s1 == 0 && f1 == 0 && s2 == 1 && f2 == 0 && s3 == 1 && f3 == 3 && s4 == 3 && f4 == 12 && s5 == 0 && f5 == 0,
                   "instrument/placement/auto", "E1 %d/%d A1 %d/%d C2 %d/%d G3 %d/%d low %d/%d (string/fret)", s1, f1, s2, f2, s3, f3, s4, f4, s5, f5);
        gb_param_set_key(&g_inst.p, "string_pick", 1); // force the E string
        int fe; int se = gb_inst_place(&g_inst, 36, &fe);
        int fa; int sa = gb_inst_place(&g_inst, 26, &fa); // below the E string: falls back
        test_check(se == 0 && fe == 8 && sa == 0 && fa == 0, "instrument/placement/forced", "C2 forced onto string %d fret %d; D1 -> %d/%d", se, fe, sa, fa);
        gb_param_set_key(&g_inst.p, "string_set", GB_SET_BASS5);
        gb_param_set_key(&g_inst.p, "string_pick", 0);
        int fb; int sb = gb_inst_place(&g_inst, 23, &fb);
        test_check(sb == 0 && fb == 0, "instrument/placement/bass5_low_b", "B0 on string %d fret %d", sb, fb);
    }
    // Tunings: Drop (D1 on the open lowest string), Half Down (Eb1 open, E1 at fret 1), Custom
    // BEAD on a 4-string (B0 open on string 1, E1 open on string 2); note names both ways.
    {
        fresh();
        int f, s;
        gb_param_set_key(&g_inst.p, "tuning", GB_TUNING_DROP);
        s = gb_inst_place(&g_inst, 26, &f); int dropok = (s == 0 && f == 0);
        gb_param_set_key(&g_inst.p, "tuning", GB_TUNING_HALF_DOWN);
        int fe; int se = gb_inst_place(&g_inst, 28, &fe); int s2 = gb_inst_place(&g_inst, 27, &f); int halfok = (se == 0 && fe == 1 && s2 == 0 && f == 0);
        gb_param_set_key(&g_inst.p, "tuning", GB_TUNING_CUSTOM);
        const GbParamInfo *n1 = gb_param_by_key("string1_note"); float v;
        bool parsed = gb_param_parse(n1, "B0", &v) && v == 23.0f; gb_param_set(&g_inst.p, n1, v);
        gb_param_set_key(&g_inst.p, "string2_note", 28); gb_param_set_key(&g_inst.p, "string3_note", 33); gb_param_set_key(&g_inst.p, "string4_note", 38);
        int fb; int sb = gb_inst_place(&g_inst, 23, &fb); int fE; int sE = gb_inst_place(&g_inst, 28, &fE);
        char name[16]; gb_param_format(n1, 23.0f, name, sizeof name);
        float fl; bool flat = gb_param_parse(n1, "Bb0", &fl) && fl == 22.0f;
        test_check(dropok && halfok && parsed && sb == 0 && fb == 0 && sE == 1 && fE == 0 && !strcmp(name, "B0") && flat,
                   "instrument/tunings", "drop %d half %d parse %d BEAD: B0 -> %d/%d, E1 -> %d/%d; 23 shows \"%s\"; Bb0 %d", dropok, halfok, parsed, sb, fb, sE, fE, name, flat);
        // The detuned string sounds at its new pitch: Drop D, open low string, plays D1.
        fresh();
        gb_param_set_key(&g_inst.p, "tuning", GB_TUNING_DROP);
        gb_param_set_key(&g_inst.p, "nonlinear", 0);
        Ev ev[] = { {0.0, 0, 26, 100} };
        run(ev, 1, 1.0);
        double fd = peak_freq(0.3, 0.6, hz(26));
        test_check(fabs(1200 * log2(fd / hz(26))) < 3.0 && g_inst.s[0].note == 26, "instrument/drop_d_sounds", "D1 on the dropped string: %.2f Hz (want %.2f)", fd, hz(26));
    }
    // Poly: with A1 held, C2 (A string fret 3 when free) goes to the E string fret 8, and both
    // ring; a new note forced onto a ringing string replaces it.
    {
        fresh();
        gb_param_set_key(&g_inst.p, "play_mode", GB_PLAY_POLY);
        Ev ev[] = { {0.0, 0, 33, 100}, {0.3, 0, 36, 100} };
        run(ev, 2, 1.0);
        double a1 = mag_at(0.5, 0.4, hz(33)), c2 = mag_at(0.5, 0.4, hz(36));
        test_check(g_inst.s[0].note == 36 && g_inst.s[1].note == 33 && a1 > 0.1 * c2,
                   "instrument/poly/chord_spreads", "E string plays %d, A string %d; A1 %.3f, C2 %.3f", g_inst.s[0].note, g_inst.s[1].note, a1, c2);
        fresh();
        gb_param_set_key(&g_inst.p, "play_mode", GB_PLAY_POLY);
        gb_param_set_key(&g_inst.p, "string_pick", 1);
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
            gb_param_set_key(&g_inst.p, "play_mode", GB_PLAY_MONO);
            gb_param_set_key(&g_inst.p, "legato_mode", mode ? GB_LEGATO_SLIDE : GB_LEGATO_HAMMER);
            gb_param_set_key(&g_inst.p, "slide_time", 300);
            gb_param_set_key(&g_inst.p, "nonlinear", 0);
            Ev ev[] = { {0.0, 0, 40, 100}, {0.5, 0, 43, 100}, {1.0, 1, 43, 0} };
            run(ev, 3, 1.5);
            double f = peak_freq(0.52, 0.06, hz(42));
            if (mode) up_slide_early = f;
            else {
                up_hammer = peak_freq(0.52, 0.2, hz(43));
                double back = peak_freq(1.05, 0.3, hz(40));
                int str = g_inst.mono_string;
                test_check(fabs(1200 * log2(up_hammer / hz(43))) < 15 && fabs(1200 * log2(back / hz(40))) < 15 && g_inst.s[str].note == 40,
                           "instrument/mono/hammer_and_pull_off", "after hammer-on %.2f Hz (want %.2f), after pull-off %.2f Hz (want %.2f), string %d plays %d",
                           up_hammer, hz(43), back, hz(40), str, g_inst.s[str].note);
            }
        }
        test_check(up_slide_early < hz(43) * 0.985, "instrument/mono/slide_glides", "20-80 ms into a 300 ms slide: %.2f Hz (target %.2f)", up_slide_early, hz(43));
    }
    // Sustain pedal holds a released note; lifting it releases.
    {
        fresh();
        gb_param_set_key(&g_inst.p, "play_mode", GB_PLAY_POLY);
        Ev ev[] = { {0.0, 2, 64, 1.0f}, {0.0, 0, 33, 100}, {0.1, 1, 33, 0}, {1.0, 2, 64, 0.0f} };
        run(ev, 4, 1.6);
        double held = rms(0.6, 0.2), after = rms(1.4, 0.1);
        test_check(held > 0.02 && after < held * 0.05, "instrument/sustain_pedal", "level with the pedal %.4f, after lifting %.4f", held, after);
    }
    // Live mute: Mute Source = Mod Wheel; pushing the wheel mid-note chokes it.
    {
        fresh();
        gb_param_set_key(&g_inst.p, "mute_src", 1);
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
        gb_param_set_key(&g_inst.p, "play_mode", GB_PLAY_POLY);
        gb_param_set_key(&g_inst.p, "exciter", GB_EXC_SLAP);
        Ev chord[] = { {0.0, 0, 28, 120}, {0.0, 0, 40, 100}, {0.5, 1, 28, 0}, {0.5, 1, 40, 0} };
        run(chord, 4, 1.0);
        test_hash_init(&h); test_hash_bytes(&h, g_l, sizeof(float) * SR); test_hash_print(&h, "instrument/render/slap_octave");
        int bad = 0; for (int i = 0; i < SR; i++) if (!isfinite(g_l[i]) || fabsf(g_l[i]) > 1.0f) bad++;
        test_check(bad == 0, "instrument/render/bounded", "%d samples non-finite or over full scale", bad);
    }
    return test_exit_code();
}
