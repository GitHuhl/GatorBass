// gb_noise.h -- the noises a player makes on a bass, beside the strings themselves: fret squeak
// (a fingertip crossing the winding of a wound string while sliding or shifting position), the
// soft thump of a fretting finger lifting off at the end of a note, and the thud of a ringing
// string being stopped. Synthesized, mixed after the strings.
#ifndef GB_NOISE_H
#define GB_NOISE_H

#define GB_NOISE_EVENTS 8

typedef struct {
    int type;            // 0 free, 1 squeak burst, 2 release thump, 3 stop thud
    int t, len;
    float amp, rate, phase;
    float z[4];          // filter states
} GbNoiseEvent;

typedef struct {
    float sr;
    unsigned int rng;
    GbNoiseEvent ev[GB_NOISE_EVENTS];
    // Continuous slide squeak, one per string.
    float slide_phase[6], slide_z[6][4];
} GbNoise;

void gb_noise_init(GbNoise *nz, float sample_rate);
// A short squeak: the hand shifting `frets` along a wound string (amp 0..1).
void gb_noise_squeak(GbNoise *nz, float frets, float amp);
// A fretting finger lifting off (type 2) or a ringing string being stopped (type 3).
void gb_noise_thump(GbNoise *nz, int type, float amp);
// One sample of string `str`'s slide squeak while it glides at `semis_per_sec` (amp 0..1).
float gb_noise_slide(GbNoise *nz, int str, float semis_per_sec, float amp);
// Adds every event in flight to out_l/out_r.
void gb_noise_process(GbNoise *nz, float *out_l, float *out_r, int n);

#endif // GB_NOISE_H
