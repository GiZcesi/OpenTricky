/*
 * music_air.c -- the game's "in the air" sound, for custom music.
 * See music_air.h.
 */
#include "music_air.h"

#include <math.h>
#include <string.h>

#define PI 3.14159265358979323846

/* On the ground the filter is out of the way; fully in the air the bass is
 * gone, the mids lighter, and the music a little quieter. A small lift at
 * the cutoff (Q above 0.707) keeps it airy rather than hollow. */
#define GROUND_CUTOFF_HZ   20.0
#define AIR_CUTOFF_HZ      650.0
#define AIR_DIP_DB         -1.5
#define GROUND_Q           0.7071      /* flat on the ground */
#define AIR_Q              1.0         /* a slight lift at the cutoff in the air */
#define MAX_STRENGTH       2.0f

/* The fuzz: in the air the thinned music is pushed into a soft clipper
 * (tanh) and blended back with the clean sound, then its fizz is rounded
 * off by a gentle treble cut. Quiet parts stay as they are; the louder
 * parts grow a warm edge. */
#define FUZZ_DRIVE         12.0        /* how hard the clipper is pushed, fully in the air */
#define FUZZ_MIX           0.65        /* how much of the fuzz is heard, fully in the air */
#define FUZZ_MAKEUP_DB     2.5         /* the clipper rounds the peaks off: this gives the level back */
#define GROUND_TREBLE_HZ   18000.0
#define AIR_TREBLE_HZ      7000.0
#define STEP_FRAMES        64          /* the filter is worked out again this often */
#define OFF_BELOW          0.002f      /* amounts this small: the filter is skipped */

void music_air_init(MusicAir *air, int sample_rate, float strength)
{
    memset(air, 0, sizeof *air);
    air->sample_rate = sample_rate > 0 ? sample_rate : 44100;
    if (!(strength >= 0.0f)) strength = 1.0f;          /* also NaN */
    air->strength = strength > MAX_STRENGTH ? MAX_STRENGTH : strength;
}

/* Eases in and out (smoothstep), so a take-off and a landing start and end
 * gently instead of with a corner. */
static double ease(double x)
{
    return x * x * (3.0 - 2.0 * x);
}

typedef struct {
    double b0, b1, b2, a1, a2;     /* the high-pass */
    double drive, mix, makeup;     /* the fuzz */
    double treble;                 /* the treble cut: the one-pole's share of each new sample */
} HighPass;

/* A second-order high-pass at `amount` of the way from the ground cutoff to
 * the air cutoff (on a log scale, as the ear hears pitch), with the dip. */
static HighPass high_pass_for(const MusicAir *air, float amount)
{
    HighPass f;
    double depth = ease(amount) * air->strength;      /* 0 .. strength */
    double cutoff = GROUND_CUTOFF_HZ * pow(AIR_CUTOFF_HZ / GROUND_CUTOFF_HZ, depth);
    double gain = pow(10.0, AIR_DIP_DB * depth / 20.0);
    double q = GROUND_Q + (AIR_Q - GROUND_Q) * (depth > 1.0 ? 1.0 : depth);
    double w, c, alpha, a0;

    if (cutoff > 0.45 * air->sample_rate) cutoff = 0.45 * air->sample_rate;
    w = 2.0 * PI * cutoff / air->sample_rate;
    c = cos(w);
    alpha = sin(w) / (2.0 * q);
    a0 = 1.0 + alpha;

    f.b0 = gain * (1.0 + c) / 2.0 / a0;
    f.b1 = gain * -(1.0 + c) / a0;
    f.b2 = gain * (1.0 + c) / 2.0 / a0;
    f.a1 = -2.0 * c / a0;
    f.a2 = (1.0 - alpha) / a0;

    f.drive = 1.0 + (FUZZ_DRIVE - 1.0) * depth;
    f.mix = FUZZ_MIX * (depth > 1.0 ? 1.0 : depth);
    f.makeup = pow(10.0, FUZZ_MAKEUP_DB * (depth > 1.0 ? 1.0 : depth) / 20.0);
    {
        double treble_hz = GROUND_TREBLE_HZ * pow(AIR_TREBLE_HZ / GROUND_TREBLE_HZ, depth > 1.0 ? 1.0 : depth);
        if (treble_hz > 0.45 * air->sample_rate) treble_hz = 0.45 * air->sample_rate;
        f.treble = 1.0 - exp(-2.0 * PI * treble_hz / air->sample_rate);
    }
    return f;
}

void music_air_process(MusicAir *air, float *stereo, int frames, float amount)
{
    float start = air->amount;
    int done = 0;

    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;

    /* on the ground, or the effect turned off: nothing to do (the memory is
     * cleared for the next jump) */
    if (air->strength <= 0.0f || (start < OFF_BELOW && amount < OFF_BELOW)) {
        memset(air->x1, 0, sizeof air->x1); memset(air->x2, 0, sizeof air->x2);
        memset(air->y1, 0, sizeof air->y1); memset(air->y2, 0, sizeof air->y2);
        memset(air->lp, 0, sizeof air->lp);
        air->amount = 0.0f;
        return;
    }

    while (done < frames) {
        int n = frames - done, i, ch;
        float here;
        HighPass f;
        if (n > STEP_FRAMES) n = STEP_FRAMES;
        here = start + (amount - start) * (float)(done + n) / (float)frames;   /* the glide */
        f = high_pass_for(air, here);

        for (i = done; i < done + n; i++) {
            for (ch = 0; ch < 2; ch++) {
                double x = stereo[2 * i + ch];
                double y = f.b0 * x + f.b1 * air->x1[ch] + f.b2 * air->x2[ch]
                         - f.a1 * air->y1[ch] - f.a2 * air->y2[ch];
                air->x2[ch] = air->x1[ch];
                air->x1[ch] = x;
                air->y2[ch] = air->y1[ch];
                air->y1[ch] = y;

                /* the fuzz: tanh(drive x) / drive keeps quiet parts at their level */
                y += (tanh(f.drive * y) / f.drive - y) * f.mix;
                y *= f.makeup;
                /* the treble cut (one pole) */
                air->lp[ch] += (y - air->lp[ch]) * f.treble;
                stereo[2 * i + ch] = (float)air->lp[ch];
            }
        }
        done += n;
    }
    air->amount = amount;
}
