/*
 * grid_phase_test -- grid_phase.h against a small model of the frame wait:
 * an exact 60 Hz clock, a grid of slots, a render on each, the ticks between
 * them (fps_cap.c, grid_wait); then through real pauses, and with the ticks'
 * clock laid again (frame_clock.h). gcc -O2 -Isrc tests/grid_phase_test.c -lm
 */
#include <stdio.h>
#include <stdlib.h>
#include "frame_clock.h"
#include "grid_phase.h"

#define TICK (1000.0 / 60.0)

static int s_ok, s_bad;
static void check(int c, const char *what) { if (c) s_ok++; else { s_bad++; printf("FAIL: %s\n", what); } }
static unsigned s_seed = 1;
static double rnd(void) { s_seed = s_seed * 1103515245u + 12345u; return ((s_seed >> 16) & 0x7FFF) / 32767.0; }

typedef struct {
    double late, late_max;      /* mean and worst lateness of the ticks' images, last seconds */
    double gap_max, gap_min;    /* widest and narrowest space between two slots */
    double moved;               /* the grid, in all */
    double wait;                /* mean time from a tick to the start of its image, last seconds */
    unsigned moves, last_moves; /* moves made; those of the last half */
    long images, ticks;
} res;

/* `secs` s of game at `fps`, the grid starting `phase` ms after a tick; a tick lasts work +- jit, a render `render`.
 * The limit becomes fps2 halfway (0: it stays). on 0: the grid as it was. */
static res run(double fps, double fps2, double phase, double work, double jit, double render, int secs, int on)
{
    gp_state g = { 0 };
    double p = 1000.0 / fps, slot = 100.0 + phase, tick = 100.0 + TICK, busy = 0.0, end = 100.0 + secs * 1000.0, start = slot, last = 0.0, sum = 0.0, sumw = 0.0;
    res r = { 0 };
    long n = 0;
    r.gap_min = 1e9;
    while (slot < end) {
        double add;
        if (fps2 > 0.0 && slot > 100.0 + secs * 500.0) { p = 1000.0 / fps2; fps2 = 0.0; }
        if (tick <= slot) {                                     /* the tick, then its image on this slot */
            double b = tick > busy ? tick : busy, w = work + jit * (2.0 * rnd() - 1.0), e = b + w, late = e > slot ? e - slot : 0.0;
            if (on && gp_tick(&g, p, tick - (slot - p), w, render) && slot > end - secs * 500.0) r.last_moves++;
            if (slot > end - secs * 250.0) { sum += late; sumw += slot + late - tick; n++; if (late > r.late_max) r.late_max = late; }
            busy = slot + late + render;
            tick += TICK; r.ticks++;
        } else busy = (busy > slot ? busy : slot) + render;     /* an image between two ticks */
        add = on ? gp_step(&g) : 0.0;
        if (last > 0.0 && fps2 >= 0.0) { double d = slot - last; if (d > r.gap_max) r.gap_max = d; if (d < r.gap_min) r.gap_min = d; }
        last = slot; slot += p + add; r.moved += add; r.images++;
    }
    (void)start;
    r.late = n ? sum / n : 0.0; r.wait = n ? sumw / n : 0.0; r.moves = g.moves;
    return r;
}

/* ── the frame wait step by step, with what lays the grid again, or the ticks' clock ──
 * fps_cap.c (grid_catch_up, grid_wait, render_slot_wait) in virtual time, on the title's own timer: at each tick it adds
 * 16.667 less the interval its millisecond clock measured to its accumulator, then asks for the whole milliseconds of that
 * plus 16.667; frame_clock.c puts the tick on its exact grid, laid again when the title strays from it. */
typedef struct {
    gp_state g;
    double p, render, next;     /* the slots: a period, a render, the next one */
    double now;                 /* the main thread's time */
    double tick, acc, ms;       /* the next tick; the title's accumulator and millisecond clock */
    int    moved;               /* that tick is the first of a clock laid again */
    long   laid;
} loop;

static void lp_catch_up(loop *l, double t)
{
    if (t - l->next > 10.0 * TICK) { l->next = t; gp_reset(&l->g); return; }
    while (t - l->next > 0.5 * l->p) l->next += l->p;
}

