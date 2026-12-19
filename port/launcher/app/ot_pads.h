/*
 * ot_pads.h -- the controllers the launcher has open, and what becomes of
 * them while the game runs.
 *
 * The game reads by itself the controllers XInput does not give (port/src/
 * pad_sdl.c). Two programs cannot share those: DirectInput gives a gamepad to
 * the first one that opens it, and a Steam Controller takes the orders of
 * both. So the launcher lends them: closed when the game starts, opened again
 * when it has ended. The Xbox controllers stay open (XInput serves everyone),
 * and so do all of them while a tool shows them to the game as Xbox ones.
 */
#ifndef OT_PADS_H
#define OT_PADS_H

#include <SDL3/SDL.h>
#include <vector>

/* The game reads this controller itself: not through XInput (pad_route.h). */
bool ot_pad_game_reads(SDL_JoystickID id);

struct OtPads {
    std::vector<SDL_Gamepad *> open;
    bool lent = false;

    /* Plugged in: opened (*out; NULL when SDL cannot). False: nothing to do,
     * it is open already or lent to the game. */
    bool add(SDL_JoystickID id, SDL_Gamepad **out);
    void remove(SDL_JoystickID id);     /* unplugged */
    int lend();                         /* the game runs: how many were closed, 0 after the first call */
    int take_back();                    /* it has ended: how many were opened again */

private:
    bool is_open(SDL_JoystickID id) const;
};

#endif
