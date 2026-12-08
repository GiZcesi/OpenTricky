/*
 * music_loudness.h -- how loud a song sounds, in LUFS (ITU-R BS.1770).
 *
 * Songs from different packs are mastered at very different levels: a modern
 * release can be 10 dB louder than the game's own music. Custom music measures
 * each song once and turns it up or down to one common loudness, so every
 * song sits where the game's music would.
 *
 * Feed stereo float frames with loudness_add(), then read loudness_lufs().
 * The measurement is the standard one: K-weighting (a high shelf and a high
 * pass that model how loud the ear finds each frequency), 400 ms blocks every
 * 100 ms, and the -70 LUFS / -10 LU gates that leave silence and quiet
 * passages out of the average.
 */
#ifndef MUSIC_LOUDNESS_H
#define MUSIC_LOUDNESS_H

/* At most this much of a song is measured (in 100 ms steps). */
#define LOUDNESS_MAX_STEPS 900   /* 90 seconds */

typedef struct {
    double b0, b1, b2, a1, a2;   /* normalised so a0 = 1 */
    double z1[2], z2[2];         /* per channel */
} LoudnessFilter;

typedef struct {
    LoudnessFilter shelf, highpass;
    int step_frames;                       /* frames in 100 ms */
    int frames_in_step;
    double step_energy;                    /* the K-weighted energy of this step so far */
    float steps[LOUDNESS_MAX_STEPS];       /* the mean energy of each finished step */
    int nsteps;
} LoudnessMeter;

void  loudness_init(LoudnessMeter *meter, int sample_rate);

/* Adds interleaved stereo frames. Returns 0 once the meter is full. */
int   loudness_add(LoudnessMeter *meter, const float *stereo, int frames);

/* The integrated loudness of what was added, in LUFS; -70 or lower for silence. */
float loudness_lufs(const LoudnessMeter *meter);

#endif
