// gb_noise.c -- playing noises (see gb_noise.h).
//
// Squeak: a wound string's outer winding is a row of ridges (~35 per fret on a bass string); a
// fingertip sliding over them plucks them one after another, so the squeak is a train of tiny
// noise clicks at (frets per second x 35) -- a pitched "zip" that rises with slide speed --
// band-passed where real string squeak lives (2-5 kHz). Release: a short low thump plus a tiny
// click as the fingertip leaves the string. Stop: a duller, longer thud.
#include "instrument/gb_noise.h"

#include <math.h>
#include <string.h>

#define WINDINGS_PER_FRET 35.0f

static inline float rnd(unsigned int *s) { *s = *s * 1664525u + 1013904223u; return (float)(*s >> 8) * (1.0f / 8388608.0f) - 1.0f; }

// State-variable band-pass (z[0], z[1]); f in Hz, q ~ 0.5..4.
static inline float svf_bp(float *z, float x, float f, float q, float sr) {
    float g = tanf(3.14159265f * fminf(f, 0.45f * sr) / sr), k = 1.0f / q;
    float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1;
    float v1 = a1 * z[0] + a2 * (x - z[1]);
    float v2 = z[1] + g * v1;
    z[0] = 2.0f * v1 - z[0]; z[1] = 2.0f * v2 - z[1];
    return v1;
}
static inline float onepole_lp(float *z, float x, float f, float sr) {
    float k = 1.0f - expf(-2.0f * 3.14159265f * f / sr);
    *z += k * (x - *z);
    return *z;
}

void gb_noise_init(GbNoise *nz, float sample_rate) {
    memset(nz, 0, sizeof(*nz));
    nz->sr = sample_rate;
    nz->rng = 0x2545F491u;
}

static GbNoiseEvent *slot(GbNoise *nz) {
    int best = 0;
    for (int i = 0; i < GB_NOISE_EVENTS; i++) {
        if (nz->ev[i].type == 0) return &nz->ev[i];
        if (nz->ev[i].t > nz->ev[best].t) best = i; // all busy: replace the oldest
    }
    return &nz->ev[best];
}

void gb_noise_squeak(GbNoise *nz, float frets, float amp) {
    if (amp <= 0.0f || frets <= 0.0f) return;
    GbNoiseEvent *e = slot(nz);
    memset(e, 0, sizeof(*e));
    e->type = 1; e->len = (int)(0.07f * nz->sr); e->amp = amp;
    e->rate = fminf(1500.0f, frets / 0.07f * WINDINGS_PER_FRET * 0.5f); // the shift takes ~70 ms
}

void gb_noise_thump(GbNoise *nz, int type, float amp) {
    if (amp <= 0.0f) return;
    GbNoiseEvent *e = slot(nz);
    memset(e, 0, sizeof(*e));
    e->type = type; e->amp = amp;
    e->len = (int)((type == 2 ? 0.015f : 0.03f) * nz->sr);
}

// A train of clicks at `rate` Hz shaped from noise: the zip of the winding.
static inline float zip(unsigned int *rng, float *phase, float rate, float sr) {
    *phase += rate / sr;
    if (*phase >= 1.0f) *phase -= floorf(*phase);
    float c = 0.5f - 0.5f * cosf(6.2831853f * *phase);
    return rnd(rng) * c * c * c;
}

float gb_noise_slide(GbNoise *nz, int str, float semis_per_sec, float amp) {
    if (amp <= 0.0f || semis_per_sec < 0.5f || str < 0 || str >= 6) return 0.0f;
    float rate = fminf(2000.0f, semis_per_sec * WINDINGS_PER_FRET);
    float x = zip(&nz->rng, &nz->slide_phase[str], rate, nz->sr);
    float y = svf_bp(&nz->slide_z[str][0], x, 2800.0f, 1.5f, nz->sr) + 0.5f * svf_bp(&nz->slide_z[str][2], x, 5000.0f, 2.0f, nz->sr);
    return y * amp * fminf(1.0f, semis_per_sec / 15.0f) * 0.05f;
}

void gb_noise_process(GbNoise *nz, float *out_l, float *out_r, int n) {
    for (int i = 0; i < GB_NOISE_EVENTS; i++) {
        GbNoiseEvent *e = &nz->ev[i];
        if (!e->type) continue;
        for (int k = 0; k < n && e->t < e->len; k++, e->t++) {
            float ph = (float)e->t / (float)e->len, y;
            if (e->type == 1) { // squeak burst: rises and falls over the shift
                float env = sinf(3.14159265f * ph);
                float x = zip(&nz->rng, &e->phase, e->rate * (0.6f + 0.8f * ph), nz->sr);
                y = (svf_bp(&e->z[0], x, 2800.0f, 1.5f, nz->sr) + 0.5f * svf_bp(&e->z[2], x, 5000.0f, 2.0f, nz->sr)) * env * 0.05f;
            } else if (e->type == 2) { // finger release: low thump + a tiny click in its first 2 ms
                float env = expf(-6.0f * ph);
                y = onepole_lp(&e->z[0], rnd(&nz->rng), 500.0f, nz->sr) * env * 0.08f;
                if (e->t < (int)(0.002f * nz->sr)) y += svf_bp(&e->z[1], rnd(&nz->rng), 3000.0f, 1.0f, nz->sr) * 0.02f;
            } else { // stop: a duller, longer thud
                float env = expf(-5.0f * ph);
                y = onepole_lp(&e->z[0], onepole_lp(&e->z[1], rnd(&nz->rng), 300.0f, nz->sr), 300.0f, nz->sr) * env * 0.12f;
            }
            y *= e->amp;
            out_l[k] += y; out_r[k] += y;
        }
        if (e->t >= e->len) e->type = 0;
    }
}