/* One tick of `work` ms and its image; paused: no image between the ticks (the title's pause). How late its image starts, -1: paused. */
static double lp_tick(loop *l, int paused, double work)
{
    double ev = l->tick, t = l->now, slot, ret, late = -1.0, next;
    int pending = ev <= t;
    if (l->moved) l->laid++;                                                    /* the timer's callback, at ev */
    l->acc += TICK - (floor(ev) - l->ms);
    l->ms = floor(ev);
    next = frame_clock_point(ev + TICK, 0.0, ev + 0.02 + floor(l->acc + TICK));
    l->moved = next != ev + TICK;
    l->tick = next;
    lp_catch_up(l, t);
    while (!pending) {
        double k, due;
        lp_catch_up(l, t);
        slot = l->next;
        k = ceil((ev - slot) / l->p);
        due = slot + (k < 1.0 ? 1.0 : k) * l->p;
        if ((t > slot ? t : slot) + l->render > due + 0.5 * l->p) { t = (ev > t ? ev : t) + 0.1 * rnd(); break; }     /* the slot stays free */
        if (ev <= slot) { if (ev > t) t = ev; break; }
        if (slot > t) t = slot;
        if (paused) { t = ev + 0.1 * rnd(); break; }                            /* a wait's wake-up, a little after the event */
        t += l->render;                                                         /* an image between two ticks */
        l->next = slot + l->p + gp_step(&l->g);
        pending = ev <= t;
    }
    lp_catch_up(l, t);
    slot = l->next;
    ret = t;
    if (paused) l->next = gp_restart(&l->g, slot, t, l->p);
    else { gp_clock(&l->g, l->laid); l->next = slot + l->p + gp_step(&l->g); }
    t += work * (0.92 + 0.16 * rnd());
    if (!paused) {
        gp_tick(&l->g, l->p, ev - (slot - l->p), t - ret, l->render);
        late = t > slot ? t - slot : 0.0;
        if (slot > t) t = slot;
    }
    l->now = t + l->render;
    return late;
}

/* 20 s of race: the share of the ticks' images later than 0.3 ms in the last ten (%). */
static double lp_race(loop *l, double work)
{
    int k, n = 0;
    for (k = 0; k < 1200; k++) { double late = lp_tick(l, 0, work); if (k >= 600 && late > 0.3) n++; }
    return n / 6.0;
}

/* Races of 20 s, eight times cut: how = 0 by a pause of 3 s; else the title's accumulator moved by `how` ms, a ms a tick (a game
 * set right on another clock: < 0 its late ticks sooner). Worst share of late images after a cut; *first: before any. */
static double lp_cuts(double fps, double work, double render, double start, double how, double *first, long *laid)
{
    static const loop zero;
    loop l = zero;
    double worst = 0.0, r;
    int i, k;
    l.p = 1000.0 / fps; l.render = render; l.next = 1000.0 + start; l.now = 1000.0; l.ms = 1000.0; l.tick = 1000.0 + TICK;
    *first = lp_race(&l, work);
    for (i = 0; i < 8; i++) {
        if (how == 0.0) for (k = 0; k < 180 + 7 * i; k++) lp_tick(&l, 1, 0.4);
        else for (k = 0; k < (int)fabs(how); k++) { l.acc += how < 0.0 ? -1.0 : 1.0; lp_tick(&l, 0, work); }
        r = lp_race(&l, work);
        if (r > worst) worst = r;
    }
    *laid = l.laid;
    return worst;
}

