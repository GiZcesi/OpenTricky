/*
 * pads_test.cpp -- host test of ot_pads.cpp: the controllers the launcher
 * lends to the game while it runs, with SDL's virtual controllers (no
 * controller needed, no window, no game).
 *
 *   cmake -DOT_BUILD_TESTS=ON ... ; cmake --build ... --target ot_pads_test
 */
#include "ot_pads.h"

#include <cstdio>

static int s_checks, s_fail;
#define CHECK(c) do { s_checks++; if (!(c)) { s_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static const char *s_tool;
extern "C" const char *pads_test_tool(void) { return s_tool; }

struct VPad { SDL_JoystickID id; SDL_Joystick *js; };

static VPad attach(Uint16 vendor, Uint16 product, const char *name)
{
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.vendor_id = vendor;
    d.product_id = product;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1;
    d.name = name;
    VPad v{ SDL_AttachVirtualJoystick(&d), nullptr };
    v.js = v.id ? SDL_OpenJoystick(v.id) : nullptr;
    CHECK(v.js != nullptr);
    return v;
}

static void detach(VPad &v) { SDL_CloseJoystick(v.js); SDL_DetachVirtualJoystick(v.id); }
static bool held_open(const VPad &v) { return SDL_GetGamepadFromID(v.id) != nullptr; }

/* The presses the launcher's loop would see now; controllers plugged in or out go to `pads` as there. */
static int presses(OtPads &pads)
{
    SDL_Event e;
    int n = 0;
    SDL_UpdateGamepads();
    while (SDL_PollEvent(&e)) {
        SDL_Gamepad *p;
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) n++;
        else if (e.type == SDL_EVENT_GAMEPAD_ADDED) pads.add(e.gdevice.which, &p);
        else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) pads.remove(e.gdevice.which);
    }
    return n;
}

static void press(VPad &v, bool down) { SDL_SetJoystickVirtualButton(v.js, SDL_GAMEPAD_BUTTON_SOUTH, down); }

int main(int, char **)
{
    if (!SDL_Init(SDL_INIT_GAMEPAD)) { printf("SDL_Init: %s\n", SDL_GetError()); return 2; }
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    OtPads pads;
    VPad steam = attach(0x28DE, 0x1302, "Steam Controller (test)"), xbox = attach(0x045E, 0x0B12, "Xbox controller (test)");
    presses(pads);
    size_t base = pads.open.size();                 /* with the controllers this computer really has */
    CHECK(base >= 2 && held_open(steam) && held_open(xbox));
    CHECK(ot_pad_game_reads(steam.id) && !ot_pad_game_reads(xbox.id));
    press(steam, true); CHECK(presses(pads) == 1);
    press(steam, false); CHECK(presses(pads) == 0);

    /* a tool shows the controllers as Xbox ones: nothing changes hands */
    s_tool = "a virtual Xbox controller";
    CHECK(pads.lend() == 0 && !pads.lent && held_open(steam));
    CHECK(pads.take_back() == 0 && pads.open.size() == base);
    s_tool = nullptr;

    /* the game runs: the Steam Controller is let go, the Xbox one stays */
    CHECK(pads.lend() >= 1);
    CHECK(pads.lent && !held_open(steam) && held_open(xbox));
    CHECK(pads.lend() == 0);
    /* plugged in meanwhile: left alone too, unless it is an Xbox one */
    VPad pro = attach(0x057E, 0x2009, "Switch Pro Controller (test)"), xb2 = attach(0x045E, 0x028E, "Xbox 360 (test)");
    presses(pads);
    CHECK(!held_open(pro) && held_open(xb2));

    /* the game has ended, a button still held: all are back, nothing is pressed */
    press(steam, true);
    CHECK(pads.take_back() >= 2);
    CHECK(!pads.lent && held_open(steam) && held_open(pro) && held_open(xbox));
    CHECK(presses(pads) == 0);
    press(steam, false); CHECK(presses(pads) == 0);
    press(steam, true); CHECK(presses(pads) == 1);      /* the next press counts */
    press(steam, false); presses(pads);
    CHECK(pads.take_back() == 0);

    /* one unplugged while the game runs, then a second game */
    CHECK(pads.lend() >= 2);
    detach(pro);
    presses(pads);
    CHECK(pads.take_back() >= 1);
    CHECK(held_open(steam) && pads.open.size() == base + 1);

    detach(steam); detach(xbox); detach(xb2);
    presses(pads);
    CHECK(pads.open.size() == base - 2);
    for (SDL_Gamepad *p : pads.open) SDL_CloseGamepad(p);
    SDL_Quit();
    printf("%s: %d checks, %d failed\n", s_fail ? "FAIL" : "PASS", s_checks, s_fail);
    return s_fail ? 1 : 0;
}
