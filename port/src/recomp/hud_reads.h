/*
 * hud_reads.h -- the race HUD's reads of a rider's place and distance to go.
 *
 * The regen pass port/tools/fork/fix_hudreads.py routes five reads of the
 * race HUD through these macros: the counter drawn by HUD_DrawRaceOverlay,
 * its place (0xC6730: +0x140 of the view's rider) and its "/N" (0xC6F59: the
 * race's number of riders, +0x88), and, in the progress gauge's update
 * (0xC3EA0), the place of the view's rider and its two calls of the distance
 * to go (0x31FC0, thiscall, its float left in ST(0)). Included by the
 * generated file that holds them, after recomp_funcs.h.
 *
 * In a build of the game alone they are the game's own reads, unchanged.
 */
#ifndef HUD_READS_H
#define HUD_READS_H

#define HUD_READ_COUNTER(rider) MEM32(rider + 0x140)
#define HUD_READ_COUNTER_OF(race, rider) MEM8(race + 0x88)
#define HUD_READ_PLACE(rider) MEM32(rider + 0x140)   /* a register name: the game's own text */
#define HUD_READ_TOGO()       sub_00031FC0()

#endif /* HUD_READS_H */
