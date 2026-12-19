/*
 * controls.c -- button mapping for the keyboard and the PC controller
 *.
 *
 * The title reads a console gamepad through its XAPI XInputGetState, which
 * xapi_input_hle.c answers on the host. This module turns a physical XInput
 * controller and the keyboard into that console state through the player's
 * bindings; the launcher's Controls page edits them (which
 * replaced the separate Controls window).
 *
 * Defaults: the controller maps like-for-like, with the bumpers on the two
 * console-only buttons (LB = White, RB = Black, as xemu and Cxbx-Reloaded
 * place them); the keyboard keeps the part-178 keys (Enter = Start, Space = A,
 * Esc = B, C = X, V = Y, Tab = Back, arrows = D-pad and left stick) and adds
 * Q/E for the triggers, R/F for Black/White and X for the left stick press
 * (L3: cancels a jump in the PS2 layout, beside C = Square and V = Triangle).
 */
#include <windows.h>
#include <xinput.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "controls.h"
#include "settings.h"
#include "pad_sdl.h"

HWND d3d8_GetHostWindow(void);   /* xboxrecomp d3d8_device.c */

/* ── Names ─────────────────────────────────────────────────────────── */

/* .ini token (the console pad's button, kept for old files) and the name
 * shown in the launcher: the PS2 button in that place, since the game uses
 * the PS2 layout (ctlscheme.h). */
static const struct { const char *ini; const WCHAR *label; } k_ctl[CTL_COUNT] = {
    { "A", L"Cross" }, { "B", L"Circle" }, { "X", L"Square" }, { "Y", L"Triangle" },
    { "Black", L"R1" }, { "White", L"L1" },
    { "LeftTrigger", L"L2" }, { "RightTrigger", L"R2" },
    { "Start", L"Start" }, { "Back", L"Select" },
    { "LeftStickPress", L"L3  (left stick press)" }, { "RightStickPress", L"R3  (right stick press)" },
    { "DpadUp", L"D-pad up" }, { "DpadDown", L"D-pad down" },
    { "DpadLeft", L"D-pad left" }, { "DpadRight", L"D-pad right" },
    { "LeftStickUp", L"Left stick up" }, { "LeftStickDown", L"Left stick down" },
    { "LeftStickLeft", L"Left stick left" }, { "LeftStickRight", L"Left stick right" },
    { "RightStickUp", L"Right stick up" }, { "RightStickDown", L"Right stick down" },
    { "RightStickLeft", L"Right stick left" }, { "RightStickRight", L"Right stick right" },
};

static const struct { const char *ini; const WCHAR *label; } k_pad[PAD_COUNT] = {
    { "None", L"" }, { "A", L"A" }, { "B", L"B" }, { "X", L"X" }, { "Y", L"Y" },
    { "LB", L"Left bumper" }, { "RB", L"Right bumper" },
    { "LT", L"Left trigger" }, { "RT", L"Right trigger" },
    { "Start", L"Start" }, { "Back", L"Back" },
    { "LS", L"Left stick press" }, { "RS", L"Right stick press" },
    { "DpadUp", L"D-pad up" }, { "DpadDown", L"D-pad down" },
    { "DpadLeft", L"D-pad left" }, { "DpadRight", L"D-pad right" },
};

/* XINPUT_GAMEPAD button bit of each digital PAD_* (0 = a trigger). */
static const WORD k_pad_bit[PAD_COUNT] = {
    0, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
    XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0,
    XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_BACK,
    XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
    XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN,
    XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT,
};

