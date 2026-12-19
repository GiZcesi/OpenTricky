/*
 * rider_solid -- a rider behind a see-through surface is seen through it.
 *
 * The title queues each part of a rider as one record (0x1033D0). If one of
 * its textures has alpha (format 0xE), the whole record is of class 2, drawn
 * after all the scenery; if not, it is opaque and drawn first (0x103860). The
 * scenery's see-through surfaces write their depth, so what comes after them
 * and behind them is lost: through the panes of the start gates the boards,
 * opaque, show, and the legs do not.
 *
 * Only the soft edges of those textures need the scenery drawn before them.
 * Here the solid texels (alpha 255) of such a part are also drawn with the
 * opaque parts: one more record, the same object, opaque, the others left out
 * by the alpha test. The title's own record then draws the part at its place,
 * as before. The records are added once the title has sorted its list
 * (0xFBD90): its sort does not keep equal records in order, and a longer list
 * would shuffle scenery that only its order tells apart. The scenery, its
 * order and the simulation are untouched, and nothing depends on the camera.
 */
#ifndef RIDER_SOLID_H
#define RIDER_SOLID_H
#include <stdint.h>

/* 0xFBD90, the sort of a view's list. */
void (*rider_solid_lookup(unsigned int xbox_va))(void);
/* Developer builds, diagnostics port `set ridersolid 0|1`: a held frame without and with the fix. */
void rider_solid_set(int on);

#endif
