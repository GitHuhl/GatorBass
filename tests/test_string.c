// test_string.c -- the string model on its own (src/engine/gb_string.c), at 44.1, 48 and 96 kHz:
// tuning across the bass range and beyond, decay and release times, the same sound at every
// sample rate, the harmonic-node touch, the palm mute (and moving it without clicks), string
// materials, hammer-ons, slap and pop, re-plucking a ringing string, the fretted-position tone, no built-in tremolo, and every
// exciter stable with every control at its minimum and maximum. Pass/fail checks only.
#include "engine/gb_string.h"
#include "test_common.h"

#include <stddef.h>
#include <stdlib.h>

static GbString g_s;
#define N_MAX (96000 * 3)
static float g_buf[N_MAX];
static float g_sr = 48000.0f;

// Renders n samples of one note; released from sample `release_at` on.
static void render(const GbStringParams *sp, double hz, int n, int release_at, int velocity) {
    gb_string_init(&g_s, g_sr, 1);
    gb_string_note_on(&g_s, sp, (float)hz, velocity, 1.0f, 0.5f);
    for (int i = 0; i < n; i++) {
        float l, r;
        g_buf[i] = gb_string_process(&g_s, sp, (float)hz, i >= release_at, 0.0f, &l, &r);
    }
}

// Magnitude of frequency f over g_buf[from, from+n) (Hann window).
static double mag_at(int from, int n, double f) {
    double re = 0, im = 0;
    for (int i = 0; i < n; i++) {
        double w = 0.5 - 0.5 * cos(2 * M_PI * i / (n - 1));
        re += w * g_buf[from + i] * cos(2 * M_PI * f * i / g_sr);
        im += w * g_buf[from + i] * sin(2 * M_PI * f * i / g_sr);
    }
    return sqrt(re * re + im * im);
}
// Strongest frequency within +-3% of `near` (coarse scan, then a fine one).
static double peak_freq(int from, int n, double near) {
    double best = 0, bf = near;
    for (double f = near * 0.97; f <= near * 1.03; f += near * 0.0005) { double m = mag_at(from, n, f); if (m > best) { best = m; bf = f; } }
    double c = bf;
    for (double f = c - near * 0.0005; f <= c + near * 0.0005; f += near * 0.00002) { double m = mag_at(from, n, f); if (m > best) { best = m; bf = f; } }
    return bf;
}
static double rms(int from, int n) { double s = 0; for (int i = from; i < from + n; i++) s += (double)g_buf[i] * g_buf[i]; return sqrt(s / n); }
static int S(double seconds) { return (int)(seconds * g_sr); }

static GbStringParams plain(void) {
    GbStringParams sp; gb_string_default_params(&sp);
    sp.pol_detune = sp.pol_coupling = sp.pol_width = 0; sp.nonlinear = 0; sp.body = 0; sp.stiffness = 0;
    return sp;
}