/* Key names: stable for the .ini, readable in the window. */
static const struct { BYTE vk; const char *name; } k_keys[] = {
    { VK_SPACE, "Space" }, { VK_RETURN, "Enter" }, { VK_ESCAPE, "Escape" },
    { VK_TAB, "Tab" }, { VK_BACK, "Backspace" }, { VK_CAPITAL, "CapsLock" },
    { VK_UP, "Up" }, { VK_DOWN, "Down" }, { VK_LEFT, "Left" }, { VK_RIGHT, "Right" },
    { VK_LSHIFT, "LeftShift" }, { VK_RSHIFT, "RightShift" }, { VK_SHIFT, "Shift" },
    { VK_LCONTROL, "LeftCtrl" }, { VK_RCONTROL, "RightCtrl" }, { VK_CONTROL, "Ctrl" },
    { VK_INSERT, "Insert" }, { VK_DELETE, "Delete" }, { VK_HOME, "Home" },
    { VK_END, "End" }, { VK_PRIOR, "PageUp" }, { VK_NEXT, "PageDown" },
    { VK_NUMPAD0, "Num0" }, { VK_NUMPAD1, "Num1" }, { VK_NUMPAD2, "Num2" },
    { VK_NUMPAD3, "Num3" }, { VK_NUMPAD4, "Num4" }, { VK_NUMPAD5, "Num5" },
    { VK_NUMPAD6, "Num6" }, { VK_NUMPAD7, "Num7" }, { VK_NUMPAD8, "Num8" },
    { VK_NUMPAD9, "Num9" }, { VK_MULTIPLY, "Num*" }, { VK_ADD, "Num+" },
    { VK_SUBTRACT, "Num-" }, { VK_DECIMAL, "Num." }, { VK_DIVIDE, "Num/" },
    { VK_OEM_1, ";" }, { VK_OEM_PLUS, "=" }, { VK_OEM_COMMA, "," },
    { VK_OEM_MINUS, "-" }, { VK_OEM_PERIOD, "." }, { VK_OEM_2, "/" },
    { VK_OEM_3, "`" }, { VK_OEM_4, "[" }, { VK_OEM_5, "\\" }, { VK_OEM_6, "]" },
    { VK_OEM_7, "'" },
};

static void key_name(BYTE vk, char *out, size_t n)
{
    size_t i;
    if (!vk) { out[0] = '\0'; return; }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { snprintf(out, n, "%c", vk); return; }
    if (vk >= VK_F1 && vk <= VK_F24) { snprintf(out, n, "F%d", vk - VK_F1 + 1); return; }
    for (i = 0; i < sizeof k_keys / sizeof k_keys[0]; i++)
        if (k_keys[i].vk == vk) { snprintf(out, n, "%s", k_keys[i].name); return; }
    snprintf(out, n, "Key0x%02X", vk);
}

