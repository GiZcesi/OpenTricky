/*
 * grid_phase.h -- where the render grid stands against the 60 Hz ticks
 * (fps_cap.c, above 60 fps with a limit). No Windows and no game here:
 * tests/grid_phase_test.c runs it on its own.
 *
 * A tick runs as soon as its event comes, then its image waits for the next
 * slot of the grid. A tick that comes too close before a slot ends after it:
 * its image starts late, by up to the tick's whole duration, and the next one
 * is on time. Both clocks are exact, so the places the ticks take between two
 * slots are fixed by the grid's start: at 144 fps five places, 1.39 ms apart,
 * the same for the whole game; at 120 or 240 one place. A start with a bad
 * place kept its late images, one in five or all of them, until the end.
 *
 * Here the places of the last two seconds of ticks are looked at. When the grid,
 * a little later, would leave the ticks the room they need, it goes there by
 * small steps (GP_STEP of a period an image), later only: the frame rate
 * never goes over its limit. Then it stays. Of the places without a late
 * image it takes the one whose images follow their ticks the soonest, and it
 * goes there too from a start that had no late image but left the ticks
 * waiting (at 120 fps up to 8 ms, by the start): the pad is read at the tick. The ticks do not move, nor
 * anything they compute. Where no place is better (a limit whose slots fall
 * everywhere between the ticks, 141 fps; a tick longer than the room there
 * is) the grid is left alone; so it is where a place does not last, the ticks
 * sliding along the slots (119.88 fps: gp_lasts).
 *
 * The places are others once the grid is laid again on a tick (a pause, a load:
 * gp_restart) or the ticks' own clock is moved (gp_clock): the choice starts
 * again there.
 */
#ifndef GRID_PHASE_H
#define GRID_PHASE_H

#include <math.h>

#define GP_TICKS    120         /* ticks looked at: two seconds, every place of 144, 165, 240 ... many times */
#define GP_SLOWEST  6           /* ... the longest of them taken as no longer than the next: a tick the PC held up says nothing of the place */
#define GP_TRY      64          /* places tried for the grid, over one period */
#define GP_STEP     0.005       /* of a period, added to each slot while the grid moves */
#define GP_GAIN     0.03        /* ms an image, mean over the ticks: less is not worth a move ... */
#define GP_KEEP     0.5         /* ... nor is a place that keeps more than this part of the lateness */
#define GP_ROOM     0.4         /* ms of room to spare, where there is that much: a tick longer than all those looked at */
#define GP_SOON     0.5         /* ms from the tick to its image: less to win is not worth a move */
#define GP_MOVES    3           /* moves at most, until the choice starts again (gp_restart, gp_clock, another limit) */

typedef struct {
    double period;              /* the grid's, when the ticks below came */
    int    lasts;               /* at this period a tick keeps its place (gp_lasts) */
    double at[GP_TICKS];        /* each tick: how long after the slot before it it came (ms, 0 to the period) */
    double work[GP_TICKS];      /* ... and how long it ran */
    int    n;
    double left;                /* still to move (ms) */
    int    moves;               /* since the choice started */
    long   clock;               /* the ticks' clock they were seen on (gp_clock) */
    double before, after;       /* the last move: mean lateness found, and expected (for the log) */
} gp_state;

static inline void gp_reset(gp_state *g)
{
    g->n = 0;
    g->left = 0.0;
    g->moves = 0;
}

/* A tick at `t` whose image does not wait for a slot (a pause, a load, a
 * video), `slot` the next one: the slot after it. The grid goes on, or, the
 * slot already past, is laid again on the tick. */
static inline double gp_restart(gp_state *g, double slot, double t, double period)
{
    if (t > slot) { gp_reset(g); slot = t; }
    return slot + period;
}

/* The ticks' clock, by the times it was laid again so far (frame_clock_laid). */
static inline void gp_clock(gp_state *g, long laid)
{
    if (laid != g->clock) { gp_reset(g); g->clock = laid; }
}

/* Whether the 60 Hz ticks come back to the same places between the slots, and
 * so keep them: after n ticks, a whole number of periods. True of every whole
 * limit (n: 1 at 120 and 240, 5 at 144); a hundredth of a ms a second off, and
 * the best place is lost within a minute. */
static inline int gp_lasts(double period)
{
    double r = 1000.0 / 60.0 / period;
    int n;
    for (n = 1; n <= 60; n++)
        if (fabs(n * r - floor(n * r + 0.5)) * period * 60.0 / n < 0.01) return 1;
    return 0;
}

/* How late the image of a tick starts: the tick comes `at` after a slot, or
 * runs once that slot's render (`render` ms) is done, for `work` ms. */
