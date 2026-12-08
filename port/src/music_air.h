/*
 * music_air.h -- the game's "in the air" sound, for custom music.
 *
 * While the rider is in the air, SSX Tricky thins its music out: the bass
 * goes and the treble stays, and it gets a little quieter. Custom music does
 * the same with a high-pass filter whose cutoff rises with how far the rider
 * is into the air (0 on the ground, 1 fully in the air), plus a small dip.
 *
 *   MusicAir air;
 *   music_air_init(&air, sample_rate, strength);
 *   music_air_process(&air, stereo, frames, amount);   (per chunk)
 *
 * strength scales the effect: 0 off, 1 as designed, up to 2 for a stronger
 * one ("air_effect" in custom_music_choices.json).
 *
 * The amount may jump between chunks: the filter glides to it inside the
 * chunk, so there are no clicks.
 */
#ifndef MUSIC_AIR_H
#define MUSIC_AIR_H

typedef struct {
    int sample_rate;
    float strength;                /* 0 off .. 1 as designed .. 2 */
    float amount;                  /* where the filter is now, 0..1 */
    double x1[2], x2[2], y1[2], y2[2];   /* the high-pass's memory, per channel */
    double lp[2];                        /* the treble cut's memory, per channel */
} MusicAir;

void music_air_init(MusicAir *air, int sample_rate, float strength);

/* Filters interleaved stereo frames in place, gliding to `amount` (0..1). */
void music_air_process(MusicAir *air, float *stereo, int frames, float amount);

#endif
