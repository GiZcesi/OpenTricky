/*
 * hidden_pads_test.c -- host test of the title's controller calls
 * (port/src/xapi_input_hle.c) in a game nobody watches (XBOX_HIDDEN) and in a
 * shown one: what reaches the PC's controllers is counted by stand-ins of
 * controls.c and of the XInput layer. No game, no window, no controller.
 *
 *   cmake -DSSX_BUILD_TESTS=ON ... ; cmake --build ... --target hidden_pads_test
 *   hidden_pads_test hidden     no controller asked, opened or made to rumble;
 *                               the title has one at rest on port 0, and every
 *                               rumble order of its completes
 *   hidden_pads_test shown      each order goes to the controller that plays
 */
#include "../src/xapi_input_hle.c"

static int s_fail, s_checks, s_hidden;
#define CHECK(c) do { s_checks++; if (!(c)) { s_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- the stand-ins ---- */
static int n_xi_get, n_xi_set, n_present, n_rumble, n_read, n_keys;
static WORD last_left, last_right;
int d3d8_HostHidden(void) { return s_hidden; }
BOOL controls_sdl_on(void) { return TRUE; }
BOOL controls_port_present(DWORD port) { n_present++; return port == 0; }
void controls_port_rumble(DWORD port, WORD left, WORD right) { (void)port; n_rumble++; last_left = left; last_right = right; }
BOOL controls_read_pad(DWORD port, ControlsPad *out)
{
    n_read++;
    memset(out, 0, sizeof *out);
    if (port) return FALSE;
    out->buttons = 0x10;                /* Start held, the stick pushed */
    out->lx = 32767;
    return TRUE;
}
void controls_read_keyboard(ControlsPad *io) { n_keys++; io->analog[0] = 0xFF; }
int controls_fake_enabled(void) { return 0; }
DWORD xbox_InputGetState(DWORD port, hle_state_t *st) { (void)port; n_xi_get++; memset(st, 0, sizeof *st); return 0; }
DWORD xbox_InputSetState(DWORD port, const hle_vib_t *v) { (void)port; (void)v; n_xi_set++; return 0; }

/* ---- the guest: a small memory, its registers ---- */
#define GUEST 0x00100000u
static uint32_t s_mem[0x4000 / 4];
static uint32_t s_heap = GUEST + 0x2000u;
ptrdiff_t g_xbox_mem_offset;
__thread uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_xbox_tib_va;
uint32_t g_xbox_fake_hdr_va;
int g_lowacc_enabled;
volatile long g_xbox_log_flusher;
void xbox_lowaccess_log(unsigned va, void *ra) { (void)va; (void)ra; }
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment) { uint32_t p = s_heap; (void)alignment; s_heap += size; return p; }

/* A call of the title: its arguments, the return address, `ret N`. */
static uint32_t call(void (*fn)(void), int n, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    const uint32_t arg[4] = { a, b, c, d }, top = GUEST + 0x1000u;
    int i;
    g_esp = top - 4u - 4u * (uint32_t)n;
    for (i = 0; i < n; i++) MEM32(g_esp + 4u + 4u * (uint32_t)i) = arg[i];
    fn();
    CHECK(g_esp == top);
    return g_eax;
}

int main(int argc, char **argv)
{
    const uint32_t st = GUEST + 0x100u, fb = GUEST + 0x200u;
    uint32_t h, mask;
    int i, orders = 0;
    s_hidden = argc > 1 && !strcmp(argv[1], "hidden");
    if (!s_hidden && !(argc > 1 && !strcmp(argv[1], "shown"))) { printf("usage: hidden_pads_test hidden|shown\n"); return 2; }
    _putenv(s_hidden ? "XBOX_HIDDEN=1" : "XBOX_HIDDEN=");
    _putenv("XBOX_INPUT_HOST=");
    g_xbox_mem_offset = (ptrdiff_t)s_mem - (ptrdiff_t)GUEST;

    /* the title's start: the devices, port 0 opened (its device type is a constant of the image, never read through here) */
    mask = gamepad_mask();
    CHECK(mask == 1u);
    g_handle[0] = h = xbox_HeapAlloc(0x100, 16);
    /* a run: the pad read each tick, a rumble order at each landing and its end */
    for (i = 0; i < 3000; i++) {
        CHECK(call(sub_00180B89, 2, h, st, 0, 0) == 0u);
        if (s_hidden) {
            CHECK(MEM16(st + 4) == 0 && MEM8(st + 6) == 0 && MEM16(st + 14) == 0);      /* at rest */
        } else {
            CHECK(MEM16(st + 4) == 0x10 && MEM8(st + 6) == 0xFF && MEM16(st + 14) == 32767);
        }
        if (i % 20 == 0) {
            const int on = i % 40 == 0;
            MEM32(fb) = 0x103u;                                                         /* pending */
            MEM16(fb + 0x42) = (uint16_t)(on ? 40000 : 0);
            MEM16(fb + 0x44) = (uint16_t)(on ? 20000 : 0);
            CHECK(call(sub_00180BFA, 2, h, fb, 0, 0) == ERR_IO_PENDING);
            CHECK(MEM32(fb) == 0u);                                                     /* completed: the title polls it */
            orders++;
        }
    }
    if (s_hidden) {
        CHECK(n_rumble == 0 && n_xi_set == 0);
        CHECK(n_present == 0 && n_read == 0 && n_xi_get == 0 && n_keys == 0);
    } else {
        CHECK(n_rumble == orders && n_xi_set == 0);
        CHECK(last_left == 0 && last_right == 0);
        CHECK(n_read == 3000 && n_keys == 3000 && n_present > 0);
    }
    printf("hidden_pads_test %s: %d rumble orders of the title; to the PC: %d (controls.c), %d (XInput); controllers asked %d, read %d, XInput read %d, keyboard %d\n",
           argv[1], orders, n_rumble, n_xi_set, n_present, n_read, n_xi_get, n_keys);
    printf("hidden_pads_test: %d checks, %d failed -- %s\n", s_checks, s_fail, s_fail ? "FAIL" : "PASS");
    return s_fail != 0;
}