static BYTE key_parse(const char *s)
{
    size_t i;
    unsigned v;
    if (!s[0] || !_stricmp(s, "None")) return 0;
    if (!s[1] && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z') || (s[0] >= '0' && s[0] <= '9')))
        return (BYTE)toupper((unsigned char)s[0]);
    if ((s[0] == 'F' || s[0] == 'f') && s[1] >= '1' && s[1] <= '9') {
        int f = atoi(s + 1);
        if (f >= 1 && f <= 24) return (BYTE)(VK_F1 + f - 1);
    }
    for (i = 0; i < sizeof k_keys / sizeof k_keys[0]; i++)
        if (!_stricmp(k_keys[i].name, s)) return k_keys[i].vk;
    if (sscanf(s, "Key0x%x", &v) == 1 && v > 0 && v < 256) return (BYTE)v;
    return 0;
}

/* ── Settings ──────────────────────────────────────────────────────── */

void controls_defaults(ControlMap *m)
{
    static const BYTE keys[CTL_COUNT] = {
        [CTL_A] = VK_SPACE, [CTL_B] = VK_ESCAPE, [CTL_X] = 'C', [CTL_Y] = 'V',
        [CTL_BLACK] = 'R', [CTL_WHITE] = 'F', [CTL_LT] = 'Q', [CTL_RT] = 'E',
        [CTL_START] = VK_RETURN, [CTL_BACK] = VK_TAB, [CTL_L3] = 'X',
        [CTL_DUP] = VK_UP, [CTL_DDOWN] = VK_DOWN, [CTL_DLEFT] = VK_LEFT, [CTL_DRIGHT] = VK_RIGHT,
        [CTL_LS_UP] = VK_UP, [CTL_LS_DOWN] = VK_DOWN, [CTL_LS_LEFT] = VK_LEFT, [CTL_LS_RIGHT] = VK_RIGHT,
    };
    static const BYTE pads[CTL_PAD_COUNT] = {
        [CTL_A] = PAD_A, [CTL_B] = PAD_B, [CTL_X] = PAD_X, [CTL_Y] = PAD_Y,
        [CTL_BLACK] = PAD_RB, [CTL_WHITE] = PAD_LB, [CTL_LT] = PAD_LT, [CTL_RT] = PAD_RT,
        [CTL_START] = PAD_START, [CTL_BACK] = PAD_BACK, [CTL_L3] = PAD_LS, [CTL_R3] = PAD_RS,
        [CTL_DUP] = PAD_DUP, [CTL_DDOWN] = PAD_DDOWN, [CTL_DLEFT] = PAD_DLEFT, [CTL_DRIGHT] = PAD_DRIGHT,
    };
    memcpy(m->key, keys, sizeof m->key);
    memcpy(m->pad, pads, sizeof m->pad);
}

/* settings.h names one binding per control in the CTL_* order, and the
 * controller inputs in the PAD_* order. */
typedef char controls_settings_keys[(SETTINGS_KEY_CONTROLS == CTL_COUNT) ? 1 : -1];
typedef char controls_settings_pads[(SETTINGS_PAD_CONTROLS == CTL_PAD_COUNT) ? 1 : -1];

void controls_from_settings(ControlMap *m, const Settings *s)
{
    int i, j;
    controls_defaults(m);
    for (i = 0; i < CTL_COUNT; i++)
        m->key[i] = key_parse(settings_get(s, S_KEY_FIRST + i));
    for (i = 0; i < CTL_PAD_COUNT; i++) {
        j = settings_choice_index(s, S_PAD_FIRST + i);
        m->pad[i] = (BYTE)(j > 0 && j < PAD_COUNT ? j : PAD_NONE);
    }
}

/* Cross and Start always have a key on the keyboard: without them a player
 * with no controller cannot confirm in the menus or pause. None for either
 * (a settings.ini edited by hand) gets the default key back when no other
 * control uses it; said in the log either way. */
void controls_keep_essential(ControlMap *m)
{
    static const struct { int ctl; BYTE vk; const char *name; } k_need[] = {
        { CTL_A, VK_SPACE, "Cross" }, { CTL_START, VK_RETURN, "Start" },
    };
    size_t i;
    int j;
    for (i = 0; i < sizeof k_need / sizeof k_need[0]; i++) {
        char key[16];
        BOOL taken = FALSE;
        if (m->key[k_need[i].ctl]) continue;
        for (j = 0; j < CTL_COUNT; j++)
            if (m->key[j] == k_need[i].vk) taken = TRUE;
        key_name(k_need[i].vk, key, sizeof key);
        if (taken) {
            printf("Controls:   %s has no key and %s is used: choose one in the launcher\n", k_need[i].name, key);
            continue;
        }
        m->key[k_need[i].ctl] = k_need[i].vk;
        printf("Controls:   %s had no key: %s used\n", k_need[i].name, key);
    }
}

void controls_to_settings(const ControlMap *m, Settings *s)
{
    int i;
    char name[32];
    for (i = 0; i < CTL_COUNT; i++) {
        key_name(m->key[i], name, sizeof name);
        settings_set(s, S_KEY_FIRST + i, name[0] ? name : "None");
    }
    for (i = 0; i < CTL_PAD_COUNT; i++)
        settings_set(s, S_PAD_FIRST + i, k_pad[m->pad[i] < PAD_COUNT ? m->pad[i] : 0].ini);
}

/* ── The live mapping ──────────────────────────────────────────────── */

static SRWLOCK s_lock = SRWLOCK_INIT;
static ControlMap s_map;
static volatile LONG s_map_set = 0;
static volatile LONG s_suspended = 0;

void controls_set_current(const ControlMap *m)
{
    AcquireSRWLockExclusive(&s_lock);
    s_map = *m;
    s_map_set = 1;
    ReleaseSRWLockExclusive(&s_lock);
}

void controls_get_current(ControlMap *m)
{
    AcquireSRWLockShared(&s_lock);
    if (s_map_set) *m = s_map;
    ReleaseSRWLockShared(&s_lock);
    if (!s_map_set) controls_defaults(m);
}

void controls_set_suspended(BOOL on) { InterlockedExchange(&s_suspended, on ? 1 : 0); }
BOOL controls_suspended(void)        { return s_suspended != 0; }

/* ── Who plays on which port ─────────────────────────────────────────
 *
 * Each controller -- an Xbox one (an XInput index) or one SDL reads (a
 * pad_sdl slot: PlayStation, Steam, Switch ...) -- gets a port, its player,
 * when it is first seen, and keeps it until it is unplugged or turned off; no
 * other controller moves then, as on the console's four ports. An Xbox
 * controller takes the port of its XInput index when that port is free
 * (always, with Xbox controllers alone: the ports are then XInput's own); any
 * other controller takes the lowest free port. So a DualSense alone is player
 * 1; beside an Xbox controller already there it is player 2; an Xbox
 * controller turned on beside a DualSense playing on port 0 becomes player 2
 * instead of taking player 1 from it. A fifth controller waits for a free port.
 * When a tool starts showing SDL's controllers as virtual Xbox ones, the ports
 * are XInput's own from then on: player 1 stays player 1.
 * The map is kept under s_port_lock: the title may ask from more than one
 * thread.
 *
 * XBOX_SDL_PADS=0 (tests): controls_read_pad asks XInput for the port's own
 * index, and nothing below runs. */
enum { SRC_NONE, SRC_XI, SRC_SDL };
static SRWLOCK s_port_lock = SRWLOCK_INIT;
static struct { int kind, index; DWORD id; } s_port[4];  /* who plays on each port */
static int   s_xi_port[4] = { -1, -1, -1, -1 };      /* port of each XInput index, -1: none */
static DWORD s_xi_checked[4];                         /* last look at an index with no port */
static BOOL  s_xi_looked;
static DWORD s_sdl_id[PADSDL_SLOTS];                   /* each slot's pad as last seen, 0: none */
static int   s_sdl_port[PADSDL_SLOTS] = { -1, -1, -1, -1 };

BOOL controls_sdl_on(void) { return padsdl_on() != 0; }

/* One line per change, for bug reports. */
static void port_log(int port, const char *what, int index)
{
    static LONG lines = 0;
    if (InterlockedIncrement(&lines) <= 200) {
        if (index >= 0) fprintf(stderr, "[PAD] player %d: %s %d\n", port + 1, what, index);
        else fprintf(stderr, "[PAD] player %d: %s\n", port + 1, what);
        fflush(stderr);
    }
}

static int free_port(int prefer)
{
    int p;
    if (prefer >= 0 && prefer < 4 && s_port[prefer].kind == SRC_NONE) return prefer;
    for (p = 0; p < 4; p++)
        if (s_port[p].kind == SRC_NONE) return p;
    return -1;
}

static void port_clear(int port)
{
    if (s_port[port].kind == SRC_XI) {
        s_xi_port[s_port[port].index] = -1;
        s_xi_checked[s_port[port].index] = GetTickCount();
    }
    if (s_port[port].kind == SRC_SDL) s_sdl_port[s_port[port].index] = -1;
    if (s_port[port].kind != SRC_NONE) port_log(port, "no controller", -1);
    s_port[port].kind = SRC_NONE;
    s_port[port].index = -1;
    s_port[port].id = 0;
}

static void map_update(void)
{
    DWORD ids[PADSDL_SLOTS], now = GetTickCount();
    XINPUT_STATE st;
    static int tool_was = 0;
    int k, j, p, tool = padsdl_list(ids);
    if (tool && !tool_was) {
        for (p = 0; p < 4; p++) port_clear(p);
        s_xi_looked = FALSE;                    /* every index is looked at just below */
    }
    tool_was = tool;
    /* SDL's pads unplugged (or another one in their slot): their port is free */
    for (j = 0; j < PADSDL_SLOTS; j++)
        if (s_sdl_id[j] && s_sdl_id[j] != ids[j]) {
            if (s_sdl_port[j] >= 0) port_clear(s_sdl_port[j]);
            s_sdl_id[j] = 0;
        }
    /* Xbox controllers with no port: looked for at most once a second (XInput is
     * slow to ask an empty index), all at the first call; before SDL's
     * pads, so that an Xbox controller already on keeps its index's port.
     * Index 0 at every read while nobody plays on port 0: player 1's
     * controller, lost for a moment by its radio, is back at the next read. */
    for (k = 0; k < 4; k++)
        if (s_xi_port[k] < 0 && (!s_xi_looked || now - s_xi_checked[k] >= 1000 ||
                                 (k == 0 && s_port[0].kind == SRC_NONE))) {
            s_xi_checked[k] = now;
            if (XInputGetState((DWORD)k, &st) == ERROR_SUCCESS && (p = free_port(k)) >= 0) {
                s_port[p].kind = SRC_XI;
                s_port[p].index = k;
                s_port[p].id = 0;
                s_xi_port[k] = p;
                port_log(p, "XInput controller", k);
            }
        }
    s_xi_looked = TRUE;
    /* SDL's pads with no port: the lowest free one */
    for (j = 0; j < PADSDL_SLOTS; j++)
        if (ids[j] && (s_sdl_id[j] != ids[j] || s_sdl_port[j] < 0)) {
            s_sdl_id[j] = ids[j];
            if ((p = free_port(-1)) < 0) continue;
            s_port[p].kind = SRC_SDL;
            s_port[p].index = j;
            s_port[p].id = ids[j];
            s_sdl_port[j] = p;
            padsdl_set_player(j, ids[j], p);
            {
                char name[64];
                padsdl_name(j, ids[j], name, sizeof name);
                port_log(p, name[0] ? name : "controller", -1);
            }
        }
}

/* The state of the controller playing on `port`. */
static BOOL port_state(DWORD port, XINPUT_STATE *st)
{
    BOOL ok = FALSE;
    AcquireSRWLockExclusive(&s_port_lock);
    map_update();
    switch (s_port[port].kind) {
    case SRC_XI:
        ok = XInputGetState((DWORD)s_port[port].index, st) == ERROR_SUCCESS;
        if (!ok) port_clear((int)port);         /* unplugged or turned off */
        break;
    case SRC_SDL:
        ok = padsdl_state(s_port[port].index, s_port[port].id, &st->Gamepad);
        if (!ok) port_clear((int)port);
        break;
    }
    ReleaseSRWLockExclusive(&s_port_lock);
    return ok;
}

BOOL controls_port_present(DWORD port)
{
    XINPUT_STATE st;
    if (!padsdl_on() || port >= 4) return FALSE;
    memset(&st, 0, sizeof st);
    return port_state(port, &st);
}

void controls_port_rumble(DWORD port, WORD left, WORD right)
{
    int kind, index;
    DWORD id;
    if (!padsdl_on() || port >= 4) return;
    AcquireSRWLockShared(&s_port_lock);
    kind = s_port[port].kind;
    index = s_port[port].index;
    id = s_port[port].id;
    ReleaseSRWLockShared(&s_port_lock);
    if (kind == SRC_XI) {
        XINPUT_VIBRATION v;
        v.wLeftMotorSpeed = left;
        v.wRightMotorSpeed = right;
        XInputSetState((DWORD)index, &v);
    } else if (kind == SRC_SDL) {
        padsdl_rumble(index, id, left, right);
    }
}

/* Console button bit or analog index of each control. */
static void apply(ControlsPad *p, int ctl, BYTE value)
{
    static const WORD digital[CTL_PAD_COUNT] = {
        [CTL_START] = 0x10, [CTL_BACK] = 0x20, [CTL_L3] = 0x40, [CTL_R3] = 0x80,
        [CTL_DUP] = 0x01, [CTL_DDOWN] = 0x02, [CTL_DLEFT] = 0x04, [CTL_DRIGHT] = 0x08,
    };
    if (!value) return;
    if (ctl <= CTL_RT) {
        if (value > p->analog[ctl]) p->analog[ctl] = value;
    } else if (ctl < CTL_PAD_COUNT) {
        p->buttons |= digital[ctl];
    } else {
        switch (ctl) {
        case CTL_LS_UP:    p->ly =  32767; break;
        case CTL_LS_DOWN:  p->ly = -32767; break;
        case CTL_LS_LEFT:  p->lx = -32767; break;
        case CTL_LS_RIGHT: p->lx =  32767; break;
        case CTL_RS_UP:    p->ry =  32767; break;
        case CTL_RS_DOWN:  p->ry = -32767; break;
        case CTL_RS_LEFT:  p->rx = -32767; break;
        case CTL_RS_RIGHT: p->rx =  32767; break;
        }
    }
}

/* 0..255 for a controller input: triggers are analog, buttons 0 or 255. */
static BYTE pad_value(const XINPUT_GAMEPAD *g, int src)
{
    if (src == PAD_LT) return g->bLeftTrigger;
    if (src == PAD_RT) return g->bRightTrigger;
    if (src > PAD_NONE && src < PAD_COUNT && k_pad_bit[src])
        return (g->wButtons & k_pad_bit[src]) ? 255 : 0;
    return 0;
}

/* Test only: XBOX_INPUT_FAKEPAD=1 -- a virtual controller and keyboard on port 0, pressed from the
 * diagnostic port (`press PAD:LB 700`, `press KEY:Space 300`). It stands where the physical XInput
 * controller and the keyboard stand: its buttons go through the player's bindings (settings.ini
 * [Controls]), then the game's own reading, PS2 button order included, exactly like a real one -- so a
 * test sees what a player would get. The physical controllers and the keyboard are then ignored (also
 * with XBOX_INPUT_HOST=0). Off by default. */
static const struct { const char *name; WORD bit; int trig; } k_fake[] = {
    { "A", XINPUT_GAMEPAD_A, 0 }, { "B", XINPUT_GAMEPAD_B, 0 }, { "X", XINPUT_GAMEPAD_X, 0 },
    { "Y", XINPUT_GAMEPAD_Y, 0 }, { "LB", XINPUT_GAMEPAD_LEFT_SHOULDER, 0 },
    { "RB", XINPUT_GAMEPAD_RIGHT_SHOULDER, 0 }, { "LT", 0, 1 }, { "RT", 0, 2 },
    { "Start", XINPUT_GAMEPAD_START, 0 }, { "Back", XINPUT_GAMEPAD_BACK, 0 },
    { "LS", XINPUT_GAMEPAD_LEFT_THUMB, 0 }, { "RS", XINPUT_GAMEPAD_RIGHT_THUMB, 0 },
    { "DpadUp", XINPUT_GAMEPAD_DPAD_UP, 0 }, { "DpadDown", XINPUT_GAMEPAD_DPAD_DOWN, 0 },
    { "DpadLeft", XINPUT_GAMEPAD_DPAD_LEFT, 0 }, { "DpadRight", XINPUT_GAMEPAD_DPAD_RIGHT, 0 },
    /* sticks pushed all the way: trig 10..17 = left stick left, right, up, down, right stick the same */
    { "LSLeft", 0, 10 }, { "LSRight", 0, 11 }, { "LSUp", 0, 12 }, { "LSDown", 0, 13 },
    { "RSLeft", 0, 14 }, { "RSRight", 0, 15 }, { "RSUp", 0, 16 }, { "RSDown", 0, 17 },
};
#define NFAKE (sizeof k_fake / sizeof k_fake[0])
/* GetTickCount64 deadlines: one never set (0) is always in the past (as 32-bit
 * ticks, past 24.9 days of Windows uptime, every button read as held). */
static volatile ULONGLONG s_fake_until[NFAKE];
static volatile ULONGLONG s_fake_key_until[256];

int controls_fake_enabled(void)
{
    static int v = -1;
    v = 0;                                      /* the real controllers, always */
    return v;
}

int controls_fake_press(const char *name, int ms)
{
    ULONGLONG until = GetTickCount64() + (ULONGLONG)(ms > 0 ? ms : 150);
    size_t i;
    if (!controls_fake_enabled()) return 0;
    if (!_strnicmp(name, "PAD:", 4)) {
        for (i = 0; i < NFAKE; i++)
            if (!_stricmp(name + 4, k_fake[i].name)) { s_fake_until[i] = until; return 1; }
        return 0;
    }
    if (!_strnicmp(name, "KEY:", 4)) {
        BYTE vk = key_parse(name + 4);
        if (!vk) return 0;
        s_fake_key_until[vk] = until;
        return 1;
    }
    return 0;
}

static void fake_state(XINPUT_STATE *st)
{
    ULONGLONG now = GetTickCount64();
    size_t i;
    for (i = 0; i < NFAKE; i++) {
        if (s_fake_until[i] <= now) continue;
        st->Gamepad.wButtons |= k_fake[i].bit;
        switch (k_fake[i].trig) {
        case 1: st->Gamepad.bLeftTrigger = 255; break;
        case 2: st->Gamepad.bRightTrigger = 255; break;
        case 10: st->Gamepad.sThumbLX = -32767; break;
        case 11: st->Gamepad.sThumbLX = 32767; break;
        case 12: st->Gamepad.sThumbLY = 32767; break;
        case 13: st->Gamepad.sThumbLY = -32767; break;
        case 14: st->Gamepad.sThumbRX = -32767; break;
        case 15: st->Gamepad.sThumbRX = 32767; break;
        case 16: st->Gamepad.sThumbRY = 32767; break;
        case 17: st->Gamepad.sThumbRY = -32767; break;
        }
    }
}

BOOL controls_read_pad(DWORD port, ControlsPad *out)
{
    XINPUT_STATE st;
    ControlMap m;
    int i;

    memset(out, 0, sizeof *out);
    memset(&st, 0, sizeof st);
    /* The controller that plays on the port (port_state); with XBOX_SDL_PADS=0,
     * the XInput controller of the port's own index. */
    if (controls_fake_enabled()) {
        if (port != 0) return FALSE;
        fake_state(&st);
    } else if (port >= 4 || (!padsdl_on() ? XInputGetState(port, &st) != ERROR_SUCCESS
                                          : !port_state(port, &st))) return FALSE;
    if (s_suspended) return TRUE;               /* connected, but idle for now */
    controls_get_current(&m);
    for (i = 0; i < CTL_PAD_COUNT; i++) {
        BYTE v = pad_value(&st.Gamepad, m.pad[i]);
        /* A trigger driving a digital control needs a firm press. */
        if (i > CTL_RT && v && v < 30) v = 0;
        apply(out, i, v);
    }
    out->lx = st.Gamepad.sThumbLX;
    out->ly = st.Gamepad.sThumbLY;
    out->rx = st.Gamepad.sThumbRX;
    out->ry = st.Gamepad.sThumbRY;
    return TRUE;
}

/* Test only: XBOX_INPUT_AUTOKEY=K@20,Space@30 -- a keyboard key
 * held for 300 ms at each time (seconds after the first keyboard read), as
 * if it had been pressed, so a test can show a binding at work without
 * typing into the desktop. It goes through the player's bindings like a
 * real key, and needs no window in front. Key names as in the .ini. */
static BOOL autokey_held(BYTE vk)
{
    static int parsed = 0, n = 0;
    static struct { BYTE vk; DWORD at_ms; } ev[64];
    static DWORD t0;
    DWORD now = GetTickCount();
    int i;
    if (!parsed) {
        const char *e = getenv("XBOX_INPUT_AUTOKEY");
        parsed = 1;
        t0 = now;
        while (e && *e && n < 64) {
            char name[24];
            size_t k = 0;
            while (*e && *e != '@' && k < sizeof name - 1) name[k++] = *e++;
            name[k] = 0;
            if (*e != '@') break;
            ev[n].at_ms = (DWORD)(strtod(e + 1, (char **)&e) * 1000.0);
            ev[n].vk = key_parse(name);
            if (ev[n].vk) n++;
            if (*e == ',') e++;
        }
        if (n) { fprintf(stderr, "  [CONTROLS] autokey: %d key press(es)\n", n); fflush(stderr); }
    }
    for (i = 0; i < n; i++)
        if (ev[i].vk == vk && now - t0 >= ev[i].at_ms && now - t0 < ev[i].at_ms + 300) return TRUE;
    return FALSE;
}

void controls_read_keyboard(ControlsPad *io)
{
    ControlMap m;
    int i;
    HWND game = d3d8_GetHostWindow();
    BOOL front;
    if (s_suspended || !game) return;
    /* Real keys only while the game window itself is in front: not in one
     * of our windows, not in another program. Nor while Alt is held: Alt is
     * never a binding, and Alt+Enter (full screen) or Alt+Tab must not also
     * press what Enter or Tab is bound to (Start, Select). */
    front = GetForegroundWindow() == game && !(GetAsyncKeyState(VK_MENU) & 0x8000);
    if (controls_fake_enabled()) front = FALSE;     /* test keyboard only */
    controls_get_current(&m);
    for (i = 0; i < CTL_COUNT; i++)
        if (m.key[i] && ((front && (GetAsyncKeyState(m.key[i]) & 0x8000)) || autokey_held(m.key[i])
                         || (controls_fake_enabled() && s_fake_key_until[m.key[i]] > GetTickCount64())))
            apply(io, i, 255);
}

/* ── For the launcher's Controls page ──────────────────── */

const WCHAR *controls_label(int ctl)
{
    return ctl >= 0 && ctl < CTL_COUNT ? k_ctl[ctl].label : L"";
}

const WCHAR *controls_pad_label(int pad)
{
    return pad > PAD_NONE && pad < PAD_COUNT ? k_pad[pad].label : L"";
}

void controls_key_label(BYTE vk, WCHAR *out, int n)
{
    char a[32];
    key_name(vk, a, sizeof a);
    if (!MultiByteToWideChar(CP_ACP, 0, a, -1, out, n)) out[0] = 0;
}

/* The key a WM_KEYDOWN / WM_SYSKEYDOWN names, left and right Shift / Ctrl
 * told apart; 0 for the keys the window keeps (Alt, F10, F11, F12, Windows). */
BYTE controls_key_from_msg(WPARAM wp, LPARAM lp)
{
    UINT vk = (UINT)wp;
    if (vk == VK_SHIFT || vk == VK_CONTROL) {
        UINT sc = (UINT)((lp >> 16) & 0xFF) | ((lp & (1 << 24)) ? 0xE000u : 0u);
        UINT lr = MapVirtualKeyW(sc, MAPVK_VSC_TO_VK_EX);
        if (lr) vk = lr;
        if (vk == VK_CONTROL) vk = (lp & (1 << 24)) ? VK_RCONTROL : VK_LCONTROL;
    }
    if (vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU || vk == VK_F10 || vk == VK_F11 ||
        vk == VK_F12 || vk == VK_LWIN || vk == VK_RWIN || vk == 0 || vk > 255)
        return 0;
    return (BYTE)vk;
}

void controls_pad_snap(ControlsPadSnap *s)
{
    int i;
    for (i = 0; i < 4; i++) {
        XINPUT_STATE st;
        memset(&st, 0, sizeof st);
        XInputGetState((DWORD)i, &st);
        s->buttons[i] = st.Gamepad.wButtons;
        s->trig[i][0] = st.Gamepad.bLeftTrigger;
        s->trig[i][1] = st.Gamepad.bRightTrigger;
    }
}

/* A controller input pressed since the snapshot (PAD_*), or PAD_NONE. Held
 * inputs are not seen again: the snapshot follows the controllers. */
int controls_pad_newly_pressed(ControlsPadSnap *s)
{
    int i, p, got = PAD_NONE;
    for (i = 0; i < 4 && got == PAD_NONE; i++) {
        XINPUT_STATE st;
        memset(&st, 0, sizeof st);
        if (XInputGetState((DWORD)i, &st) != ERROR_SUCCESS) continue;
        for (p = PAD_A; p < PAD_COUNT && got == PAD_NONE; p++) {
            BOOL now, before;
            if (p == PAD_LT) { now = st.Gamepad.bLeftTrigger > 100; before = s->trig[i][0] > 100; }
            else if (p == PAD_RT) { now = st.Gamepad.bRightTrigger > 100; before = s->trig[i][1] > 100; }
            else { now = (st.Gamepad.wButtons & k_pad_bit[p]) != 0; before = (s->buttons[i] & k_pad_bit[p]) != 0; }
            if (now && !before) got = p;
        }
        s->buttons[i] = st.Gamepad.wButtons;
        s->trig[i][0] = st.Gamepad.bLeftTrigger;
        s->trig[i][1] = st.Gamepad.bRightTrigger;
    }
    return got;
}
