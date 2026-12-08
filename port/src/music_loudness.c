/*
 * music_loudness.c -- how loud a song sounds, in LUFS (ITU-R BS.1770).
 * See music_loudness.h.
 */
#include "music_loudness.h"

#include <math.h>
#include <string.h>

#define PI 3.14159265358979323846

#define ABSOLUTE_GATE_LUFS  -70.0
#define RELATIVE_GATE_LU    -10.0
#define STEPS_PER_BLOCK     4        /* a 400 ms block is four 100 ms steps */

/* The two K-weighting filters, worked out for any sample rate the way
 * libebur128 does it. At 48 kHz they give the standard's own coefficients. */
static void make_shelf(LoudnessFilter *f, int rate)
{
    const double gain_db = 3.999843853973347;
    const double q = 0.7071752369554196;
    const double freq = 1681.974450955533;
    double k = tan(PI * freq / rate);
    double high = pow(10.0, gain_db / 20.0);         /* the gain above the shelf */
    double band = pow(high, 0.4996667741545416);     /* the gain at the shelf */
    double a0 = 1.0 + k / q + k * k;

    f->b0 = (high + band * k / q + k * k) / a0;
    f->b1 = 2.0 * (k * k - high) / a0;
    f->b2 = (high - band * k / q + k * k) / a0;
    f->a1 = 2.0 * (k * k - 1.0) / a0;
    f->a2 = (1.0 - k / q + k * k) / a0;
}

static void make_highpass(LoudnessFilter *f, int rate)
{
    const double q = 0.5003270373238773;
    const double freq = 38.13547087602444;
    double k = tan(PI * freq / rate);
    double a0 = 1.0 + k / q + k * k;

    f->b0 = 1.0;
    f->b1 = -2.0;
    f->b2 = 1.0;
    f->a1 = 2.0 * (k * k - 1.0) / a0;
    f->a2 = (1.0 - k / q + k * k) / a0;
}

static double filter_sample(LoudnessFilter *f, int channel, double x)
{
    double y = f->b0 * x + f->z1[channel];
    f->z1[channel] = f->b1 * x - f->a1 * y + f->z2[channel];
    f->z2[channel] = f->b2 * x - f->a2 * y;
    return y;
}

void loudness_init(LoudnessMeter *meter, int sample_rate)
{
    memset(meter, 0, sizeof *meter);
    if (sample_rate <= 0) sample_rate = 44100;
    make_shelf(&meter->shelf, sample_rate);
    make_highpass(&meter->highpass, sample_rate);
    meter->step_frames = sample_rate / 10;
}

int loudness_add(LoudnessMeter *meter, const float *stereo, int frames)
{
    int i, ch;
    for (i = 0; i < frames; i++) {
        if (meter->nsteps >= LOUDNESS_MAX_STEPS) return 0;
        for (ch = 0; ch < 2; ch++) {
            double y = filter_sample(&meter->shelf, ch, stereo[2 * i + ch]);
            y = filter_sample(&meter->highpass, ch, y);
            meter->step_energy += y * y;
        }
        if (++meter->frames_in_step == meter->step_frames) {
            meter->steps[meter->nsteps++] = (float)(meter->step_energy / meter->step_frames);
            meter->step_energy = 0.0;
            meter->frames_in_step = 0;
        }
    }
    return meter->nsteps < LOUDNESS_MAX_STEPS;
}

static double energy_to_lufs(double energy)
{
    return energy > 0.0 ? -0.691 + 10.0 * log10(energy) : -200.0;
}

/* The mean energy of the 400 ms blocks above `gate_lufs`; 0 if none are. */
static double gated_mean(const LoudnessMeter *meter, double gate_lufs)
{
    double sum = 0.0;
    int blocks = 0, start, k;
    for (start = 0; start + STEPS_PER_BLOCK <= meter->nsteps; start++) {
        double block = 0.0;
        for (k = 0; k < STEPS_PER_BLOCK; k++) block += meter->steps[start + k];
        block /= STEPS_PER_BLOCK;
        if (energy_to_lufs(block) > gate_lufs) {
            sum += block;
            blocks++;
        }
    }
    return blocks ? sum / blocks : 0.0;
}

float loudness_lufs(const LoudnessMeter *meter)
{
    double above_silence = gated_mean(meter, ABSOLUTE_GATE_LUFS);
    double relative_gate;
    if (above_silence <= 0.0) return (float)ABSOLUTE_GATE_LUFS;
    relative_gate = energy_to_lufs(above_silence) + RELATIVE_GATE_LU;
    return (float)energy_to_lufs(gated_mean(meter, relative_gate));
}