static void check_rate(float sr) {
    g_sr = sr;
    char name[96];
    // 1. Tuning: the fundamental within 1 cent from B0 to E7, at two dampings.
    float dampings[2] = { 45.0f, 90.0f };
    for (int d = 0; d < 2; d++) {
        GbStringParams sp = plain(); sp.damping = dampings[d];
        double worst = 0; int worst_key = 0;
        for (int key = 23; key <= 100; key += 7) {
            double hz = 440.0 * pow(2.0, (key - 69) / 12.0);
            render(&sp, hz, S(1.0), N_MAX, 100);
            double c = 1200.0 * log2(peak_freq(S(0.1), S(0.5), hz) / hz);
            if (fabs(c) > fabs(worst)) { worst = c; worst_key = key; }
        }
        snprintf(name, sizeof name, "string/%gk/tuning/damping_%d", sr / 1000, (int)dampings[d]);
        test_check(fabs(worst) < 1.0, name, "worst fundamental error %+.2f cents (MIDI %d)", worst, worst_key);
    }
    // 2. Decay: with key tracking off, 60 dB in about Decay seconds (within 25%).
    {
        GbStringParams sp = plain(); sp.decay = 1.5f; sp.decay_keytrack = 0;
        render(&sp, 261.63, S(2.5), N_MAX, 100);
        double t60 = 60.0 / (20.0 * log10(rms(S(0.1), S(0.1)) / rms(S(1.1), S(0.1))));
        snprintf(name, sizeof name, "string/%gk/decay_time", sr / 1000);
        test_check(t60 > 1.5 * 0.75 && t60 < 1.5 * 1.25, name, "measured T60 %.2f s for Decay 1.5 s", t60);
    }
    // 3. Release: once released, it dies far faster than while held.
    {
        GbStringParams sp = plain(); sp.decay = 8.0f; sp.release = 0.2f;
        render(&sp, 98.0, S(1.0), S(0.2), 100);
        double held = rms(S(0.1), S(0.05)), later = rms(S(0.6), S(0.05));
        snprintf(name, sizeof name, "string/%gk/release_damps", sr / 1000);
        test_check(later < held * 0.02, name, "0.4 s after release the level is %.1f%% of the held level", 100.0 * later / held);
    }
    // 4. Harmonic node at 1/2: the fundamental is damped, the 2nd partial rings.
    {
        GbStringParams sp = plain(); sp.decay = 6.0f;
        render(&sp, 146.83, S(1.0), N_MAX, 100);
        double free_ratio = mag_at(S(0.2), S(0.5), 146.83) / mag_at(S(0.2), S(0.5), 293.66);
        sp.harmonic_node = 2; sp.harmonic_amt = 80;
        render(&sp, 146.83, S(1.0), N_MAX, 100);
        double touched_ratio = mag_at(S(0.2), S(0.5), 146.83) / mag_at(S(0.2), S(0.5), 293.66);
        snprintf(name, sizeof name, "string/%gk/harmonic_node", sr / 1000);
        test_check(touched_ratio < free_ratio * 0.1, name, "fundamental/2nd ratio %.3f touched vs %.3f free", touched_ratio, free_ratio);
    }
    // 5. Mute: Mute 100 cuts a ringing A1 to well under a second; moving the mute on and off
    //    every 125 ms never steps more than the open note itself does.
    {
        GbStringParams sp; gb_string_default_params(&sp);
        render(&sp, 55.0, S(3.0), N_MAX, 100);
        double open_t60 = 60.0 / (20.0 * log10(rms(S(0.2), S(0.05)) / rms(S(1.5), S(0.05))) / 1.3);
        sp.mute = 100;
        render(&sp, 55.0, S(1.0), N_MAX, 100);
        double muted_t60 = 60.0 / (20.0 * log10(rms(S(0.05), S(0.05)) / rms(S(0.2), S(0.05))) / 0.15);
        snprintf(name, sizeof name, "string/%gk/mute_decay", sr / 1000);
        test_check(muted_t60 < 0.5 && open_t60 > 5.0, name, "T60 open %.2f s, Mute 100 %.3f s", open_t60, muted_t60);
        sp.mute = 0; double steps[2];
        for (int pass = 0; pass < 2; pass++) {
            gb_string_init(&g_s, g_sr, 1);
            gb_string_note_on(&g_s, &sp, 82.41f, 100, 1.0f, 0.5f);
            double mx = 0; float prev = 0;
            for (int i = 0; i < S(1.5); i++) {
                float l, r, ext = (pass && ((i / S(0.125)) & 1)) ? 1.0f : 0.0f;
                float y = gb_string_process(&g_s, &sp, 82.41f, false, ext, &l, &r);
                if (i > S(0.1) && fabsf(y - prev) > mx) mx = fabsf(y - prev);
                prev = y;
            }
            steps[pass] = mx;
        }
        snprintf(name, sizeof name, "string/%gk/mute_no_clicks", sr / 1000);
        test_check(steps[1] <= steps[0] * 1.1, name, "largest step %.4f with the mute moving vs %.4f open", steps[1], steps[0]);
    }
}

