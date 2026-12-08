/* Texture mods -- see nv2a_modtex.h. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nv2a_modtex.h"

typedef struct {
    int used, dead;
    uint32_t owner;
    int w, h;
    uint8_t *px;                /* BGRA, freed once the host texture is made */
    IDirect3DTexture8 *tex;     /* made by the pump on first use */
} Pic;

typedef struct {
    uint64_t key;
    uint32_t gw, gh, owner;
    int pic;
} Ent;

static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_cs;
static Pic *g_pic;
static int g_npic, g_cappic;
static Ent *g_ent;
static int g_nent, g_capent;
static volatile LONG g_gen, g_any;
static LONG g_seen;

static BOOL CALLBACK init_cs(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&g_cs);
    return TRUE;
}
static void lock(void) { InitOnceExecuteOnce(&g_once, init_cs, NULL, NULL); EnterCriticalSection(&g_cs); }
static void unlock(void) { LeaveCriticalSection(&g_cs); }

int modtex_put(uint32_t owner, uint64_t key, uint32_t gw, uint32_t gh,
               int pic, const uint8_t *bgra, int w, int h)
{
    int r = -1;
    lock();
    if (bgra) {
        uint8_t *copy;
        int i;
        if (w <= 0 || h <= 0 || w > 8192 || h > 8192) goto out;
        if (!(copy = (uint8_t *)malloc((size_t)w * h * 4))) goto out;
        memcpy(copy, bgra, (size_t)w * h * 4);
        for (i = 0; i < g_npic && g_pic[i].used; i++) ;
        if (i == g_npic) {
            if (g_npic == g_cappic) {
                int cap = g_cappic ? g_cappic * 2 : 64;
                Pic *p = (Pic *)realloc(g_pic, (size_t)cap * sizeof *p);
                if (!p) { free(copy); goto out; }
                g_pic = p;
                g_cappic = cap;
            }
            g_npic++;
        }
        memset(&g_pic[i], 0, sizeof g_pic[i]);
        g_pic[i].used = 1;
        g_pic[i].owner = owner;
        g_pic[i].w = w;
        g_pic[i].h = h;
        g_pic[i].px = copy;
        pic = i;
    }
    if (pic < 0 || pic >= g_npic || !g_pic[pic].used || g_pic[pic].dead) goto out;
    if (g_nent == g_capent) {
        int cap = g_capent ? g_capent * 2 : 128;
        Ent *e = (Ent *)realloc(g_ent, (size_t)cap * sizeof *e);
        if (!e) goto out;
        g_ent = e;
        g_capent = cap;
    }
    g_ent[g_nent].key = key;
    g_ent[g_nent].gw = gw;
    g_ent[g_nent].gh = gh;
    g_ent[g_nent].owner = owner;
    g_ent[g_nent].pic = pic;
    g_nent++;
    r = pic;
out:
    unlock();
    return r;
}

void modtex_drop(uint32_t owner)
{
    int i, k = 0;
    lock();
    for (i = 0; i < g_nent; i++)
        if (g_ent[i].owner != owner) g_ent[k++] = g_ent[i];
    g_nent = k;
    for (i = 0; i < g_npic; i++)
        if (g_pic[i].used && g_pic[i].owner == owner) g_pic[i].dead = 1;   /* freed by the pump */
    unlock();
}

void modtex_commit(void)
{
    lock();
    InterlockedExchange(&g_any, g_nent > 0);
    unlock();
    InterlockedIncrement(&g_gen);
}

int modtex_tick(void)
{
    LONG gen = g_gen;
    int i;
    if (gen == g_seen) return 0;
    lock();
    for (i = 0; i < g_npic; i++)
        if (g_pic[i].used && g_pic[i].dead) {
            if (g_pic[i].tex) g_pic[i].tex->lpVtbl->Release(g_pic[i].tex);
            free(g_pic[i].px);
            memset(&g_pic[i], 0, sizeof g_pic[i]);
        }
    unlock();
    g_seen = gen;
    return 1;
}

int modtex_wants(uint32_t w, uint32_t h)
{
    int i, r = 0;
    if (!g_any) return 0;
    lock();
    for (i = 0; i < g_nent && !r; i++)
        r = (!g_ent[i].gw || g_ent[i].gw == w) && (!g_ent[i].gh || g_ent[i].gh == h);
    unlock();
    return r;
}

/* The picture with its mip chain (box filter) as one host texture. */
static IDirect3DTexture8 *make(const Pic *p)
{
    uint32_t levels = 0, lw = (uint32_t)p->w, lh = (uint32_t)p->h, i, x, y;
    size_t total = 0, off = 0, prev = 0;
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
    memcpy(pix, p->px, (size_t)p->w * p->h * 4);
    bits[0] = pix;
    lw = (uint32_t)p->w; lh = (uint32_t)p->h;
    off = (size_t)lw * lh * 4;
    for (i = 1; i < levels; i++) {
        uint32_t pw = lw, ph = lh, k;
        const uint8_t *s = pix + prev;
        uint8_t *d = pix + off;
        lw = lw > 1 ? lw / 2 : 1; lh = lh > 1 ? lh / 2 : 1;
        for (y = 0; y < lh; y++)
            for (x = 0; x < lw; x++) {
                uint32_t x0 = x * 2 < pw ? x * 2 : pw - 1, x1 = x * 2 + 1 < pw ? x * 2 + 1 : pw - 1;
                uint32_t y0 = y * 2 < ph ? y * 2 : ph - 1, y1 = y * 2 + 1 < ph ? y * 2 + 1 : ph - 1;
                for (k = 0; k < 4; k++)
                    d[((size_t)y * lw + x) * 4 + k] = (uint8_t)((s[((size_t)y0 * pw + x0) * 4 + k] +
                                                                s[((size_t)y0 * pw + x1) * 4 + k] +
                                                                s[((size_t)y1 * pw + x0) * 4 + k] +
                                                                s[((size_t)y1 * pw + x1) * 4 + k] + 2) / 4);
            }
        bits[i] = d;
        prev = off;
        off += (size_t)lw * lh * 4;
    }
    if (FAILED(d3d8_CreateTextureFromLevels((UINT)p->w, (UINT)p->h, levels, bits, &tex))) tex = NULL;
    free(pix);
    return tex;
}

IDirect3DTexture8 *modtex_lookup(uint64_t key, uint32_t w, uint32_t h)
{
    IDirect3DTexture8 *t = NULL;
    int i;
    if (!g_any) return NULL;
    lock();
    for (i = g_nent - 1; i >= 0; i--) {            /* the latest put wins */
        const Ent *e = &g_ent[i];
        Pic *p;
        if (e->key != key || (e->gw && e->gw != w) || (e->gh && e->gh != h)) continue;
        p = &g_pic[e->pic];
        if (!p->used || p->dead) continue;
        if (!p->tex && p->px) {
            p->tex = make(p);
            if (p->tex) {
                fprintf(stderr, "[MODTEX] %ux%u texture %016llX shown as a %dx%d picture\n",
                        w, h, (unsigned long long)key, p->w, p->h);
                free(p->px);
                p->px = NULL;
            }
        }
        if (p->tex) {
            t = p->tex;
            t->lpVtbl->AddRef(t);
        }
        break;
    }
    unlock();
    return t;
}
