/* music_limiter -- see music_limiter.h. */
#include "music_limiter.h"

#include <math.h>
#include <string.h>

void limiter_reset(MusicLimiter *l)
{
    int i;
    memset(l->delay, 0, sizeof(l->delay));
    l->dpos = 0;
    l->qh = l->qn = 0;
    l->n = 0;
    for (i = 0; i < l->look; i++) l->avg[i] = 1.0f;
    l->apos = 0;
    l->asum = (double)l->look;
    l->gain = 1.0f;
}

void limiter_init(MusicLimiter *l, int sample_rate, int channels,
                  float ceiling, float lookahead_ms, float release_ms)
{
    int look = (int)(sample_rate * lookahead_ms / 1000.0f + 0.5f);
    if (look < 2) look = 2;
    if (look > LIMITER_MAX_LOOKAHEAD) look = LIMITER_MAX_LOOKAHEAD;
    l->channels = channels < 1 ? 1 : channels > 2 ? 2 : channels;
    l->look = look;
    l->ceiling = ceiling;
    /* the gain recovers ~63 % of the way in release_ms */
    l->release = 1.0f - expf(-1.0f / (sample_rate * release_ms / 1000.0f));
    l->min_gain = 1.0f;
    l->limited_frames = l->frames = 0;
    limiter_reset(l);
}

int limiter_latency(const MusicLimiter *l) { return l->look - 1; }

void limiter_process(MusicLimiter *l, float *buf, int frames)
{
    const int ch = l->channels, look = l->look;
    int f, c;
    for (f = 0; f < frames; f++) {
        float *s = buf + (size_t)f * ch;
        float peak = 0.0f, need, r, g;
        for (c = 0; c < ch; c++) {
            float a = fabsf(s[c]);
            if (a > peak) peak = a;
        }
        need = peak > l->ceiling ? l->ceiling / peak : 1.0f;

        /* the minimum of `need` over the last `look` frames */
        while (l->qn && l->qv[(l->qh + l->qn - 1) % look] >= need) l->qn--;
        l->qv[(l->qh + l->qn) % look] = need;
        l->qi[(l->qh + l->qn) % look] = l->n;
        l->qn++;
        while (l->n - l->qi[l->qh] >= (unsigned)look) { l->qh = (l->qh + 1) % look; l->qn--; }
        r = l->qv[l->qh];
        l->n++;

        /* down at once, back up slowly */
        if (r < l->gain) l->gain = r;
        else             l->gain += (r - l->gain) * l->release;

        /* moving average over `look` frames: smooth, and still under the need
         * of the frame leaving the delay line */
        l->asum += (double)l->gain - (double)l->avg[l->apos];
        l->avg[l->apos] = l->gain;
        l->apos = (l->apos + 1) % look;
        g = (float)(l->asum / look);
        if (g > 1.0f) g = 1.0f;

        /* the frame `look - 1` back goes out with that gain: every gain in the
         * average was released from a minimum whose window held that frame */
        for (c = 0; c < ch; c++) {
            float in = s[c];
            float out = l->delay[l->dpos * ch + c] * g;
#ifndef LIMITER_TEST_NO_CLAMP     /* (the limiter test turns the clamp off to check the gain alone) */
            /* rounding only: never past the ceiling */
            if (out > l->ceiling) out = l->ceiling;
            else if (out < -l->ceiling) out = -l->ceiling;
#endif
            l->delay[l->dpos * ch + c] = in;
            s[c] = out;
        }
        l->dpos = (l->dpos + 1) % (look - 1);

        if (g < 0.999f) l->limited_frames++;
        if (g < l->min_gain) l->min_gain = g;
        l->frames++;
    }
}
