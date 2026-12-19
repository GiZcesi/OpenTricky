/*
 * rider_solid -- the solid texels of a rider's see-through parts are drawn
 * with the opaque ones. See rider_solid.h.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "recomp/recomp_types.h"
#include "rider_solid.h"

void sub_000FBD90(void);    /* sort of a view's list (this = the list; first record, count; ret 8) */

#define VIEW_REC_CUR  0x808u        /* list: the end of its records */
#define VIEW_RECS     0x8C0u        /* its records, 0x18 bytes each, up to ... */
#define VIEW_END      0xC8C0u
#define REC_SIZE      0x18u         /* +0 the object, then its sort key: */
#define REC_STATE     4u            /* bits 0-2 depth test, 4-5 alpha test, 6-13 its reference, 14-15 class, 16-19 blend */
#define REC_GROUP     0xCu          /* bits 27-31; the world's records are group 2 */
#define GROUP_WORLD   2u
#define STATE_CLASS   0xC000u
#define CLASS_SORTED  0x8000u
#define STATE_PIXEL   0xF3FF0u      /* blend, reference and alpha test */
#define STATE_SOLID   0x3FA0u       /* blend 0 (opaque), alpha > 254 */
#define RIDER_DRAW    0x00100570u   /* first method of a rider part's object: its draw */
#define SOLIDS        64u           /* 6 riders, 3 such parts each at the start grid */

static int s_on = -1;               /* XBOX_FIX_RIDERSOLID: 1 (default), 0 = the title's records only (tests) */

void rider_solid_set(int on)
{
    s_on = on ? 1 : 0;
}

/* The list is sorted by the title as it is; then one record for each of its riders' see-through parts goes before the
 * first record of the world. All is read from the list itself: nothing is kept from a frame to the next. */
void hook_ridersolid_000FBD90(void);
void hook_ridersolid_000FBD90(void)
{
    uint32_t view = g_ecx, end, at, rec, obj, world = 0, n = 0, i, solid[SOLIDS][REC_SIZE / 4u];
    sub_000FBD90();
    if (s_on < 0) {
        const char *e = getenv("XBOX_FIX_RIDERSOLID");
        s_on = !(e && e[0] == '0');
        if (!s_on) fprintf(stderr, "[RIDERSOLID] XBOX_FIX_RIDERSOLID=0 (the title's records only)\n");
    }
    if (!s_on) return;
    end = MEM32(view + VIEW_REC_CUR);
    for (rec = view + VIEW_RECS; rec < end && n < SOLIDS; rec += REC_SIZE) {
        uint32_t group = MEM32(rec + REC_GROUP) >> 27, state = MEM32(rec + REC_STATE);
        if (group < GROUP_WORLD) continue;
        if (group > GROUP_WORLD) break;
        if (!world) world = rec;
        if ((state & STATE_CLASS) != CLASS_SORTED) continue;
        if (MEM32(rec + REC_GROUP) & 0xFFFFFFu) break;      /* scenery sorted by depth: the riders' come before it */
        obj = MEM32(rec);
        if (MEM32(MEM32(obj)) != RIDER_DRAW) continue;
        memcpy(solid[n], (const void *)XBOX_PTR(rec), REC_SIZE);
        solid[n++][REC_STATE / 4u] = (state & ~(STATE_CLASS | STATE_PIXEL)) | STATE_SOLID;
    }
    if (!n || end + n * REC_SIZE > view + VIEW_END) return;
    at = world + n * REC_SIZE;
    memmove((void *)XBOX_PTR(at), (const void *)XBOX_PTR(world), end - world);
    for (i = 0; i < n; i++) memcpy((void *)XBOX_PTR(world + i * REC_SIZE), solid[i], REC_SIZE);
    MEM32(view + VIEW_REC_CUR) = end + n * REC_SIZE;
}

void (*rider_solid_lookup(unsigned int xbox_va))(void)
{
    if (xbox_va == 0x000FBD90u) return hook_ridersolid_000FBD90;
    return 0;
}
