/*
 * pad_sdl.h -- the controllers XInput does not give: a Steam Controller, a
 * DualShock 4, a DualSense, a Switch Pro controller, a DirectInput gamepad ...
 * read through SDL3 (port/third_party/sdl3, linked statically), as the
 * launcher reads them: a controller that drives the launcher plays the game.
 *
 * XInput stays the path of every Xbox controller (controls.c), and the one
 * way a controller is read while a tool (Steam Input, DS4Windows ...) shows
 * it as a virtual Xbox one: pad_route.h says which is which, so nothing is
 * read twice.
 *
 * The pads sit in slots: a pad keeps its slot until it is unplugged, and a
 * pad plugged in takes the first free one. Each pad has an id (never 0) that
 * no later pad shares, so a caller can tell a pad from the next one in the
 * same slot. controls.c gives each pad its player.
 *
 * Each pad is read into an XINPUT_GAMEPAD, the buttons by position: Cross =
 * A, Circle = B, Square = X, Triangle = Y, L1 / R1 = LB / RB, L2 / R2 = the
 * triggers (analog), Share / Create = Back, Options = Start, L3 / R3 = the
 * stick presses; the same places on the others. So the player's bindings
 * (controls.c) apply unchanged. The middle button, the touchpads, the paddles
 * and the motion sensors are not read.
 *
 * Nothing here runs until the game first reads a controller. Tests:
 * XBOX_SDL_PADS=0, every function says "no pad" at once and SDL is never
 * started (no thread, no device opened): XInput only. Built with
 * -DSSX_PS_PADS=OFF (no SDL3 in the executable): the same.
 */
#ifndef SSX_PAD_SDL_H
#define SSX_PAD_SDL_H

#include <windows.h>
#include <xinput.h>

#define PADSDL_SLOTS 4

int  padsdl_on(void);                                   /* not XBOX_SDL_PADS=0 (read once) */
int  padsdl_count(void);                                /* pads open now */
int  padsdl_list(DWORD id[PADSDL_SLOTS]);               /* each slot's pad id, 0: empty; not 0: all left to a tool */
BOOL padsdl_state(int slot, DWORD id, XINPUT_GAMEPAD *out);   /* FALSE: that pad is gone */
void padsdl_rumble(int slot, DWORD id, WORD left, WORD right); /* XInput motor speeds */
void padsdl_set_player(int slot, DWORD id, int player); /* its lights: player 0..3, -1 none */
void padsdl_name(int slot, DWORD id, char *buf, size_t size);  /* "" if gone */
/* Before the process ends: every motor stopped and the pads closed, waited
 * for at most wait_ms; then the pads are no longer read. Nothing to wait for
 * if no pad is open. */
void padsdl_quit(DWORD wait_ms);

#endif /* SSX_PAD_SDL_H */
