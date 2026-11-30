/* Custom map pictures -- see nv2a_cmtex.h. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nv2a_cmtex.h"

#define MAX_PICS 64
#define MAX_TEX  8              /* host textures kept per picture (one per size) */

typedef struct { uint32_t w, h; IDirect3DTexture8 *tex; } Made;
typedef struct { int used; uint32_t id; int w, h; uint8_t *px; uint32_t gen; Made made[MAX_TEX]; } Pic;

static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_cs;
static Pic g_pic[MAX_PICS];
static uint32_t g_addr[4];
static int g_naddr;
static uint32_t g_addr_id;
static volatile LONG g_any;     /* something registered: the pump looks */

static BOOL CALLBACK init_cs(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&g_cs);
    return TRUE;
}
static void lock(void) { InitOnceExecuteOnce(&g_once, init_cs, NULL, NULL); EnterCriticalSection(&g_cs); }
static void unlock(void) { LeaveCriticalSection(&g_cs); }

static Pic *find(uint32_t id)
{
    int i;
    for (i = 0; i < MAX_PICS; i++)
        if (g_pic[i].used && g_pic[i].id == id) return &g_pic[i];
    return NULL;
}

void cmtex_set_picture(uint32_t id, const uint8_t *bgra, int w, int h)
{
    Pic *p;
    uint8_t *copy;
    int i;
    if (!bgra || w <= 0 || h <= 0 || !(copy = (uint8_t *)malloc((size_t)w * h * 4))) return;
    memcpy(copy, bgra, (size_t)w * h * 4);
    lock();
    if (!(p = find(id))) {
        for (i = 0; i < MAX_PICS && g_pic[i].used; i++) ;
        if (i == MAX_PICS) i = (int)(id % MAX_PICS);   /* full: one is replaced */
        p = &g_pic[i];
        free(p->px);
        for (i = 0; i < MAX_TEX; i++) if (p->made[i].tex) p->made[i].tex->lpVtbl->Release(p->made[i].tex);
        memset(p, 0, sizeof *p);
    } else {
        free(p->px);
        for (i = 0; i < MAX_TEX; i++) if (p->made[i].tex) p->made[i].tex->lpVtbl->Release(p->made[i].tex);
        memset(p->made, 0, sizeof p->made);
    }
    p->used = 1; p->id = id; p->w = w; p->h = h; p->px = copy;
    unlock();
    InterlockedExchange(&g_any, 1);
}

void cmtex_set_addresses(const uint32_t *addr, int n, uint32_t id)
{
    int i;
    lock();
    g_naddr = n < 0 ? 0 : n > 4 ? 4 : n;
    for (i = 0; i < g_naddr; i++) g_addr[i] = addr[i] & 0x03FFFFFFu;
    g_addr_id = id;
    unlock();
    if (n > 0) InterlockedExchange(&g_any, 1);
}

