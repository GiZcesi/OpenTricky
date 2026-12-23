/*
 * frame_clock -- the title's 60 Hz frame timer on an exact grid.
 * See frame_clock.c.
 */
#ifndef FRAME_CLOCK_H
#define FRAME_CLOCK_H

#include <math.h>

/* How far the title's own schedule may stray from the exact grid (ms) before
 * the grid is laid on it again. */
#define FRAME_CLOCK_REANCHOR_MS 4.0

/* The grid's next point when the title arms its timer for `natural`: the one
 * planned (`next`, the shift included; 0: none yet), or the title's own when
 * it strays from it. No Windows here: tests/grid_phase_test.c runs it too. */
static inline double frame_clock_point(double next, double shift, double natural)
{
    if (next > 0.0 && fabs(natural - (next - shift)) <= FRAME_CLOCK_REANCHOR_MS) return next;
    return natural + shift;
}

void   frame_clock_init(void);
void (*frame_clock_lookup(unsigned int xbox_va))(void);
int    frame_clock_on(void);
/* Time (QPC ms) the tick of the last frame timer callback was produced, its
 * point of the exact grid; 0 when unknown. Any thread. */
double frame_clock_tick_ref(void);
/* How many times the grid was laid again (on the title's own schedule, or
 * after a stall) up to that tick: the ticks then come elsewhere among the
 * slots of the render grid. Read after frame_clock_tick_ref. */
long   frame_clock_laid(void);

#endif