// The same note sounds the same at every rate: decay time and level within 10%.
static void check_rate_consistency(void) {
    float rates[3] = { 44100.0f, 48000.0f, 96000.0f };
    double t60[3], lvl[3];
    for (int k = 0; k < 3; k++) {
        g_sr = rates[k];
        GbStringParams sp; gb_string_default_params(&sp);
        render(&sp, 55.0, S(2.5), N_MAX, 100);
        lvl[k] = rms(S(0.1), S(0.2));
        t60[k] = 60.0 / (20.0 * log10(rms(S(0.2), S(0.1)) / rms(S(2.0), S(0.1))) / 1.8);
    }
    double tmax = fmax(t60[0], fmax(t60[1], t60[2])), tmin = fmin(t60[0], fmin(t60[1], t60[2]));
    double lmax = fmax(lvl[0], fmax(lvl[1], lvl[2])), lmin = fmin(lvl[0], fmin(lvl[1], lvl[2]));
    test_check(tmax < tmin * 1.1 && lmax < lmin * 1.1, "string/sample_rate_consistency",
               "T60 %.2f/%.2f/%.2f s, level %.3f/%.3f/%.3f at 44.1/48/96 kHz", t60[0], t60[1], t60[2], lvl[0], lvl[1], lvl[2]);
}

// Struck exciters (hammer, slap) sound at the same level at every rate: within 10%.
static void check_struck_rate_consistency(void) {
    const float rates[3] = { 44100.0f, 48000.0f, 96000.0f };
    const int exc[2] = { GB_EXC_HAMMER, GB_EXC_SLAP };
    const char *names[2] = { "hammer", "slap" };
    for (int e = 0; e < 2; e++) {
        double lvl[3];
        for (int k = 0; k < 3; k++) {
            g_sr = rates[k];
            GbStringParams sp; gb_string_default_params(&sp); sp.exciter = (float)exc[e];
            render(&sp, 55.0, S(1.0), N_MAX, 100);
            lvl[k] = rms(0, S(1.0));
        }
        double lmax = fmax(lvl[0], fmax(lvl[1], lvl[2])), lmin = fmin(lvl[0], fmin(lvl[1], lvl[2]));
        char name[96]; snprintf(name, sizeof name, "string/%s_rate_consistency", names[e]);
        test_check(lmax < lmin * 1.1, name, "level %.3f/%.3f/%.3f at 44.1/48/96 kHz", lvl[0], lvl[1], lvl[2]);
    }
}

// Re-plucking a string that is still ringing (same note, a few frets up, an octave up) is no
// brighter than a fresh pluck of the new note: no click from what was ringing.
static double hf_after(const GbStringParams *sp, double f1, double f2, float lf2) {
    float l, r, prev = 0.0f; double hf = 0;
    gb_string_init(&g_s, g_sr, 1);
    if (f1 > 0) {
        gb_string_note_on(&g_s, sp, (float)f1, 100, 1.0f, 0.8f);
        for (int i = 0; i < S(0.5); i++) prev = gb_string_process(&g_s, sp, (float)f1, false, 0.0f, &l, &r);
    }
    gb_string_note_on(&g_s, sp, (float)f2, 100, lf2, 0.8f);
    for (int i = 0; i < S(0.2); i++) { float m = gb_string_process(&g_s, sp, (float)f2, false, 0.0f, &l, &r); hf += (m - prev) * (m - prev); prev = m; }
    return hf;
}
static void check_repluck(float sr) {
    g_sr = sr;
    GbStringParams sp; gb_string_default_params(&sp);
    const double to[3] = { 41.2, 49.0, 82.4 };
    const float lf[3] = { 1.0f, 0.84f, 0.5f };
    double worst = 0; int wi = 0;
    for (int k = 0; k < 3; k++) {
        double ratio = hf_after(&sp, 41.2, to[k], lf[k]) / hf_after(&sp, 0, to[k], lf[k]);
        if (ratio > worst) { worst = ratio; wi = k; }
    }
    char name[96]; snprintf(name, sizeof name, "string/%gk/repluck_no_click", sr / 1000);
    test_check(worst < 1.5, name, "re-pluck to %.1f Hz has %.1fx a fresh pluck's high-frequency energy", to[wi], worst);
}