/* Bilinear sample of the picture at (u, v) in [0, 1]. */
static void sample(const Pic *p, float u, float v, uint8_t out[4])
{
    float x = u * p->w - 0.5f, y = v * p->h - 0.5f, fx, fy;
    int x0, y0, x1, y1, k;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    x0 = (int)x; y0 = (int)y;
    if (x0 > p->w - 1) x0 = p->w - 1;
    if (y0 > p->h - 1) y0 = p->h - 1;
    x1 = x0 + 1 < p->w ? x0 + 1 : x0;
    y1 = y0 + 1 < p->h ? y0 + 1 : y0;
    fx = x - x0; fy = y - y0;
    if (fx > 1) fx = 1;
    if (fy > 1) fy = 1;
    for (k = 0; k < 4; k++) {
        float a = p->px[((size_t)y0 * p->w + x0) * 4 + k], b = p->px[((size_t)y0 * p->w + x1) * 4 + k];
        float c = p->px[((size_t)y1 * p->w + x0) * 4 + k], d = p->px[((size_t)y1 * p->w + x1) * 4 + k];
        float t = (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
        out[k] = (uint8_t)(t + 0.5f);
    }
}

/* The picture at w x h with its mip chain, as one host texture. */
static IDirect3DTexture8 *make(const Pic *p, uint32_t w, uint32_t h)
{
    uint32_t levels = 0, lw = w, lh = h, i, x, y;
    size_t total = 0, off = 0;
    const void *bits[16];
    uint8_t *pix;
    IDirect3DTexture8 *tex = NULL;
    for (;;) {
        total += (size_t)lw * lh * 4;
        levels++;
        if ((lw == 1 && lh == 1) || levels == 16) break;
        lw = lw > 1 ? lw / 2 : 1; lh = lh > 1 ? lh / 2 : 1;
    }
    if (!(pix = (uint8_t *)malloc(total))) return NULL;
    lw = w; lh = h;
    for (i = 0; i < levels; i++) {
        for (y = 0; y < lh; y++)
            for (x = 0; x < lw; x++)
                sample(p, (x + 0.5f) / lw, (y + 0.5f) / lh, pix + off + ((size_t)y * lw + x) * 4);
        bits[i] = pix + off;
        off += (size_t)lw * lh * 4;
        lw = lw > 1 ? lw / 2 : 1; lh = lh > 1 ? lh / 2 : 1;
    }
    if (FAILED(d3d8_CreateTextureFromLevels(w, h, levels, bits, &tex))) tex = NULL;
    free(pix);
    return tex;
}

static int tagged(const uint8_t *l0, uint32_t n0, uint32_t *id)
{
    uint32_t t, i;
    if (!l0 || n0 < 64) return 0;
    memcpy(&t, l0, 4);
    if ((t & 0xFFFF0000u) != 0xC3A50000u) return 0;
    for (i = 4; i < 64; i += 4)
        if (memcmp(l0 + i, &t, 4)) return 0;
    *id = t & 0xFFFFu;
    return 1;
}

IDirect3DTexture8 *cmtex_lookup(uint32_t offset, const uint8_t *level0, uint32_t n0, uint32_t w, uint32_t h)
{
    uint32_t id = 0;
    int i, found = 0, slot = -1;
    Pic *p;
    IDirect3DTexture8 *t = NULL;
    if (!g_any || w == 0 || h == 0) return NULL;
    lock();
    for (i = 0; i < g_naddr; i++)
        if (g_addr[i] == (offset & 0x03FFFFFFu)) { id = g_addr_id; found = 1; break; }
    if (!found) found = tagged(level0, n0, &id);
    if (!found && g_naddr) {   /* the log only: textures of a video's size uploaded meanwhile, once each */
        static uint32_t seen[16];
        static int nseen;
        int k;
        if (w <= 512 && h <= 512 && w >= 64) {
            for (k = 0; k < nseen && seen[k] != offset; k++) ;
            if (k == nseen && nseen < 16) {
                seen[nseen++] = offset;
                fprintf(stderr, "[CMTEX] not the venue screen: %ux%u texture at %08X (looking for %08X)\n",
                        w, h, offset, g_addr[0]);
            }
        }
    }
    if (found && (p = find(id)) != NULL) {
        for (i = 0; i < MAX_TEX; i++) {
            if (p->made[i].tex && p->made[i].w == w && p->made[i].h == h) { t = p->made[i].tex; break; }
            if (!p->made[i].tex && slot < 0) slot = i;
        }
        if (!t && (t = make(p, w, h)) != NULL) {
            if (slot < 0) { slot = 0; p->made[0].tex->lpVtbl->Release(p->made[0].tex); }
            p->made[slot].w = w; p->made[slot].h = h; p->made[slot].tex = t;
            fprintf(stderr, "[CMTEX] picture %u shown at %ux%u (texture at %08X)\n", (unsigned)id, w, h, offset);
        }
        if (t) t->lpVtbl->AddRef(t);
    }
    unlock();
    return t;
}
