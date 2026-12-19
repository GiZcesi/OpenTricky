/*
 * ot_pads.cpp -- see ot_pads.h.
 */
#include "ot_pads.h"
#include "pad_route.h"

bool ot_pad_game_reads(SDL_JoystickID id)
{
    SDL_GamepadType t = SDL_GetRealGamepadTypeForID(id);
    return !pad_route_xinput(SDL_GetGamepadPathForID(id), SDL_GetGamepadVendorForID(id), SDL_GetGamepadProductForID(id),
                             t == SDL_GAMEPAD_TYPE_XBOX360 || t == SDL_GAMEPAD_TYPE_XBOXONE);
}

bool OtPads::is_open(SDL_JoystickID id) const
{
    for (SDL_Gamepad *p : open)
        if (SDL_GetGamepadID(p) == id) return true;
    return false;
}

bool OtPads::add(SDL_JoystickID id, SDL_Gamepad **out)
{
    *out = nullptr;
    if (is_open(id) || (lent && ot_pad_game_reads(id))) return false;
    *out = SDL_OpenGamepad(id);
    if (*out) open.push_back(*out);
    return true;
}

void OtPads::remove(SDL_JoystickID id)
{
    for (size_t i = 0; i < open.size(); i++)
        if (SDL_GetGamepadID(open[i]) == id) {
            SDL_CloseGamepad(open[i]);
            open.erase(open.begin() + (long)i);
            return;
        }
}

int OtPads::lend()
{
    if (lent || pad_route_tool()) return 0;
    lent = true;
    int n = 0;
    for (size_t i = open.size(); i-- > 0;)
        if (ot_pad_game_reads(SDL_GetGamepadID(open[i]))) {
            SDL_CloseGamepad(open[i]);
            open.erase(open.begin() + (long)i);
            n++;
        }
    return n;
}

int OtPads::take_back()
{
    if (!lent) return 0;
    lent = false;
    int count = 0, n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; i++) {
        SDL_Gamepad *p = nullptr;
        if (add(ids[i], &p) && p) n++;
    }
    SDL_free(ids);
    if (!n) return 0;
    /* A button still held from the game must not press anything here: the
     * first state comes with the device, it is read and its events dropped. */
    for (int k = 0; k < 5; k++) {
        SDL_UpdateGamepads();
        SDL_Delay(10);
    }
    SDL_UpdateGamepads();
    SDL_FlushEvents(SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_BUTTON_UP);
    return n;
}