static void check_instrument_features(void) {
    g_sr = 48000.0f;
    // Release without a squeak: releasing a low note (where it was worst) must not swing the
    // loop length -- it once moved ~150 samples on an E1 as the damper came in.
    {
        GbStringParams sp; gb_string_default_params(&sp);
        double worst = 0, worst_hz = 0;
        const double notes[] = { 41.2, 55.0, 110.0 };
        for (int k = 0; k < 3; k++) {
            gb_string_init(&g_s, g_sr, 1);
            gb_string_note_on(&g_s, &sp, (float)notes[k], 100, 1.0f, 0.5f);
            float lo = 1e9f, hi = 0.0f;
            for (int i = 0; i < S(1.0); i++) {
                float l, r; gb_string_process(&g_s, &sp, (float)notes[k], i >= S(0.5), 0.0f, &l, &r);
                if (i >= S(0.5)) { float d = g_s.pol[0].d_cur; if (d < lo) lo = d; if (d > hi) hi = d; }
            }
            if (hi - lo > worst) { worst = hi - lo; worst_hz = notes[k]; }
        }
        test_check(worst < 5.0, "string/release_keeps_length", "the loop length moved %.1f samples during the release of the %.1f Hz note", worst, worst_hz);
    }
    // Pitch bend without crunch: a +-2 semitone, 2 Hz bend makes no more clicks (largest second
    // difference) than the unbent note beyond what the higher pitch itself explains.
    {
        GbStringParams sp; gb_string_default_params(&sp);
        double clicks[2];
        for (int bend = 0; bend < 2; bend++) {
            gb_string_init(&g_s, g_sr, 1);
            gb_string_note_on(&g_s, &sp, 55.0f, 100, 1.0f, 0.5f);
            double m = 0; float p1 = 0, p2 = 0;
            for (int i = 0; i < S(1.0); i++) {
                float l, r; double f = 55.0 * (bend ? pow(2.0, 2.0 * sin(2 * M_PI * 2.0 * i / g_sr) / 12.0) : 1.0);
                float y = gb_string_process(&g_s, &sp, (float)f, false, 0.0f, &l, &r);
                if (i > S(0.3)) { double d2 = fabs(y - 2 * p1 + p2); if (d2 > m) m = d2; }
                p2 = p1; p1 = y;
            }
            clicks[bend] = m;
        }
        test_check(clicks[1] < clicks[0] * 1.6, "string/bend_smooth", "largest 2nd difference %.5f bent vs %.5f unbent", clicks[1], clicks[0]);
    }
    // String materials: flatwound loses its highs far faster; a dead string sustains less.
    {
        double hl[2], t60[2];
        for (int k = 0; k < 2; k++) {
            GbStringParams sp; gb_string_default_params(&sp); if (k) sp.string_type = GB_STRTYPE_FLAT;
            render(&sp, 55.0, S(1.0), N_MAX, 100);
            double lo = 0, hi = 0;
            for (int n = 1; n <= 4; n++) lo += mag_at(S(0.5), S(0.1), n * 55.0);
            for (int n = 8; n <= 16; n++) hi += mag_at(S(0.5), S(0.1), n * 55.0);
            hl[k] = hi / lo;
        }
        for (int k = 0; k < 2; k++) {
            GbStringParams sp; gb_string_default_params(&sp); sp.string_age = k ? 100.0f : 0.0f;
            render(&sp, 55.0, S(2.5), N_MAX, 100);
            t60[k] = 60.0 / (20.0 * log10(rms(S(0.2), S(0.1)) / rms(S(2.0), S(0.1))) / 1.8);
        }
        test_check(hl[1] < hl[0] * 0.4 && t60[1] < t60[0] * 0.8, "string/string_types",
                   "highs/lows at 0.5 s: flat %.4f vs round %.4f; T60 old %.2f s vs new %.2f s", hl[1], hl[0], t60[1], t60[0]);
    }
    // Hammer-on and pull-off: the pitch changes at once without restarting the note.
    {
        GbStringParams sp; gb_string_default_params(&sp); sp.nonlinear = 0;
        gb_string_init(&g_s, g_sr, 1);
        gb_string_note_on(&g_s, &sp, 82.41f, 100, 1.0f, 0.5f);
        for (int i = 0; i < S(1.5); i++) {
            float l, r; double hz = (i >= S(0.5) && i < S(1.0)) ? 98.0 : 82.41;
            if (i == S(0.5)) gb_string_legato(&g_s, &sp, 98.0f, 100, 0.84f, 1);
            if (i == S(1.0)) gb_string_legato(&g_s, &sp, 82.41f, 100, 1.0f, 2);
            g_buf[i] = gb_string_process(&g_s, &sp, (float)hz, false, 0.0f, &l, &r);
        }
        double up = 1200.0 * log2(peak_freq(S(0.51), S(0.2), 98.0) / 98.0), down = 1200.0 * log2(peak_freq(S(1.01), S(0.2), 82.41) / 82.41);
        double before = rms(S(0.45), S(0.05)), after = rms(S(0.505), S(0.05));
        test_check(fabs(up) < 5.0 && fabs(down) < 5.0 && after > 0.4 * before, "string/hammer_on",
                   "pitch after hammer-on %+.1f c, after pull-off %+.1f c; level %.3f -> %.3f", up, down, before, after);
    }
    // Slap and pop: a slap's first 40 ms are far brighter than a pluck's and the rattle is gone
    // by 150 ms; peaks stay well inside the safety limit.
    {
        double early[3], late[3]; float peak[3];
        int exc[3] = { GB_EXC_PLUCK, GB_EXC_SLAP, GB_EXC_POP };
        for (int k = 0; k < 3; k++) {
            GbStringParams sp; gb_string_default_params(&sp); sp.exciter = (float)exc[k];
            render(&sp, 55.0, S(1.0), N_MAX, 110);
            double lo = 0, hi = 0, lo2 = 0, hi2 = 0;
            for (double f = 30; f < 500; f *= 1.05) { lo += mag_at(0, S(0.04), f); lo2 += mag_at(S(0.15), S(0.04), f); }
            for (double f = 2000; f < 8000; f *= 1.05) { hi += mag_at(0, S(0.04), f); hi2 += mag_at(S(0.15), S(0.04), f); }
            early[k] = hi / lo; late[k] = hi2 / lo2;
            peak[k] = 0; for (int i = 0; i < S(1.0); i++) if (fabsf(g_buf[i]) > peak[k]) peak[k] = fabsf(g_buf[i]);
        }
        test_check(early[1] > 10.0 * early[0] && late[1] < early[1] * 0.2 && peak[1] < 2.5f && peak[2] < 2.5f, "string/slap_pop",
                   "highs share: pluck %.4f, slap %.4f -> %.4f at 150 ms; peaks pluck %.2f slap %.2f pop %.2f", early[0], early[1], late[1], peak[0], peak[1], peak[2]);
    }
    // Fretted position: A2 high up the thickest string is darker than near the nut on the thinnest.
    {
        GbStringParams sp; gb_string_default_params(&sp);
        double h3[2]; float lf[2] = { 0.891f, 0.375f }, gg[2] = { 0.0f, 1.0f };
        for (int k = 0; k < 2; k++) {
            gb_string_init(&g_s, g_sr, 1);
            gb_string_note_on(&g_s, &sp, 110.0f, 100, lf[k], gg[k]);
            for (int i = 0; i < S(1.0); i++) { float l, r; g_buf[i] = gb_string_process(&g_s, &sp, 110.0f, false, 0.0f, &l, &r); }
            h3[k] = 20.0 * log10(mag_at(S(0.1), S(0.2), 330.0) / mag_at(S(0.1), S(0.2), 110.0));
        }
        test_check(h3[1] < h3[0] - 10.0, "string/string_choice", "3rd harmonic vs fundamental: G string fret 2 %.1f dB, E string fret 17 %.1f dB", h3[0], h3[1]);
    }
    // No built-in tremolo at defaults: the amplitude envelope never swings more than +-1.5 dB (0.2-8 Hz).
    {
        const double notes[] = { 41.2, 55.0, 110.0, 220.0 };
        double worst = 0, worst_rate = 0, worst_note = 0;
        for (int k = 0; k < 4; k++) {
            GbStringParams sp; gb_string_default_params(&sp);
            render(&sp, notes[k], S(3.0), N_MAX, 100);
            // 50 ms windows: longer than two periods of the lowest note, so the envelope doesn't
            // ripple at the note's own period. Tremolo rates 0.2-8 Hz.
            int W = S(0.05), M = S(3.0) / W, a = 4; double env[400], sx = 0, sy = 0, sxx = 0, sxy = 0; int n = 0;
            for (int m = 0; m < M; m++) env[m] = 20 * log10(rms(m * W, W) + 1e-12);
            for (int m = a; m < M; m++, n++) { sx += m; sy += env[m]; sxx += (double)m * m; sxy += m * env[m]; }
            double sl = (n * sxy - sx * sy) / (n * sxx - sx * sx), ic = (sy - sl * sx) / n;
            for (double f = 0.2; f <= 8.0; f += 0.05) {
                double re = 0, im = 0;
                for (int m = a; m < M; m++) { double r = env[m] - (ic + sl * m); re += r * cos(2 * M_PI * f * m * 0.05); im += r * sin(2 * M_PI * f * m * 0.05); }
                double amp = 2 * sqrt(re * re + im * im) / (M - a);
                if (amp > worst) { worst = amp; worst_rate = f; worst_note = notes[k]; }
            }
        }
        test_check(worst < 1.5, "string/no_tremolo", "amplitude swings +-%.2f dB at %.2f Hz on the %.0f Hz note", worst, worst_rate, worst_note);
    }
}