static inline double gp_late(double at, double work, double render, double period)
{
    double end = (at > render ? at : render) + work;
    return end > period ? end - period : 0.0;
}

/* Mean lateness of the ticks with the grid `later` ms later. */
static inline double gp_mean(const gp_state *g, double later, double render)
{
    double sum = 0.0;
    int i;
    for (i = 0; i < g->n; i++) {
        double at = g->at[i] - later;
        if (at < 0.0) at += g->period;
        sum += gp_late(at, g->work[i], render, g->period);
    }
    return sum / g->n;
}

/* Mean time from a tick to the start of its image with the grid `later` ms later. */
static inline double gp_wait(const gp_state *g, double later, double render)
{
    double sum = 0.0;
    int i;
    for (i = 0; i < g->n; i++) {
        double at = g->at[i] - later;
        if (at < 0.0) at += g->period;
        sum += g->period - at + gp_late(at, g->work[i], render, g->period);
    }
    return sum / g->n;
}

/* How much later the grid should be (ms), 0: as it is. */
static inline double gp_choose(gp_state *g, double render)
{
    double top[GP_SLOWEST + 1] = { 0.0 }, raw[GP_TRY], c[GP_TRY], best, soon = 0.0, w, bin = g->period / GP_TRY;
    int k, i, len, room, to = -1;
    for (k = 0; k < g->n; k++)          /* top: the longest ticks, the longest first */
        for (i = 0; i <= GP_SLOWEST; i++)
            if (g->work[k] > top[i]) {
                int j;
                for (j = GP_SLOWEST; j > i; j--) top[j] = top[j - 1];
                top[i] = g->work[k];
                break;
            }
    for (k = 0; k < g->n; k++) if (g->work[k] > top[GP_SLOWEST]) g->work[k] = top[GP_SLOWEST];
    for (k = 0; k < GP_TRY; k++) raw[k] = gp_mean(g, k * bin, render);
    /* each place with its neighbours: never the edge of a good one */
    for (k = 0; k < GP_TRY; k++) c[k] = (raw[(k + GP_TRY - 1) % GP_TRY] + raw[k] + raw[(k + 1) % GP_TRY]) / 3.0;
    best = c[0];
    for (k = 1; k < GP_TRY; k++) if (c[k] < best) best = c[k];
    /* the places as good as the best come in runs: up to GP_ROOM into each,
     * then the one whose images follow their ticks the soonest, and of those
     * alike (at 144 fps, five a period) the nearest */
#define GP_GOOD(i) (c[(i) % GP_TRY] <= best + 1e-3)
    for (k = 0; k < GP_TRY; k++) {
        if (!GP_GOOD(k) || GP_GOOD(k + GP_TRY - 1)) continue;       /* the first place of a run */
        for (len = 1; len < GP_TRY && GP_GOOD(k + len); len++) { }
        room = (int)(GP_ROOM / bin + 0.5);
        if (room > len / 2) room = len / 2;
        w = gp_wait(g, (k + room) % GP_TRY * bin, render);
        if (to < 0 || w < soon - GP_SOON) { to = (k + room) % GP_TRY; soon = w; }
    }
#undef GP_GOOD
    if (to <= 0) return 0.0;                                        /* all alike, or already there */
    /* late images to win back; or, once, a place nearer to the ticks */
    if ((c[0] - best < GP_GAIN || best > GP_KEEP * c[0]) && (g->moves || gp_wait(g, 0.0, render) - soon < GP_SOON)) return 0.0;
    g->before = c[0];
    g->after = best;
    return to * bin;
}

/* A tick: it came `at` ms after the slot before its image's, ran `work` ms;
 * a render lasts `render` ms. 1: the grid starts to move. */
static inline int gp_tick(gp_state *g, double period, double at, double work, double render)
{
    if (period != g->period) { gp_reset(g); g->period = period; g->lasts = gp_lasts(period); }
    if (!g->lasts || g->left > 0.0 || g->moves >= GP_MOVES || !(at >= 0.0) || !(at <= period) || !(work >= 0.0)) return 0;
    g->at[g->n] = at;
    g->work[g->n] = work;
    if (++g->n < GP_TICKS) return 0;
    g->left = gp_choose(g, render);
    g->n = 0;
    if (!(g->left > 0.0)) return 0;
    g->moves++;
    return 1;
}

/* A slot is given: what to add to the one after it. */
static inline double gp_step(gp_state *g)
{
    double d = GP_STEP * g->period;
    if (!(g->left > 0.0)) return 0.0;
    if (d > g->left) d = g->left;
    g->left -= d;
    if (g->left < 1e-9) g->left = 0.0;
    return d;
}

#endif
