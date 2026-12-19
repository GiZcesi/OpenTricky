/*
 * pad_route.c -- see pad_route.h.
 */
#include <stdlib.h>
#include <string.h>

#include "pad_route.h"

#define VID_VALVE 0x28DEu
#define PID_STEAM_VIRTUAL 0x11FFu       /* the Xbox controller Steam Input shows to a game */

int pad_route_xinput(const char *path, unsigned vendor, unsigned product, int xbox_type)
{
    const char *p;
    if (xbox_type) return 1;
    if (vendor == VID_VALVE && product == PID_STEAM_VIRTUAL) return 1;
    if (!path) return 0;
    if (!strncmp(path, "XInput#", 7)) return 1;         /* SDL's own name for an XInput index */
    /* "IG_" in the path of a HID device: the HID side of an XInput controller
     * (Microsoft, "Comparison of XInput and DirectInput features") */
    for (p = path; *p; p++)
        if ((p[0] == 'I' || p[0] == 'i') && (p[1] == 'G' || p[1] == 'g') && p[2] == '_') return 1;
    return 0;
}

int pad_route_software_bus(const wchar_t *id)
{
    static const wchar_t k[] = L"ROOT\\";
    int i;
    if (!id) return 0;
    for (i = 0; k[i]; i++)
        if ((id[i] >= L'a' && id[i] <= L'z' ? id[i] - 32 : id[i]) != k[i]) return 0;
    return 1;
}

#ifdef _WIN32
#include <windows.h>
#include <xinput.h>
#include <cfgmgr32.h>

/* The device interface of every controller XInput reads (xusb22.sys and the
 * Xbox One drivers register it; XInput opens the controllers through it). */
static const GUID k_xusb = { 0xEC87F1E3, 0xC13B, 0x4100, { 0xB5, 0xF7, 0x8B, 0x84, 0xD5, 0x42, 0x60, 0xCB } };
/* DEVPKEY_Device_InstanceId */
static const DEVPROPKEY k_instance_id = { { 0x78c34fc8, 0x104a, 0x4aca, { 0x9e, 0xa4, 0x52, 0x4d, 0x52, 0x99, 0x6e, 0x57 } }, 256 };

typedef CONFIGRET (WINAPI *ListSizeFn)(PULONG, LPGUID, DEVINSTID_W, ULONG);
typedef CONFIGRET (WINAPI *ListFn)(LPGUID, DEVINSTID_W, PZZWSTR, ULONG, ULONG);
typedef CONFIGRET (WINAPI *PropFn)(LPCWSTR, const DEVPROPKEY *, DEVPROPTYPE *, PBYTE, PULONG, ULONG);
typedef CONFIGRET (WINAPI *LocateFn)(PDEVINST, DEVINSTID_W, ULONG);
typedef CONFIGRET (WINAPI *ParentFn)(PDEVINST, DEVINST, ULONG);
typedef CONFIGRET (WINAPI *IdFn)(DEVINST, PWSTR, ULONG, ULONG);

/* A controller with the XInput interface whose parent is a software bus
 * (ViGEmBus, which DS4Windows and most such tools use, and its like). */
static int virtual_xusb(void)
{
    static HMODULE m;
    static ListSizeFn list_size;
    static ListFn list;
    static PropFn prop;
    static LocateFn locate;
    static ParentFn parent;
    static IdFn get_id;
    wchar_t *paths = NULL, *p;
    ULONG n = 0;
    int found = 0;
    if (!m) {
        m = LoadLibraryExW(L"cfgmgr32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) return 0;
        list_size = (ListSizeFn)(void *)GetProcAddress(m, "CM_Get_Device_Interface_List_SizeW");
        list = (ListFn)(void *)GetProcAddress(m, "CM_Get_Device_Interface_ListW");
        prop = (PropFn)(void *)GetProcAddress(m, "CM_Get_Device_Interface_PropertyW");
        locate = (LocateFn)(void *)GetProcAddress(m, "CM_Locate_DevNodeW");
        parent = (ParentFn)(void *)GetProcAddress(m, "CM_Get_Parent");
        get_id = (IdFn)(void *)GetProcAddress(m, "CM_Get_Device_IDW");
    }
    if (!list_size || !list || !prop || !locate || !parent || !get_id) return 0;
    if (list_size(&n, (LPGUID)&k_xusb, NULL, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || n < 2) return 0;
    paths = (wchar_t *)calloc((size_t)n + 64, sizeof *paths);
    if (!paths) return 0;
    if (list((LPGUID)&k_xusb, NULL, paths, n + 62, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) paths[0] = 0;
    for (p = paths; *p && !found; p += wcslen(p) + 1) {
        wchar_t id[MAX_DEVICE_ID_LEN + 1] = L"", up[MAX_DEVICE_ID_LEN + 1] = L"";
        ULONG size = sizeof id - sizeof id[0];
        DEVPROPTYPE type = 0;
        DEVINST dev = 0, par = 0;
        if (prop(p, &k_instance_id, &type, (PBYTE)id, &size, 0) == CR_SUCCESS &&
            locate(&dev, id, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS && parent(&par, dev, 0) == CR_SUCCESS &&
            get_id(par, up, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS)
            found = pad_route_software_bus(up);
    }
    free(paths);
    return found;
}

/* In a game started from Steam, Steam's overlay answers XInput itself: the
 * controllers it handles then come as its own virtual one. Steam also tells
 * SDL which real controllers to leave alone (SDL_GAMECONTROLLER_IGNORE_DEVICES,
 * which SDL follows): with that list there is nothing to add. */
static int steam_virtual(void)
{
    typedef struct { XINPUT_CAPABILITIES caps; WORD vendor, product, version, unk1; DWORD unk2; } CapsEx;
    typedef DWORD (WINAPI *CapsExFn)(DWORD, DWORD, DWORD, CapsEx *);
    HMODULE x;
    CapsExFn caps_ex;
    DWORD i;
    if (!GetModuleHandleW(L"gameoverlayrenderer64.dll")) return 0;
    if (GetEnvironmentVariableW(L"SDL_GAMECONTROLLER_IGNORE_DEVICES", NULL, 0) > 1 ||
        GetEnvironmentVariableW(L"SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT", NULL, 0) > 1) return 0;
    x = GetModuleHandleW(L"xinput1_4.dll");
    caps_ex = x ? (CapsExFn)(void *)GetProcAddress(x, MAKEINTRESOURCEA(108)) : NULL;    /* XInputGetCapabilitiesEx */
    for (i = 0; caps_ex && i < XUSER_MAX_COUNT; i++) {
        CapsEx c;
        memset(&c, 0, sizeof c);
        if (caps_ex(1, i, 0, &c) == ERROR_SUCCESS && c.vendor == VID_VALVE && c.product == PID_STEAM_VIRTUAL) return 1;
    }
    return 0;
}

const char *pad_route_tool(void)
{
    if (virtual_xusb()) return "a virtual Xbox controller";
    if (steam_virtual()) return "Steam Input";
    return NULL;
}

#else

const char *pad_route_tool(void) { return NULL; }

#endif
