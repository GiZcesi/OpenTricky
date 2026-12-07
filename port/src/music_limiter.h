/* music_limiter -- a look-ahead peak limiter for custom music.
 *
 * Decoded songs often peak above full scale (Bink's encoder overshoots: 1.0 to
 * 1.4 in the test packs). Clipping those peaks at 16-bit output crackles; this
 * turns the song down just before a peak instead and lets it back up after.
 *
 * Stereo-linked (both channels get the same gain, so the image doesn't move).
 * The gain never lets a sample past the ceiling: a minimum filter over the
 * look-ahead window, a release, then a moving average over the same window
 * (the average only ever includes gains at or below what the peak needs).
 * Output is the input delayed by the look-ahead (5 ms). Plain C99. */
#ifndef MUSIC_LIMITER_H
#define MUSIC_LIMITER_H

#ifdef __cplusplus
extern "C" {
#endif

#define LIMITER_MAX_LOOKAHEAD 1024   /* frames: 5 ms is 240 at 48 kHz */

typedef struct MusicLimiter {
    int channels, look;
    float ceiling;
    float release;                   /* per-frame release coefficient */
    float gain;                      /* the released gain (before averaging) */
    /* audio delay line */
    float delay[LIMITER_MAX_LOOKAHEAD * 2];
    int dpos;
    /* sliding minimum of the needed gains (monotonic queue) */
    float qv[LIMITER_MAX_LOOKAHEAD];
    unsigned qi[LIMITER_MAX_LOOKAHEAD];
    int qh, qn;
    unsigned n;                      /* frames seen */
    /* moving average of the released gain */
    float avg[LIMITER_MAX_LOOKAHEAD];
    int apos;
    double asum;
    /* stats */
    float min_gain;
    unsigned long long limited_frames, frames;
} MusicLimiter;

/* ceiling: the largest sample out (e.g. 0.944 = -0.5 dBFS);
 * lookahead_ms: 5; release_ms: 150. */
void limiter_init(MusicLimiter *l, int sample_rate, int channels,
                  float ceiling, float lookahead_ms, float release_ms);
/* In place, interleaved; the output is the input `look` frames late. */
void limiter_process(MusicLimiter *l, float *buf, int frames);
/* Back to silence (a new song). */
void limiter_reset(MusicLimiter *l);
/* Frames still held in the delay line (to drain at the song's end, feed that
 * many frames of silence). */
int  limiter_latency(const MusicLimiter *l);

#ifdef __cplusplus
}
#endif
#endif
