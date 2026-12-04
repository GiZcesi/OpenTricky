/*
 * ot_d3d8_posix.c -- the 0.1.6 host/renderer entry points the Switch and
 * Linux backends do not implement.
 *
 * OpenTricky 0.1.6 grew a set of D3D11/DXGI features (the post chain, render
 * scale, bloom, temporal filter, the veil, frame pacing gates, the shader
 * prewarm list, the GPU mesh histogram and the Windows crash-report UI).  The
 * GL/VK backends in this fork predate them and keep the original look: every
 * entry point below answers "off" or does nothing, exactly like
 * xboxrecomp/src/d3d/d3d8_extras_off.c does when the extras are not built.
 *
 * These are deliberately explicit stubs, not silent link filler: the Switch
 * build ships with the extras off and docs/switch.md says so.  Port a feature
 * here (and wire the GL/VK draw path) before enabling it.
 */
#include <windows.h>
#include <SDL2/SDL.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "pad_sdl.h"
#include "crashreport.h"

/* ── PlayStation controllers: the Switch path is SDL in ot_pad.c ── */
int  padsdl_on(void) { return 0; }
int  padsdl_count(void) { return 0; }
void padsdl_list(DWORD id[PADSDL_SLOTS]) { memset(id, 0, sizeof(DWORD) * PADSDL_SLOTS); }
BOOL padsdl_state(int slot, DWORD id, XINPUT_GAMEPAD *out)
{
    (void)slot; (void)id; (void)out;
    return FALSE;
}
void padsdl_rumble(int slot, DWORD id, WORD left, WORD right)
{
    (void)slot; (void)id; (void)left; (void)right;
}
void padsdl_set_player(int slot, DWORD id, int player) { (void)slot; (void)id; (void)player; }
void padsdl_name(int slot, DWORD id, char *buf, size_t size)
{
    (void)slot; (void)id;
    if (buf && size) buf[0] = 0;
}
void padsdl_quit(DWORD wait_ms) { (void)wait_ms; }

/* ── Windows crash-report UI (the log still says what happened) ── */
int crashreport_on_gpu_failure(int lost, const char *details,
                               wchar_t *dir_out, size_t dir_out_len)
{
    (void)lost; (void)details; (void)dir_out; (void)dir_out_len;
    return 0;
}
void crashreport_gpu_dialog(int lost, const char *what, unsigned long hr,
                            unsigned long reason, const wchar_t *dir)
{
    (void)lost; (void)what; (void)hr; (void)reason; (void)dir;
}

/* ── The display rate, from SDL (the D3D11 backend uses DXGI) ── */
static LONG   s_rate_gen;
static double s_rate;

static double sdl_refresh_rate(void)
{
    SDL_DisplayMode m;
    if (SDL_GetDesktopDisplayMode(0, &m) == 0 && m.refresh_rate > 0)
        return (double)m.refresh_rate;
    return 60.0;
}

double d3d8_display_rate(LONG *gen)
{
    double r = sdl_refresh_rate();
    if (r != s_rate) { s_rate = r; s_rate_gen++; }
    if (gen) *gen = s_rate_gen;
    return s_rate;
}

double d3d8_monitor_rate(HWND hwnd, const char **src)
{
    (void)hwnd;
    if (src) *src = "SDL";
    return d3d8_display_rate(NULL);
}

void d3d8_test_display_hz_apply(void) {}
void d3d8_test_display_hz_restore(void) {}

/* ── Frame pacing gates: no DXGI flip model on the Switch ── */
int  d3d8_sync_gate(void) { return 0; }
int  d3d8_sync_queued(void) { return 0; }
long d3d8_sync_retired(void) { return 0; }
void d3d8_sync_gate_stats(double *stats_minus_count, unsigned long long *resync)
{
    if (stats_minus_count) *stats_minus_count = 0.0;
    if (resync) *resync = 0;
}
int  d3d8_sync_immediate(void) { return 0; }
void d3d8_sync_set_frame_clock(void (*shift)(double ms)) { (void)shift; }

/* ── 0.1.6 renderer features: off, as the original look ── */
int  d3d8_post_wanted(void) { return 0; }
int  d3d8_rscale_wanted(void) { return 100; }
int  d3d8_bloom_wanted(void) { return 0; }
int  d3d8_temporal_wanted(void) { return 0; }
int  d3d8_speedfx_wanted(void) { return 0; }
int  d3d8_VeilWanted(void) { return 0; }
void d3d8_VeilSetCullFn(int (*fn)(float *out)) { (void)fn; }

/* ── Host services ── */
void d3d8_HostExit(void);                 /* d3d8_gl_device.c / d3d8_vk_device.c */
void d3d8_HostExitCode(unsigned code) { (void)code; d3d8_HostExit(); }
void d3d8_SetHostExitHook(void (*fn)(void)) { (void)fn; }
void d3d8_SetGpuFailHook(void (*fn)(int, const char *, unsigned long, unsigned long))
{
    (void)fn;
}
void d3d8_NoteGuestFramebufferLock(void); /* d3d8_gl_device.c / d3d8_vk_device.c */
void d3d8_NoteGuestFramebufferLockAt(uint32_t va, const void *p)
{
    (void)va; (void)p;
    d3d8_NoteGuestFramebufferLock();
}
void d3d8_IdleFlush(void) {}

/* ── HUD 16:9 anchor, shader prewarm, pump histogram: D3D11-only ── */
void pgraph_d3d11_set_box169(float k169) { (void)k169; }
void shpw_set_xbe(const void *xbe, size_t size) { (void)xbe; (void)size; }
void nv2a_live_pb_hist_dump(void) {}
void nv2a_live_pb_hist_write(const char *path) { (void)path; }

/* ── The screenshot test .ini (hostui.c on Windows) ── */
void hostui_test_ini(const char *ini) { (void)ini; }

/* ── The log file, shared by stdout and stderr (main.c, Linux) ──
 * The Windows version uses a shareable append handle; on POSIX both streams
 * point at the same append-only descriptor. */
BOOL log_open_shared(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return FALSE;
    if (dup2(fd, fileno(stdout)) < 0 || dup2(fd, fileno(stderr)) < 0) {
        close(fd);
        return FALSE;
    }
    close(fd);                          /* the two duplicates stay open */
    return TRUE;
}