int main(int argc, char **argv)
{
    static const double fps[] = { 72, 75, 90, 100, 120, 144, 165, 180, 240, 300, 360, 141, 138, 143.86, 119.88, 237, 62 };
    /* a start on the very edge of a good place leaves it for its middle, and may lose a few hundredths of a ms */
    static const double work[] = { 0.6, 1.0, 1.35, 1.6, 2.5, 4.0 };
    char what[200];
    int i, j, k, verbose = argc > 1;
    for (i = 0; i < (int)(sizeof fps / sizeof *fps); i++)
        for (j = 0; j < (int)(sizeof work / sizeof *work); j++) {
            double p = 1000.0 / fps[i], render = p * 0.35 < 2.0 ? p * 0.35 : 2.0, worst0 = 0, worst1 = 0, mean0 = 0, mean1 = 0, gap = 0, low = 1e9, wait0 = 0, wait1 = 0, waitmax = 0;
            unsigned moves = 0, tail = 0;
            int better = 0, worse = 0, slides = fps[i] != (int)fps[i];       /* its places slide: which are late changes with the second looked at */
            for (k = 0; k < 40; k++) {
                double phase = p * k / 40.0;
                res a = run(fps[i], 0, phase, work[j], 0.08, render, 60, 0), b = run(fps[i], 0, phase, work[j], 0.08, render, 60, 1);
                wait0 += a.wait / 40; wait1 += b.wait / 40; if (b.wait > waitmax) waitmax = b.wait; mean0 += a.late / 40; mean1 += b.late / 40; if (a.late > worst0) worst0 = a.late; if (b.late > worst1) worst1 = b.late;
                if (b.late < a.late - 0.03) better++;
                if (b.late > a.late + 0.05) { worse++; if (verbose) printf("   start %.2f: %.3f -> %.3f, moves %u, moved %.2f\n", phase, a.late, b.late, b.moves, b.moved); }
                if (b.moves > moves) moves = b.moves;
                if (b.last_moves > tail) tail = b.last_moves;
                if (b.gap_max > gap) gap = b.gap_max;
                if (b.gap_min < low) low = b.gap_min;
                snprintf(what, sizeof what, "%g fps, tick %.2f ms, start %.2f: the ticks keep their count (%ld, %ld)", fps[i], work[j], phase, a.ticks, b.ticks);
                check(labs(a.ticks - b.ticks) <= 1, what);
            }
            if (verbose) printf("%7.2f fps tick %.2f ms: mean lateness %.3f -> %.3f ms, worst start %.3f -> %.3f; better %2d, worse %2d of 40; moves %u (second half %u); slots %.3f to %.3f of %.3f\n",
                                fps[i], work[j], mean0, mean1, worst0, worst1, better, worse, moves, tail, low, gap, p);
            snprintf(what, sizeof what, "%g fps, tick %.2f ms: %d starts worse", fps[i], work[j], worse); check(worse == 0, what);
            if (slides) { snprintf(what, sizeof what, "%g fps: no place lasts, the grid is left alone (%u moves)", fps[i], moves); check(moves == 0, what); }
            snprintf(what, sizeof what, "%g fps, tick %.2f ms: slots never closer than the limit (%.4f of %.4f)", fps[i], work[j], low, p); check(low >= p - 1e-6, what);
            snprintf(what, sizeof what, "%g fps, tick %.2f ms: slots never wider than a small step (%.4f)", fps[i], work[j], gap); check(gap <= p * (1 + GP_STEP) + 1e-6, what);
            snprintf(what, sizeof what, "%g fps, tick %.2f ms: %u moves", fps[i], work[j], moves); check(moves <= GP_MOVES, what);
            if (verbose) printf("            from the tick to its image %.2f -> %.2f ms, longest start %.2f\n", wait0, wait1, waitmax);
            /* one place for all the ticks (a multiple of 60): every start ends with the tick, the room, and little more */
            if ((int)fps[i] % 60 == 0 && !slides && work[j] + 1.2 < p) {
                snprintf(what, sizeof what, "%g fps, tick %.2f ms: the image soon after its tick from every start (%.2f ms)", fps[i], work[j], waitmax); check(waitmax < work[j] + 0.08 + GP_ROOM + GP_SOON + 2.0 * p / GP_TRY, what);   /* the tick, the room, what is not worth a move */
                snprintf(what, sizeof what, "%g fps, tick %.2f ms: no longer than before on average (%.2f, was %.2f)", fps[i], work[j], wait1, wait0); check(wait1 <= wait0 + (p > 2.5 * work[j] ? 0.05 : 0.2), what);     /* a tick that fills the period: its late image was also its soonest */
            }
            if ((fps[i] == 120 || fps[i] == 240) && work[j] < 1.5) { snprintf(what, sizeof what, "%g fps, tick %.2f: no late image left (%.3f)", fps[i], work[j], worst1); check(worst1 < 0.01, what); }
        }
    {   /* the limit changes on the way: the new grid is looked at afresh */
        res a = run(144, 120, 0.2, 1.0, 0.05, 2.0, 60, 1), b = run(240, 144, 4.0, 1.0, 0.05, 1.2, 60, 1);
        check(a.late < 0.01, "144 then 120: no late image left"); check(b.late < 0.05, "240 then 144: nearly none left");
    }
    for (i = 60; i <= 1000; i++) { snprintf(what, sizeof what, "%d fps: a place lasts", i); check(gp_lasts(1000.0 / i), what); }
    check(!gp_lasts(1000.0 / 119.88) && !gp_lasts(1000.0 / 239.86) && !gp_lasts(1000.0 / 143.928) && !gp_lasts(1000.0 / 119.99), "a limit that follows the display: no place lasts");
    {   /* a tick the PC held up, now and then: the grid still moves once at most, and stays */
        int most = 0;
        for (k = 0; k < 40; k++) {
            double p = 1000.0 / 120.0, slot = 100.0 + p * k / 40.0, tick = 100.0 + TICK, busy = 0.0; gp_state g = { 0 }; long n = 0;
            while (slot < 60000.0) {
                double add; if (tick <= slot) { double w = 1.1 + 0.4 * rnd() + (++n % 25 == 0 ? 1.5 * rnd() : 0.0), e = (tick > busy ? tick : busy) + w, late = e > slot ? e - slot : 0.0;
                    gp_tick(&g, p, tick - (slot - p), w, 2.0); busy = slot + late + 2.0; tick += TICK; } else busy = (busy > slot ? busy : slot) + 2.0;
                add = gp_step(&g); slot += p + add; }
            if (g.moves > most) most = g.moves;
        }
        snprintf(what, sizeof what, "120 fps, slow ticks now and then: %d moves", most); check(most <= 1, what);
    }
    {   /* races cut by pauses, or whose ticks' clock is laid again: their images as regular after each as before */
        static const double hz[] = { 75, 100, 120, 144, 165, 180, 240, 300, 360 }, tick[] = { 0.6, 1.0, 1.35, 2.0 }, start[] = { 3.0, 5.2, 12.1 },
                            how[] = { 0, -38, 21 };
        int a, b;
        for (i = 0; i < (int)(sizeof hz / sizeof *hz); i++)
            for (j = 0; j < 4; j++)
                for (a = 0; a < 3; a++)
                    for (b = 0; b < 3; b++) {
                        double first, p = 1000.0 / hz[i], render = p * 0.35 < 2.0 ? p * 0.35 : 2.0, w = tick[j], worst;
                        long laid;
                        if (w + render >= p) continue;                          /* no place has the room */
                        worst = lp_cuts(hz[i], w, render, start[a], how[b], &first, &laid);
                        if (verbose) printf("%4.0f fps tick %.2f ms, start %4.1f, %s: late images %5.1f %% before, at worst %5.1f %% after; clock laid again %ld times\n",
                                            hz[i], w, start[a], b == 0 ? "8 pauses" : b == 1 ? "8 x 38 ms sooner" : "8 x 21 ms later", first, worst, laid);
                        snprintf(what, sizeof what, "%g fps, tick %.2f ms, start %g, cut %g: %.1f %% late images after, %.1f %% before", hz[i], w, start[a], how[b], worst, first);
                        check(worst <= first + 1.0, what);
                        snprintf(what, sizeof what, "%g fps, cut %g: the clock laid again %ld times", hz[i], how[b], laid);
                        check(b ? laid >= 8 : laid == 0, what);
                    }
    }
    {   /* a reset: everything forgotten */
        gp_state g = { 0 }; int n; for (n = 0; n < 3 * GP_TICKS && !(g.left > 0.0); n++) gp_tick(&g, 1000.0 / 120, 8.2, 1.35, 2.0);
        check(g.left > 0.0, "a bad place moves"); gp_reset(&g); check(g.left == 0.0 && g.n == 0 && gp_step(&g) == 0.0, "reset: nothing left to move");
    }
    {   /* times that mean nothing are left out */
        gp_state g = { 0 }; gp_tick(&g, 8.0, -1.0, 1.0, 2.0); gp_tick(&g, 8.0, 9.0, 1.0, 2.0); gp_tick(&g, 8.0, NAN, 1.0, 2.0); gp_tick(&g, 8.0, 1.0, -1.0, 2.0); check(g.n == 0, "bad times left out");
    }
    printf("grid_phase_test: %d passed, %d failed\n", s_ok, s_bad);
    return s_bad != 0;
}