// Every exciter, every control at its minimum and its maximum, lowest/middle/highest notes, at
// 44.1 and 96 kHz: always finite and bounded.
static void check_extremes(void) {
    const size_t offs[] = { offsetof(GbStringParams, exc_hardness), offsetof(GbStringParams, exc_bright), offsetof(GbStringParams, exc_vel_bright),
        offsetof(GbStringParams, exc_noise), offsetof(GbStringParams, bow_pressure), offsetof(GbStringParams, bow_speed),
        offsetof(GbStringParams, pluck_pos), offsetof(GbStringParams, pickup_pos), offsetof(GbStringParams, pickup2_pos),
        offsetof(GbStringParams, pickup_mix), offsetof(GbStringParams, pickup_type), offsetof(GbStringParams, pickup_res),
        offsetof(GbStringParams, pickup_q), offsetof(GbStringParams, decay), offsetof(GbStringParams, damping),
        offsetof(GbStringParams, decay_keytrack), offsetof(GbStringParams, release), offsetof(GbStringParams, stiffness),
        offsetof(GbStringParams, nonlinear), offsetof(GbStringParams, harmonic_node), offsetof(GbStringParams, harmonic_amt),
        offsetof(GbStringParams, buzz), offsetof(GbStringParams, pol_detune), offsetof(GbStringParams, pol_coupling),
        offsetof(GbStringParams, pol_width), offsetof(GbStringParams, body), offsetof(GbStringParams, body_size),
        offsetof(GbStringParams, mute), offsetof(GbStringParams, string_type), offsetof(GbStringParams, string_age),
        offsetof(GbStringParams, legato_amt) };
    const float lo[] = {0,0,0,0,0,0, 1,1,1,0,0,500,0, 0.05f,0,0,0.01f,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
                hi[] = {100,100,100,100,100,100, 50,50,50,100,1,8000,100, 30,100,100,10,100,100,9,100,100,20,100,100,100,100,100,3,100,100};
    const double notes[] = { 27.5, 261.63, 4186.0 };
    const float rates[2] = { 44100.0f, 96000.0f };
    int bad = 0; float peak = 0;
    for (int r = 0; r < 2; r++) for (int ex = 0; ex < GB_EXC_COUNT; ex++) for (int extreme = 0; extreme < 2; extreme++) for (int k = 0; k < 3; k++) {
        g_sr = rates[r];
        GbStringParams sp; gb_string_default_params(&sp); sp.exciter = (float)ex;
        for (size_t i = 0; i < sizeof offs / sizeof offs[0]; i++) *(float *)((char *)&sp + offs[i]) = extreme ? hi[i] : lo[i];
        render(&sp, notes[k], S(0.5), S(0.4), 127);
        for (int i = 0; i < S(0.5); i++) { if (!isfinite(g_buf[i])) bad++; else if (fabsf(g_buf[i]) > peak) peak = fabsf(g_buf[i]); }
    }
    test_check(bad == 0 && peak < 4.5f, "string/stable_at_extremes", "%d non-finite samples, peak %.3f", bad, peak);
}

int main(void) {
    check_rate(44100.0f);
    check_rate(48000.0f);
    check_rate(96000.0f);
    check_rate_consistency();
    check_struck_rate_consistency();
    check_repluck(44100.0f);
    check_repluck(48000.0f);
    check_repluck(96000.0f);
    check_instrument_features();
    check_extremes();
    return test_exit_code();
}
