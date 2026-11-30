/*
 * NV2A PGRAPH → D3D11 Translator
 *
 * Translates NV2A push buffer methods into D3D8→D3D11 rendering calls.
 * Designed for Xbox static recompilation (xboxrecomp toolkit).
 *
 * Menu rendering profile (captured from xemu):
 *   - INLINE_ARRAY with 5-dword vertices (X, Y, U, V, Color)
 *   - TRIANGLE_STRIP topology
 *   - ~448 vertices per frame (~89 quads)
 *   - Textured 2D elements in 640×480 screen space
 */

#include "../kernel/xbox_perf.h"
extern int d3d8_pump_cache_on(void);
extern int d3d8_pump_alt_off(void);     /* XBOX_FIX_PUMP_ALT frame */
#include <time.h>
#include <intrin.h>
#include "nv2a_pgraph_d3d11.h"
#include "nv2a_regs.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <math.h>

/* D3D8 device — we include the full header for COM vtable access */
#include "../d3d/d3d8_xbox.h"
#include "../d3d/d3d8_gpuprof.h"
#include "nv2a_vsh_cpu.h"
#include "nv2a_psh.h"
#include "nv2a_hdtex.h"
#include "nv2a_btnicons.h"
#include "nv2a_cmtex.h"
#include "nv2a_modtex.h"
#include "../d3d/d3d8_shprewarm.h"
#include "../d3d/d3d8_pumpflags.h"
extern IDirect3DDevice8 *xbox_GetD3DDevice(void);

/* Global.txd texture lookup */
/* Game-specific texture lookup - only available when GAME_HAS_FONT_ATLAS is defined */
#ifdef GAME_HAS_FONT_ATLAS
typedef struct { char name[24]; IDirect3DTexture8 *texture; uint32_t width, height, format; } TXD_Entry;
typedef struct { TXD_Entry entries[512]; int count; } TXD_Dict;
extern TXD_Dict g_global_txd;
extern int g_textures_loaded;
extern IDirect3DTexture8 *txd_find(const TXD_Dict *dict, const char *name);
#else
static int g_textures_loaded = 0;
#endif

#include "../kernel/xbox_logstats.h"

/* Font atlas DXT5 data - game-specific, only available in burnout3 */
#ifdef GAME_HAS_FONT_ATLAS
#include "font_atlas_data.h"
#endif

/* Create a D3D8 texture from raw DXT5 data */
static IDirect3DTexture8 *create_dxt5_texture(IDirect3DDevice8 *dev,
    uint32_t width, uint32_t height, const void *dxt5_data, uint32_t data_size)
{
    IDirect3DTexture8 *tex = NULL;
    /* D3DFMT_DXT5 = 0x35545844 ('DXT5') on Xbox, mapped to DXGI_FORMAT_BC3 in our layer.
     * Our d3d8 layer uses format code 0x0F for DXT5. */
    HRESULT hr = dev->lpVtbl->CreateTexture(dev, width, height, 1,
        0 /*Usage*/, 0x0F /*DXT5*/, 0 /*D3DPOOL_DEFAULT*/, &tex);
    if (hr != 0 || !tex) {
        fprintf(stderr, "[PGRAPH-D3D11] Failed to create font atlas texture: hr=0x%08X\n", hr);
        return NULL;
    }

    /* Lock and fill with DXT5 data */
    D3DLOCKED_RECT lr = {0};
    hr = tex->lpVtbl->LockRect(tex, 0, &lr, NULL, 0);
    if (hr == 0 && lr.pBits) {
        memcpy(lr.pBits, dxt5_data, data_size);
        tex->lpVtbl->UnlockRect(tex, 0);
        fprintf(stderr, "[PGRAPH-D3D11] Created font atlas: %ux%u DXT5 (%u bytes)\n",
                width, height, data_size);
    } else {
        fprintf(stderr, "[PGRAPH-D3D11] Failed to lock font atlas: hr=0x%08X\n", hr);
    }
    return tex;
}

/* ══════════════════════════════════════════════════════════════════════
 * NV2A method constants come from nv2a_regs.h.
 *
 * This file used to keep its own copies. Six of them were simply wrong --
 * CLEAR_SURFACE was 0x01D0 rather than 0x1D94, all four clear methods were
 * off, DEPTH_TEST_ENABLE and CULL_FACE_ENABLE named other registers entirely,
 * and TEXTURE_CONTROL0 was 0x1B08 rather than 0x1B0C. Because they shadowed
 * the correct definitions the compiler warned on every one of them and the
 * warnings were ignored, so the title's clears were looked for at addresses it
 * never writes: `clears=0` every run while SET_COLOR_CLEAR_VALUE sat in the
 * histogram. Do not reintroduce local copies.
 * ══════════════════════════════════════════════════════════════════════ */





/* NV2A draw modes → D3D primitive types */
static int nv2a_draw_mode_to_d3d(uint32_t mode) {
    switch (mode) {
        case 1:  return D3DPT_POINTLIST;
        case 2:  return D3DPT_LINELIST;
        case 3:  return D3DPT_LINESTRIP;  /* LINE_LOOP → LINE_STRIP */
        case 4:  return D3DPT_LINESTRIP;
        case 5:  return D3DPT_TRIANGLELIST;
        case 6:  return D3DPT_TRIANGLESTRIP;
        case 7:  return D3DPT_TRIANGLEFAN;
        case 8:  return D3DPT_TRIANGLELIST; /* QUADS → TRI_LIST (needs conversion) */
        default: return D3DPT_TRIANGLELIST;
    }
}

/* NV2A blend factors → D3D blend */
static uint32_t nv2a_blend_to_d3d(uint32_t nv) {
    switch (nv) {
        case 0x0000: return D3DBLEND_ZERO;
        case 0x0001: return D3DBLEND_ONE;
        case 0x0300: return D3DBLEND_SRCCOLOR;
        case 0x0301: return D3DBLEND_INVSRCCOLOR;
        case 0x0302: return D3DBLEND_SRCALPHA;
        case 0x0303: return D3DBLEND_INVSRCALPHA;
        case 0x0304: return D3DBLEND_DESTALPHA;
        case 0x0305: return D3DBLEND_INVDESTALPHA;
        case 0x0306: return D3DBLEND_DESTCOLOR;
        case 0x0307: return D3DBLEND_INVDESTCOLOR;
        case 0x0308: return D3DBLEND_SRCALPHASAT;
        default:     return D3DBLEND_ONE;
    }
}

/* ══════════════════════════════════════════════════════════════════════
 * Translator State
 * ══════════════════════════════════════════════════════════════════════ */

/* Inline vertex buffer - max 16K vertices per draw */
#define MAX_INLINE_VERTS 16384
#define INLINE_VERT_DWORDS 5  /* X, Y, U, V, Color */

/* RwIm2DVertex-compatible output vertex (28 bytes) */
typedef struct {
    float x, y, z, rhw;
    uint32_t color;
    float u, v;
} OutputVertex;

static struct {
    /* Draw state */
    int in_draw;           /* Between BEGIN and END */
    uint32_t draw_mode;    /* NV2A draw mode (0=end, 6=tristrip, etc.) */
    int d3d_prim_type;     /* Translated D3D prim type */

    /* Inline vertex accumulator */
    uint32_t inline_data[MAX_INLINE_VERTS * INLINE_VERT_DWORDS];
    uint32_t inline_count; /* Number of dwords accumulated */
    uint32_t vert_stride;  /* Dwords per vertex (auto-detected) */

    /* Bound vertex streams (NV2A attribute slots 0..15), filled from
     * SET_VERTEX_DATA_ARRAY_OFFSET / _FORMAT and consumed by DRAW_ARRAYS. */
    struct { uint32_t offset; uint32_t format; } vattr[16];

    /* Per-attribute constant ("inline") values.
     *
     * When an attribute's array is disabled (size == 0) the hardware does not
     * invent a value -- it feeds the attribute's constant register, which the
     * title sets with NV097_SET_VERTEX_DATA*.  This title binds *only*
     * position as an array: the other 48 bytes of its 64-byte vertex are
     * zero, so colour and texcoords come from here and nowhere else.
     * Substituting a guessed default instead painted a white full-screen quad
     * over every frame. */
    float vattr_const[16][4];
    int   vattr_const_init;

    /* Clear state */
    uint32_t clear_color;
    uint32_t clear_rect_h;  /* (width << 16) | x */
    uint32_t clear_rect_v;  /* (height << 16) | y */

    /* Render state cache */
    int depth_test;
    int blend_enable;
    uint32_t blend_sfactor;
    uint32_t blend_dfactor;
    int cull_enable;
    int alpha_test;
    uint32_t color_mask;
    uint32_t depth_func;    /* GL compare enum, 0x200 NEVER .. 0x207 ALWAYS */
    int      depth_mask;
    uint32_t alpha_func;
    uint32_t alpha_ref;

    /* Fog: NV097_SET_FOG_* as xemu's pgraph keeps them. The fog
     * colour parameter is ABGR; fog_param are FOGPARAM0/1 (slot 2 unused). */
    int      fog_enable;
    uint32_t fog_mode, fog_gen, fog_color;
    float    fog_param[3];
    uint32_t spec_fog_cw0, spec_fog_cw1;

    /* Register combiners, as the Xbox D3D runtime writes them. */
    uint32_t comb_alpha_icw[8], comb_alpha_ocw[8];
    uint32_t comb_color_icw[8], comb_color_ocw[8];
    uint32_t comb_factor0[8], comb_factor1[8];
    uint32_t comb_control;          /* 0x1E60: stage count in bits 7:0 */
    uint32_t shader_stage_program;  /* 0x1E70: texture shader mode, 5 bits per stage */
    uint32_t dot_rgbmapping, shader_other_stage_input;
    uint32_t specular_fog_factor[2];
    uint32_t zmin_max_control;      /* 0x1D78: ZCLAMP_EN 7:4, 0 cull / 1 clamp */
    int      zmin_max_seen;
    uint32_t control0;              /* 0x0290: Z_FORMAT 12, Z_PERSPECTIVE 16 */
    int      control0_seen;
    unsigned frame_no;              /* presents seen, for XBOX_NV2A_DRAWLOG */

    /* Viewport */
    float vp_offset[4];
    float vp_scale[4];
    uint32_t surface_clip_h;
    uint32_t surface_clip_v;
    uint32_t surface_color_offset;  /* SET_SURFACE_COLOR_OFFSET (0x0210) */
    uint32_t prev_surface_offset;   /* the surface presented at the last flip */
    int      surface_offset_seen;
    int      frame_complete;        /* set when the render surface flips */
    int      flip_mode;             /* the title flips surfaces: present at flips only */
    unsigned long long last_flip_ms;
    uint32_t draws_since_present;   /* frame has content worth showing */
    /* SET_WINDOW_CLIP_*: type (0 inclusive, 1 exclusive) and the
     * eight rectangles, xmin 11:0 / xmax 27:16 (inclusive) per register. */
    uint32_t wclip_type, wclip_x[8], wclip_y[8];
    int      wclip_seen;
    /* Points: SET_POINT_PARAMS_ENABLE takes the size from the
     * program's oPts.x, otherwise SET_POINT_SIZE / 8; SET_POINT_SMOOTH_ENABLE
     * makes them sprites whose stage-3 coordinate runs 0..1 across the square. */
    int      point_params_enable, point_smooth;
    float    point_params[8];       /* SET_POINT_PARAMS 0x0A30..0x0A4C */
    uint32_t point_size;
    uint32_t line_width;            /* SET_LINE_WIDTH, 1/8 px (kept for the logs only) */
    int      specular_enable;       /* SET_SPECULAR_ENABLE: oD1 reaches the combiners */
    /* Stencil, face culling. GL enums as the push buffer sends
     * them; applied to program draws. */
    int      stencil_test;
    uint32_t stencil_func, stencil_ref, stencil_mask_read, stencil_mask_write;
    uint32_t stencil_op[3];         /* fail, zfail, zpass */
    uint32_t cull_face, front_face;
    uint32_t zstencil_clear;        /* SET_ZSTENCIL_CLEAR_VALUE: depth 31:8, stencil 7:0 (D24S8) */
    uint32_t light_control;         /* SET_LIGHT_CONTROL (bit 17: specular alpha) */

    /* Texture state per stage (4 stages) */
    struct {
        uint32_t offset;     /* NV2A VRAM offset (method 0x1B00) */
        uint32_t format;     /* Format register (method 0x1B04) */
        uint32_t control0;   /* Control0 register (method 0x1B0C) */
        uint32_t filter;     /* FILTER (0x1B14): min 23:16, mag 27:24 */
        uint32_t address;    /* ADDRESS (0x1B08): U 3:0, V 11:8 -- 1 wrap, 2 mirror,
                                3 clamp, 4 border (D3D's values), 5 GL clamp */
        uint32_t control1;   /* Control1 register (0x1B10) -- IMAGE_PITCH in 31:16 */
        uint32_t image_rect; /* IMAGE_RECT (0x1B1C) -- linear w/h */
        int enabled;         /* Decoded from control0 bit 30 */
        IDirect3DTexture8 *d3d;   /* Uploaded texture, if any */
        int light;                /* fork: a light texture (d3d8_lights.h) */
        uint64_t lkey;            /* fork: its key (nv2a_hdtex.h), 0 = not computed */
        uint32_t d3d_offset;      /* The (offset, format) this was built from, */
        uint32_t d3d_format;      /* so a rebind with the same pair is free */
        uint32_t bump[6];         /* SET_BUMP_ENV_MAT 00 01 10 11, SCALE, OFFSET (0x1B28..0x1B3C, floats) */
    } tex[4];

    /* Cached texture pointers */
    void *menu_texture;           /* IDirect3DTexture8* from Global.txd */
    IDirect3DTexture8 *font_atlas; /* Created from captured DXT5 data */
    int texture_lookup_done;

    /* Stats */
    PgraphD3D11Stats stats;

    /* Chyron scroll */
    float chyron_scroll_offset;  /* Pixels to shift X for chyron text */

    /* Transform state. Everything the vertex-program path needs:
     * program memory and constant memory with their load cursors, the start
     * slot, the execution mode, and the depth range the program's z is scaled
     * into. All of it used to fall into the catch-all ignore list. */
    uint32_t xf_mode;                   /* SET_TRANSFORM_EXECUTION_MODE: 0 fixed, 2 program */
    uint32_t prog[VSHCPU_SLOTS][4];
    uint32_t prog_load, prog_start;
    float    vconst[VSHCPU_CONSTANTS][4];
    uint32_t const_load;
    uint32_t vgen;                      /* +1 when a constant changes value (stable decals) */
    /* Constants changed since the GPU path last took them -- set by
     * vc_set, and all at once where constant memory may change past it (an
     * init, a program that stores to constants: vsh_active) */
    uint32_t vdirty[(VSHCPU_CONSTANTS + 31) / 32];
    int      prog_dirty;
    int      prog_len;                  /* decoded length, -1 = no FINAL */
    uint16_t prog_inputs;               /* bit n: the program reads v[n] */
    uint8_t  prog_writes_c;             /* the program writes constant registers */
    uint64_t prog_hash;                 /* of prog_dec[0..prog_len), for the GPU path */
    vshcpu_insn prog_dec[VSHCPU_SLOTS];
    float    clip_min, clip_max;

    /* Vertex indices of the current BEGIN/END, from ARRAY_ELEMENT16/32 and,
     * in program mode, DRAW_ARRAYS -- a long strip arrives as several
     * DRAW_ARRAYS of at most 256 vertices that must be assembled as one. */
    uint32_t *idx;
    uint32_t  idx_count, idx_cap;
    uint32_t  idx_lo, idx_hi;           /* smallest / largest index in idx[0..idx_count) */

    /* Init flag */
    int initialized;
} g_pg;

/* (XBOX_PERF_DETAIL, with XBOX_PERF: a test on every method word, so
 * not under XBOX_PERF alone): consecutive program draws that a merge could
 * join -- no method other than indices, stream offsets and begin / end
 * between them (g_mg_brk, set in pgraph_d3d11_method), both on the GPU;
 * "plain" = also no split, mark or second pass of the fork (see
 * draw_program). Counted only, nothing is merged. */
static int g_mg_brk = 1, g_mg_prev_gpu, g_mg_prev_plain, g_mg_cur_plain;

/* ══════════════════════════════════════════════════════════════════════
 * Float/uint32 conversion
 * ══════════════════════════════════════════════════════════════════════ */
/* XBOX_FIX_PUMP_ARGB, default 1; 0 = the divisions as before: the
 * pixel shader's colour constants -- 18 combiner factors and the fog colour,
 * 88 bytes per GPU draw, each k / 255.0f -- read from a table filled once
 * with that same division (an unsigned byte converted to float exactly, then
 * one IEEE single division): the same floats, bit for bit. A product by
 * 1.0f / 255.0f would not be (126 of the 256 bytes round differently). Off
 * on the frames XBOX_FIX_PUMP_ALT turns the pump optimizations off. */
static float g_u8f[256];

static int u8f_on(void)
{
    static int init;
    if (!init) {
        uint32_t k;
        for (k = 0; k < 256; k++) g_u8f[k] = k / 255.0f;
        init = 1;
    }
    return (d3d8_pump_flags() & PF_ARGB) != 0;   /* XBOX_FIX_PUMP_ARGB (d3d8_pumpflags.h) */
}

static float u2f(uint32_t u) {
    union { float f; uint32_t i; } x;
    x.i = u;
    return x.f;
}

/* A transform constant written; the generation moves only when its bits
 * change, so two draws with the same generation share their transform. */
static void vc_set(float *dst, uint32_t param)
{
    uint32_t old;
    memcpy(&old, dst, 4);
    if (old != param) {
        uint32_t c = (uint32_t)(dst - &g_pg.vconst[0][0]) >> 2;   /* which constant */
        memcpy(dst, &param, 4);
        g_pg.vgen++;
        g_pg.vdirty[c >> 5] |= 1u << (c & 31u);
    }
}

/* ══════════════════════════════════════════════════════════════════════
 * Initialization
 * ══════════════════════════════════════════════════════════════════════ */

void pgraph_d3d11_init(void)
{
    memset(&g_pg, 0, sizeof(g_pg));
    g_pg.vert_stride = INLINE_VERT_DWORDS;  /* Default: 5 dwords per vertex */
    g_pg.clear_color = 0xFF000000;
    g_pg.color_mask = 0x01010101;
    g_pg.stencil_func = 0x207;          /* ALWAYS */
    g_pg.stencil_mask_read = g_pg.stencil_mask_write = 0xFF;
    g_pg.stencil_op[0] = g_pg.stencil_op[1] = g_pg.stencil_op[2] = 0x1E00;   /* KEEP */
    g_pg.cull_face = 0x405;             /* BACK */
    g_pg.front_face = 0x901;            /* CCW */
    g_pg.zstencil_clear = 0xFFFFFF00u;
    g_pg.clear_rect_h = g_pg.clear_rect_v = 0x0FFF0000u;   /* whole surface until set */
    g_pg.idx_lo = 0xFFFFFFFFu;          /* empty index list */
    g_pg.idx_hi = 0;
    /* The constants were just cleared behind the GPU path's copy (a
     * second init): every one counts as changed until the next GPU draw. */
    memset(g_pg.vdirty, 0xFF, sizeof g_pg.vdirty);
    g_pg.initialized = 1;

    fprintf(stderr, "[PGRAPH-D3D11] Translator initialized\n");
}

void pgraph_d3d11_shutdown(void)
{
    g_pg.initialized = 0;
    fprintf(stderr, "[PGRAPH-D3D11] Translator shut down (draws=%u, verts=%u)\n",
            g_pg.stats.draw_calls, g_pg.stats.vertices_submitted);
}

/* ══════════════════════════════════════════════════════════════════════
 * Draw Submission
 * ══════════════════════════════════════════════════════════════════════ */

/* ══════════════════════════════════════════════════════════════════════
 * Vertex-array draw path (NV097_DRAW_ARRAYS)
 *
 * The translator originally implemented exactly one draw path: SET_BEGIN_END
 * bracketing NV097_INLINE_ARRAY vertices pushed inline, which is the profile
 * captured from the xemu menu trace. The title does not use it. It binds
 * vertex buffers and draws with NV097_DRAW_ARRAYS, so submit_draw() always
 * found inline_count == 0 and returned without drawing. That, and not any
 * fault, is why the draw counter stayed at zero while half a million push
 * buffer dwords went past.
 *
 * Registers involved, per xemu's nv2a_regs.h:
 *   0x1720 + i*4   SET_VERTEX_DATA_ARRAY_OFFSET[i]   RAM address of stream i
 *   0x1760 + i*4   SET_VERTEX_DATA_ARRAY_FORMAT[i]   type:4 size:4 stride:24
 *   0x1810         DRAW_ARRAYS                       start:24 count-1:8
 *
 * Attribute slots follow the NV2A fixed assignment: 0 position, 3 diffuse,
 * 9 texcoord0.
 *
 * Positions are passed through untransformed with rhw defaulted to 1.
 * Geometry the title runs through a vertex program is still in object space
 * and will land in the wrong place until the transform is applied -- that is
 * the next piece. What this unblocks is submission: vertices reaching the
 * device at all.
 * ══════════════════════════════════════════════════════════════════════ */

/* All of these already exist in nv2a_regs.h; these are just short local
 * spellings, so the register file stays the single source of truth. */
#define NV2A_VA_OFFSET_BASE   NV097_SET_VERTEX_DATA_ARRAY_OFFSET
#define NV2A_VA_FORMAT_BASE   NV097_SET_VERTEX_DATA_ARRAY_FORMAT
#define NV2A_VA_SLOTS         16

#define NV2A_ATTR_POSITION    0
#define NV2A_ATTR_DIFFUSE     3
#define NV2A_ATTR_TEXCOORD0   9

#define NV2A_VA_TYPE_UB_D3D   NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D
#define NV2A_VA_TYPE_S1       NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S1
#define NV2A_VA_TYPE_F        NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F
#define NV2A_VA_TYPE_UB_OGL   NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL
#define NV2A_VA_TYPE_S32K     NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K

/* Guest RAM window, handed over by the live push buffer consumer. The
 * translator cannot reach into the kernel library for it: xbox_kernel already
 * links xbox_nv2a, so a dependency the other way would be circular. */
static uint8_t *g_pg_mem_base = NULL;
static uint32_t g_pg_mem_size = 0;

void pgraph_d3d11_set_mem_base(void *base, uint32_t size)
{
    g_pg_mem_base = (uint8_t *)base;
    g_pg_mem_size = size;
}

/* XBOX_NV2A_DRAWLOG frame window; also armed live by the diag `drawlog`
 * command (nv2a_drawlog_arm), for screens reached by hand. */
static volatile int g_drawlog_lo = -2, g_drawlog_n = 1;

/* Diag `skipprog <hash>`: drop every draw whose vertex program has that
 * listing hash (the value XBOX_NV2A_DRAWLOG prints as "program %08X") --
 * "what is this program drawing over" without a rebuild. 0 clears it. */
static volatile uint32_t g_skip_prog;
void nv2a_skipprog_set(uint32_t h) { g_skip_prog = h; }

/* In draw-log frames with XBOX_NV2A_PEEK=x,y (0..1 of the frame): read the
 * scene target's pixel back after each draw, clear and flip, to find the
 * step that changes it (the black race intro). */
unsigned d3d8_DebugPeekScene(float fx, float fy);
static void peek_after(const char *what)
{
    static int on = -1;
    static float px, py;
    int f;
    if (on < 0) { const char *e = getenv("XBOX_NV2A_PEEK"); on = e && sscanf(e, "%f,%f", &px, &py) == 2; }
    f = (int)d3d8_PresentSeq();
    if (!on || g_drawlog_lo < 0 || f < g_drawlog_lo || f >= g_drawlog_lo + g_drawlog_n) return;
    fprintf(stderr, "[PEEK] f%d after %s: %08X\n", f, what, d3d8_DebugPeekScene(px, py));
}

void nv2a_drawlog_arm(int frames)
{
    g_drawlog_n = frames > 0 ? frames : 1;
    g_drawlog_lo = (int)d3d8_PresentSeq() + 2;
    fprintf(stderr, "[DRAWLOG] armed frames %d..%d\n", g_drawlog_lo, g_drawlog_lo + g_drawlog_n - 1);
}

/* Resolve an NV2A RAM offset to a host pointer. The Xbox GPU addresses main
 * memory 1:1 and the top nibble carries the memory-space tag, so mask it off.
 * Returns NULL when the span would leave guest RAM -- a stale or uninitialised
 * stream offset must not fault the process. */
/* Draw substitution window (pgraph_d3d11_set_draw_subst): while a substituted
 * draw runs, offsets in [PG_SUBST_TAG, PG_SUBST_TAG + size) -- past any guest
 * RAM, where va_ptr would fail anyway -- are served from a host buffer. */
#define PG_SUBST_TAG 0x0FF00000u
static const uint8_t *g_subst_host;
static uint32_t g_subst_size;
static pgraph_draw_subst_fn g_subst_fn;
/* Flat-colour pass of a substituted draw's overlay: the pixel shader returns
 * g_flat_rgba (debug views only). */
static int g_flat_on;
static float g_flat_rgba[4];
/* Blend pass of a substituted draw's overlay: alpha from oT0.z. */
static int g_alpha_t0z;

void pgraph_d3d11_set_draw_subst(pgraph_draw_subst_fn fn) { g_subst_fn = fn; }
/* Fork: draw observer (lightmap_map.c), sees every program draw first, changes nothing. */
static pgraph_draw_observe_fn g_observe_fn;
void pgraph_d3d11_set_draw_observe(pgraph_draw_observe_fn fn) { g_observe_fn = fn; }

void pgraph_d3d11_tex_state(int stage, uint32_t *format, uint32_t *filter, uint32_t *address, uint32_t *control0, int *enabled)
{
    if (stage < 0 || stage > 3) { *format = *filter = *address = *control0 = 0; *enabled = 0; return; }
    *format = g_pg.tex[stage].format; *filter = g_pg.tex[stage].filter; *address = g_pg.tex[stage].address;
    *control0 = g_pg.tex[stage].control0; *enabled = g_pg.tex[stage].enabled;
}
uint32_t pgraph_d3d11_tex_address(int stage) { return stage >= 0 && stage < 4 ? g_pg.tex[stage].address : 0u; }
void pgraph_d3d11_tex_binding(int stage, uint32_t *offset, uint32_t *format)
{
    *offset = stage >= 0 && stage < 4 ? g_pg.tex[stage].offset : 0;
    *format = stage >= 0 && stage < 4 ? g_pg.tex[stage].format : 0;
}

static const uint8_t *va_ptr(uint32_t offset, uint32_t need)
{
    uint32_t off = offset & 0x0FFFFFFFu;
    if (g_subst_host && off - PG_SUBST_TAG < g_subst_size)
        return need <= g_subst_size - (off - PG_SUBST_TAG) ? g_subst_host + (off - PG_SUBST_TAG) : NULL;
    if (!g_pg_mem_base || !g_pg_mem_size || need == 0)
        return NULL;
    if (off >= g_pg_mem_size || need > g_pg_mem_size - off)
        return NULL;
    return g_pg_mem_base + off;
}

/* One component of one attribute for vertex `idx`. Falls back to `dflt` when
 * the attribute is unbound, out of range, or of a type not decoded yet. */
/* The documented default for a generic vertex attribute is (0,0,0,1), which
 * for diffuse is opaque black -- the colour the title's full-screen backdrop
 * quad is actually meant to be. */
static void va_const_init(void)
{
    int i;
    if (g_pg.vattr_const_init) return;
    g_pg.vattr_const_init = 1;
    for (i = 0; i < 16; i++) {
        g_pg.vattr_const[i][0] = 0.0f;
        g_pg.vattr_const[i][1] = 0.0f;
        g_pg.vattr_const[i][2] = 0.0f;
        g_pg.vattr_const[i][3] = 1.0f;
    }
}

static float va_read(int attr, uint32_t idx, uint32_t comp, float dflt)
{
    uint32_t fmt    = g_pg.vattr[attr].format;
    uint32_t type   = fmt & 0x0Fu;
    uint32_t size   = (fmt >> 4) & 0x0Fu;
    uint32_t stride = (fmt >> 8) & 0xFFFFFFu; /* STRIDE is bits 8..31 (cxbx
                                             * NV097_SET_VERTEX_DATA_ARRAY_FORMAT_STRIDE
                                             * is 0xFFFFFF00), not 8 bits -- an 8-bit
                                             * mask silently truncates any vertex wider
                                             * than 255 bytes to a bogus stride. */
    const uint8_t *p;

    va_const_init();
    if (size == 0 || stride == 0 || comp >= size)
        return (comp < 4) ? g_pg.vattr_const[attr][comp] : dflt;

    p = va_ptr(g_pg.vattr[attr].offset + idx * stride, stride);
    if (!p)
        return dflt;

    switch (type) {
    case NV2A_VA_TYPE_F: {
        uint32_t bits;
        memcpy(&bits, p + comp * 4, 4);
        return u2f(bits);
    }
    case NV2A_VA_TYPE_UB_D3D:
    case NV2A_VA_TYPE_UB_OGL:
        return (float)p[comp] / 255.0f;
    case NV2A_VA_TYPE_S1: {
        int16_t v;
        memcpy(&v, p + comp * 2, 2);
        return (float)v / 32767.0f;
    }
    case NV2A_VA_TYPE_S32K: {
        int16_t v;
        memcpy(&v, p + comp * 2, 2);
        return (float)v;
    }
    default:
        return dflt;
    }
}

/* Which array slot actually carries diffuse / texcoord0 for this draw?
 *
 * The NV2A's fixed-function slots are fixed -- 0 position, 3 diffuse, 9
 * texcoord0 -- and the translator read those constants directly. This title
 * does not always use them: its 2D geometry binds
 *
 *     attr0  float x4   position
 *     attr1  ub_d3d x4  diffuse
 *     attr2  float x2   texcoord0
 *
 * which is a vertex *declaration*, where the register numbers come from the
 * declaration rather than the fixed-function assignment. Reading slot 3 and
 * slot 9 there finds nothing bound, so every glyph came out with the constant
 * colour (opaque black) and texcoords of 0,0 -- black quads with a single
 * texel, on a black background.
 *
 * Falls back to the canonical slot whenever it is bound, so fixed-function
 * draws are unaffected; otherwise identifies the attribute by its type and
 * width, which are unambiguous for these two (a 4-component unsigned-byte
 * attribute is a colour; a 2-component float attribute is a texture
 * coordinate). */
static int va_slot_diffuse(void)
{
    int i;
    if (((g_pg.vattr[NV2A_ATTR_DIFFUSE].format >> 4) & 0xFu) != 0)
        return NV2A_ATTR_DIFFUSE;
    for (i = 1; i < 16; i++) {
        uint32_t fmt = g_pg.vattr[i].format;
        uint32_t type = fmt & 0x0Fu, size = (fmt >> 4) & 0x0Fu;
        if (size == 4 && (type == NV2A_VA_TYPE_UB_D3D || type == NV2A_VA_TYPE_UB_OGL))
            return i;
    }
    return NV2A_ATTR_DIFFUSE;
}

static int va_slot_texcoord0(void)
{
    int i;
    if (((g_pg.vattr[NV2A_ATTR_TEXCOORD0].format >> 4) & 0xFu) != 0)
        return NV2A_ATTR_TEXCOORD0;
    for (i = 1; i < 16; i++) {
        uint32_t fmt = g_pg.vattr[i].format;
        uint32_t type = fmt & 0x0Fu, size = (fmt >> 4) & 0x0Fu;
        if (size == 2 && type == NV2A_VA_TYPE_F)
            return i;
    }
    return NV2A_ATTR_TEXCOORD0;
}

/* Diffuse colour as a packed D3DCOLOR (ARGB). */
static uint32_t g_ignored_hist[0x2000 >> 2];

/* Diag `ignored`: the dropped-method histogram since the last call, then
 * reset -- "what does this scene send that we ignore". */
void nv2a_ignored_dump(void)
{
    unsigned i, n = 0;
    fprintf(stderr, "[NV2A] dropped methods since last dump:\n");
    for (;;) {
        unsigned best = 0, bi = 0;
        for (i = 0; i < (0x2000 >> 2); i++)
            if (g_ignored_hist[i] > best) { best = g_ignored_hist[i]; bi = i; }
        if (!best || n++ >= 40) break;
        fprintf(stderr, "    0x%04X  x%u\n", bi << 2, best);
        g_ignored_hist[bi] = 0;
    }
    memset(g_ignored_hist, 0, sizeof g_ignored_hist);
    fflush(stderr);
}

void pgraph_d3d11_report_ignored(void)
{
    unsigned i, n = 0;
    const char *e = getenv("XBOX_NV2A_IGNLOG");
    if (!(e && e[0] == '1')) return;
    fprintf(stderr, "[NV2A] dropped methods by frequency:" "\n");
    for (;;) {
        unsigned best = 0, bi = 0;
        for (i = 0; i < (0x2000 >> 2); i++)
            if (g_ignored_hist[i] > best) { best = g_ignored_hist[i]; bi = i; }
        if (!best || n++ >= 30) break;
        fprintf(stderr, "    0x%04X  x%u\n", bi << 2, best);
        g_ignored_hist[bi] = 0;
    }
    fflush(stderr);
}

/* NV097_NO_OPERATION accounting (fork).
 *
 * NOP used to sit in the silently-ignored list. It is counted now, with a
 * histogram of its parameters, because the pass tags of port/src/pass_tags.h
 * will travel as NOP parameters: before emitting anything we need to
 * know what the title itself sends there, and afterwards the count of
 * parameters carrying the tag magic is the proof the markers arrive.
 * Only touched by the method dispatcher, i.e. the pump thread. Printed with
 * the periodic [LIVE-PB] stats (the process is usually killed, so an atexit
 * report alone would never be seen). */
#define NV2A_PASS_TAG_MAGIC 0x5358u     /* PASS_TAG_MAGIC, port/src/pass_tags.h */
#define NOP_HIST_SLOTS 64
static struct {
    unsigned long long total, other, tags, tag_type[4];
    unsigned n;
    struct { uint32_t param; unsigned long long hits; } slot[NOP_HIST_SLOTS];
} g_nop;


/* Race HUD proportions (see nv2a_pgraph_d3d11.h). The title's
 * hooks (port/src/hud_anchor.c) write two HUD tags (anchor x, anchor y)
 * before the records of each element of its race HUD, right after the pass
 * tag of their group; every HUD-phase draw up to the next tag or pass tag is
 * scaled by kx, ky around that anchor (hud_element). Pump thread only. */
static struct {
    float kx, ky;                       /* 0 = off */
    int   on;                           /* the last x tag scales */
    float ax, ay;                       /* the anchor, title pixels of a 640x480 screen */
    unsigned long long tags, draws;
} g_hud;

void pgraph_d3d11_set_hud_scale(float kx, float ky)
{
    int on = kx > 0.0f && ky > 0.0f && (kx < 1.0f || ky < 1.0f);
    g_hud.kx = on ? kx : 0.0f;
    g_hud.ky = on ? ky : 0.0f;
}

/* The 16:9 frame (fork, port/src/hud_anchor.h). Box tags: a record
 * framed in the centred 16:9 (x scaled by k about the centre) or drawn as
 * is; frame tags: the frame is wide (menus framed), shown whole at 16:9 (the
 * menus' frame), or a wide one shown whole in a 16:9 frame (k169).
 * A frame tag applies to the image the frame's overlay goes into, which
 * holds the 3D of the frame before : the mode of the image is the
 * one of the previous frame tag. Pump thread only. */
static struct {
    float k;                            /* (16/9) / shape, 0 = off */
    float k2d;                          /* (4/3) / shape for framed records, 0 = k */
    float kboxed;                       /* (4/3) / the frame's shape: 0.75 (16:9 frame), 1 (4:3 frame); 0 = 0.75 */
    float k169;                         /* (16/9) / shape for frame tag 4, 0 = none */
    int   on;                           /* the last box tag frames */
    int   img_wide;                     /* the image being drawn is wide */
    int   next_wide;                    /* the last frame tag */
    int   img_169, next_169;            /* the same: wide, shown in a 16:9 frame (tag 4) */
    int   tagged;                       /* a frame tag since the last image */
    unsigned long long boxed_images, wide_images, wide169_images;
} g_box;

void pgraph_d3d11_set_box(float k)
{
    g_box.k = k > 0.0f && k < 1.0f ? k : 0.0f;
    d3d8_SetPresentBox(g_box.k > 0.0f);             /* the boot and the videos: framed */
}

void pgraph_d3d11_set_box_race2d(float k2d)
{
    g_box.k2d = k2d > 0.0f && k2d < 1.0f ? k2d : 0.0f;
}

void pgraph_d3d11_set_box_frame(float kboxed)
{
    g_box.kboxed = kboxed > 0.0f ? kboxed : 0.75f;
}

void pgraph_d3d11_set_box169(float k169)
{
    g_box.k169 = k169 > 0.0f && k169 < 1.0f ? k169 : 0.0f;
}

/* Panels edge to edge (nv2a_pgraph_d3d11.h, PGRAPH_PANEL_TAG_MAGIC). Pump
 * thread only. */
static struct {
    int   on;                           /* the last tag was a panel's */
    int   wide_only, scale_only;
    float l, r;                         /* the panel's edges, title pixels */
    unsigned long long moved;           /* vertices moved to an edge */
} g_panel;

static void panel_tag_seen(uint32_t p)
{
    if ((p >> 16) == PGRAPH_PANEL_TAG_MAGIC_R) {
        g_panel.r = (float)(p & 0x3FFFu) / 16.0f;
        return;
    }
    g_hud.on = 0;
    g_box.on = 0;
    g_panel.on = 1;
    g_panel.wide_only = (p & 0x8000u) != 0;
    g_panel.scale_only = (p & 0x4000u) != 0;
    g_panel.l = (float)(p & 0x3FFFu) / 16.0f;
    g_panel.r = 1e9f;                   /* until its second tag */
}

static void box_tag_seen(uint32_t p)
{
    switch (p & 7u) {
    case 0: case 1:
        g_box.on = (int)(p & 1u);
        g_hud.on = 0;
        break;
    default:
        g_box.img_wide = g_box.next_wide;
        g_box.img_169 = g_box.next_169;
        g_box.next_169 = (p & 7u) == 4u && g_box.k169 > 0.0f;
        g_box.next_wide = (p & 7u) == 3u || g_box.next_169;
        g_box.tagged = 1;
        break;
    }
}

/* Just before an image is presented: framed unless it is a wide one, in a
 * 16:9 frame for a wide one of tag 4. */
static void box_image_done(void)
{
    int boxed, w169;
    if (!(g_box.k > 0.0f)) return;
    boxed = !(g_box.tagged && g_box.img_wide);
    w169 = !boxed && g_box.img_169;
    g_box.tagged = 0;
    if (boxed) g_box.boxed_images++; else if (w169) g_box.wide169_images++; else g_box.wide_images++;
    d3d8_SetPresentBox(boxed ? D3D8_PRESENT_BOX_FRAME : w169 ? D3D8_PRESENT_BOX_169 : D3D8_PRESENT_BOX_OFF);
}

static void hud_tag_seen(uint32_t p)
{
    g_hud.tags++;
    if ((p >> 16) == PGRAPH_PANEL_TAG_MAGIC || (p >> 16) == PGRAPH_PANEL_TAG_MAGIC_R) {
        panel_tag_seen(p);
        return;
    }
    g_panel.on = 0;
    if ((p >> 16) == PGRAPH_BOX_TAG_MAGIC) {
        box_tag_seen(p);
        return;
    }
    g_box.on = 0;
    if ((p >> 16) == PGRAPH_HUD_TAG_MAGIC) {
        g_hud.on = (p & 0x8000u) != 0;
        g_hud.ax = (float)(p & 0x7FFFu) / 16.0f;
        g_hud.ay = 240.0f;
    } else {
        g_hud.ay = (float)(p & 0x7FFFu) / 16.0f;
    }
}

/* 2D tags never reach the 3D (XBOX_FIX_HUD_3D, default 1; 0 = as before).
 * A HUD, box or panel tag holds until the next tag, and the title draws the
 * 2D of an image (groups >= 7) right before its flip, then the 3D of the
 * next image: the first draws of that 3D (the main view's own draws ahead
 * of its first record, the course's terrain among them, so before any
 * GROUP marker) came while the last 2D element's tag still held, and were
 * scaled with it (proportional race HUD, panels, the 16:9 frame). So the 2D
 * tags are dropped at each image boundary (hud_image_done), and a draw
 * whose first vertex has a perspective w is never taken for a 2D element
 * (draw_is_perspective). Pump thread only. */
static int fix_hud3d(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("XBOX_FIX_HUD_3D"); v = !(e && e[0] == '0'); }
    return v;
}

/* Just before an image is presented: its 2D tags end with it. */
static void hud_image_done(void)
{
    if (!fix_hud3d()) return;
    g_hud.on = 0;
    g_box.on = 0;
    g_panel.on = 0;
}

/* Pass phases (fork).
 *
 * With XBOX_PASS_TAGS=emit the title's own hooks (port/src/pass_tags.c) write
 * NOP markers into the push buffer: FRAME_BEGIN / FRAME_END around
 * SceneRenderer_RenderFrame, and GROUP (view, pass group, ortho) at the start
 * of each run of records. Each marker carries an absolute state, so a lost
 * one costs nothing beyond its own interval. Here they set the current phase,
 * and every draw is counted in the phase it was issued in.
 *
 * Reason by flip, not by RenderFrame: the image presented at a flip is
 *   - the 3D of the PREVIOUS RenderFrame (groups 0-6, ended by FRAME_END),
 *   - then, after the next FRAME_BEGIN, its groups >= 7: a few perspective
 *     ones (clouds, lens flare -- "persp>=7") and the HUD / UI in an
 *     orthographic view ("hud"),
 *   - then the flip, which presents. The Clear and the next 3D go to the
 *     other surface.
 * So "end of the 3D" (where a 3D-only post-process belongs) is the
 * FRAME_END marker, and the HUD of the same image comes after it.
 *
 * Phases: untagged (no marker yet), begin (FRAME_BEGIN, before any group),
 * 3d (group < 7), persp>=7, hud (group >= 7 in an ortho view), end (after
 * FRAME_END -- 0 draws expected; draws here come from frames the second
 * render thread draws without markers).
 * XBOX_PASS_TAGS_TRLOG=1 prints the draws of each phase for every presented
 * image ("[PHASE] img ..."). The order checks count markers out of place
 * (ooo), FRAME_BEGIN without the previous FRAME_END (lost_end) and jumps in
 * the frame number (gaps: frames of the other thread, or lost markers).
 * Pump thread only, like the rest of the translator. */
static const char *const k_phase_name[PGRAPH_PHASE_COUNT] = {
    "untagged", "begin", "3d", "persp>=7", "hud", "end"
};
static struct {
    int      phase;
    uint32_t draw_mark;                     /* stats.draw_calls at the last change */
    uint32_t draws[PGRAPH_PHASE_COUNT];     /* this presented image */
    int      in_frame, have_begin, have_seq, trlog, trlog_read;
    int      group;                         /* of the last GROUP marker, -1 none (speed effect) */
    uint32_t last_begin, last_seq;
    unsigned long long tags, images, ooo, lost_end, gaps;
    unsigned long long total[PGRAPH_PHASE_COUNT];
    pgraph_pass_phase_fn cb;
} g_ph;

void pgraph_d3d11_set_pass_phase_callback(pgraph_pass_phase_fn fn) { g_ph.cb = fn; }
int  pgraph_d3d11_pass_phase(void) { return g_ph.phase; }

static pgraph_image_end_fn g_image_end_cb;     /* fork: hook of an optional module (nv2a_pgraph_d3d11.h) */
void pgraph_d3d11_set_image_end_callback(pgraph_image_end_fn fn) { g_image_end_cb = fn; }

static void phase_set(int ph, uint32_t tag)
{
    {   /* XBOX_CULLSTAT group (cheap; read only in sampled frames) */
        extern void cullstat_set_group(int ph, uint32_t tag);
        cullstat_set_group(ph, tag);
    }
    uint32_t now = g_pg.stats.draw_calls;
    g_ph.draws[g_ph.phase] += now - g_ph.draw_mark;
    g_ph.draw_mark = now;
    if (g_gpuprof_on)                   /* group of the GROUP markers */
        gpuprof_set_phase(ph, ((tag >> 14) & 3u) == 2u ? (int)((tag >> 5) & 31u) : -1);
    if (ph != g_ph.phase) {
        int old = g_ph.phase;
        g_ph.phase = ph;
        if (g_ph.cb) g_ph.cb(old, ph, tag);
    }
}

/* Fork: distance veil, below draw_program's helpers. */
static void vl_frame_begin(void);
static void vl_point(int view, int end);
static int g_vl_on = -1, g_vl_cur_view = -1, g_vl_cur_grp = -1;

static void pass_tag_seen(uint32_t p)
{
    uint32_t f = p & 0x1FFFu;
    g_ph.tags++;
    g_hud.on = 0;                       /* a HUD tag holds until the next pass tag */
    g_box.on = 0;                       /* and a box tag */
    g_panel.on = 0;                     /* and a panel tag */
    switch ((p >> 14) & 3u) {
    case 0:                                         /* FRAME_BEGIN */
        if (g_ph.in_frame) g_ph.lost_end++;
        if (g_ph.have_begin && f != ((g_ph.last_begin + 1u) & 0x1FFFu)) g_ph.gaps++;
        g_ph.last_begin = f;
        g_ph.have_begin = 1;
        g_ph.in_frame = 1;
        g_ph.have_seq = 0;
        g_ph.group = -1;
        if (g_vl_on < 0) g_vl_on = d3d8_VeilWanted();
        if (g_vl_on) vl_frame_begin();         /* fork: distance veil */
        phase_set(PGRAPH_PHASE_BEGIN, p);
        break;
    case 1:                                         /* FRAME_END */
        if (!g_ph.in_frame || f != g_ph.last_begin) g_ph.ooo++;
        g_ph.in_frame = 0;
        g_ph.group = -1;
        if (g_vl_on > 0) vl_point(-1, 1);       /* fork: distance veil, if group 6 did not */
        phase_set(PGRAPH_PHASE_END, p);
        break;
    case 2: {                                       /* GROUP */
        uint32_t seq = p & 31u, grp = (p >> 5) & 31u, ortho = (p >> 13) & 1u;
        if (!g_ph.in_frame) g_ph.ooo++;
        else if (g_ph.have_seq) {
            uint32_t d = (seq - g_ph.last_seq) & 31u;
            if (d == 0 || d > 16u) g_ph.ooo++;     /* rank within the frame went back */
        }
        g_ph.last_seq = seq;
        g_ph.have_seq = 1;
        g_ph.group = (int)grp;
        if (g_vl_on > 0) {                      /* fork: distance veil */
            g_vl_cur_view = (int)((p >> 10) & 7u);
            g_vl_cur_grp = ortho ? -1 : (int)grp;
            if (g_ph.in_frame && grp == 6u && !ortho) vl_point(g_vl_cur_view, 0);
        }
        phase_set(grp < 7u ? PGRAPH_PHASE_3D
                  : ortho ? PGRAPH_PHASE_HUD : PGRAPH_PHASE_AFTER3D_PERSP, p);
        break;
    }
    default:                                        /* ORTHO: not emitted */
        break;
    }
}

/* The image's lights (fork; d3d8_lights.h), the source of the selective
 * bloom: is the draw about to be issued one of the title's lights?
 *   2, a halo the bloom replaces: additive blending (dfactor ONE, sfactor ONE
 *     or SRC_ALPHA) in the perspective groups >= 7 with the halo atlas
 *     (lighttex_is_halo: the lamps', the gates' and the flares' glow sprites);
 *   3, a light texture that stays and glows: whatever its blending, in the
 *     3D or the perspective groups, a stage-0 light texture (lighttex_is_light
 *     below; only its lit texels emit, d3d8_lights.h);
 *   1, a light that stays and glows: additive blending, some colour written, in a pass group of
 *     XBOX_LIGHT_GROUPS (bit g = 3D group g, bit 7 = the perspective groups
 *     >= 7; default 0x40: the effects group 6 -- sparks, the Uber glow, the
 *     pick-ups' glow; never the snow's spray and the board's trail, which
 *     are additive too, in group 2).
 * The group comes from the markers: none, no light. No luminance test
 * anywhere. */
static int lighttex_is_halo(uint64_t key);
/* XBOX_LIGHTS_LOG=1 (probe): every 300th presented image, one line per
 * blended draw of the 3D or perspective groups whose dfactor is ONE, and per
 * draw of a light texture: group, blending, stage-0 key, depth test / write,
 * outcome. */
static void light_probe(int bit, int add, uint64_t key, int r)
{
    static int log = -1;
    static unsigned img, n;
    if (log < 0) { const char *e = getenv("XBOX_LIGHTS_LOG"); log = e && e[0] == '1'; }
    if (!log || (!add && !r) || d3d8_PresentSeq() % 300u != 0u) return;
    if (img != d3d8_PresentSeq()) { img = d3d8_PresentSeq(); n = 0; }
    if (n++ >= 300) return;
    fprintf(stderr, "[LIGHTS-PROBE] img %u g%d blend %X/%X tex %016llx z %d/%d -> %d\n",
            d3d8_PresentSeq(), bit, g_pg.blend_sfactor, g_pg.blend_dfactor,
            (unsigned long long)key, g_pg.depth_test, g_pg.depth_mask, r);
}

static int light_draw(void)
{
    static int on = -1;
    static uint32_t groups;
    int bit;
    if (on < 0) {
        const char *e = getenv("XBOX_LIGHT_GROUPS");
        groups = e && *e ? (uint32_t)strtoul(e, NULL, 16) : 0x40u;
        on = d3d8_lights_wanted();
    }
    if (!on || !d3d8_lights_active() || !(g_pg.color_mask & 0x00010101u)) return 0;
    if (g_ph.phase == PGRAPH_PHASE_AFTER3D_PERSP) bit = 7;
    else if (g_ph.phase == PGRAPH_PHASE_3D && g_ph.group >= 0 && g_ph.group <= 6) bit = g_ph.group;
    else return 0;
    /* fork: the 3D brought to the output size at FRAME_END (temporal, render
     * scale): the perspective groups' lights are the title's (their targets
     * would otherwise change size inside the image) */
    if (bit == 7 && d3d8_temporal_moved()) return 0;
    {
        int add = g_pg.blend_enable && g_pg.blend_dfactor == 1 &&
                  (g_pg.blend_sfactor == 1 || g_pg.blend_sfactor == 0x302);
        int tex = g_pg.tex[0].enabled && g_pg.tex[0].d3d;
        int r = 0;
        if (tex && g_pg.tex[0].light) { r = 3; g_d3d8_light_tex_key = g_pg.tex[0].lkey; }
        else if (add && bit == 7 && tex && lighttex_is_halo(g_pg.tex[0].lkey)) r = 2;
        else if (add && ((groups >> bit) & 1u)) r = 1;
        light_probe(bit, add, tex ? g_pg.tex[0].lkey : 0, r);
        return r;
    }
}

/* Light textures: pictures that are lights themselves, drawn opaque or
 * blended -- neon signs, lit screens, LED boards, the start lights, the lit
 * checkpoint, glowing chevrons and arrows -- keyed as the HD textures are
 * (FNV-1a 64 of the level-0 bytes, nv2a_hdtex.h). Made from the night and
 * city tracks (Tokyo Megaplex, Merqury City, Snowdream); the shared ones
 * (start lights, checkpoint, LED boards, chevrons) light the other tracks
 * too. Never the snow, the stands or the scenery. Only the lit states of
 * pictures the title swaps (a checkpoint, a blinking neon) are listed.
 * XBOX_LIGHT_TEX adds keys (hex, comma separated), XBOX_LIGHT_DENY removes. */
static const uint64_t k_light_tex[] = {
    /* Tokyo Megaplex */
    0xe18593b21594de96ull,  /* lamp row */
    0x105c4bc1ceb858d6ull,  /* glowing frame, yellow */
    0x3aac1a94ebace679ull,  /* glowing frame, blue */
    0xd8697e90cf36a22eull,  /* light tube */
    0xc365a605f51d4990ull,  /* light panels */
    0x0badfe5006764468ull,  /* blue light tubes */
    0xc47d77dccbea627full,  /* green arrows */
    0xf8365123059516cdull,
    0xf228f585e19954c1ull,
    0x5255f4c4fe37c524ull,  /* green lamp */
    0xd5e9e4704cad95f6ull,  /* red lamp */
    /* shared by several tracks */
    0x6b44082240a06642ull,  /* checkpoint, lit */
    0x57ce79e6c18128e2ull,  /* arrows */
    0x8f60dae778eaab31ull,  /* lightning sign */
    0xfc6c7da05d1735daull,  /* start lights */
    0x664798246c61e4acull,
    0xd12fdc7423120817ull,
    0x267fbdcd4de1b7ecull,
    0x14ac7e9631727118ull,  /* red chevrons */
    0x37b34486f415e37bull,
    0x799621c83b4ce86cull,
    0xdebffa62e71f7b2cull,  /* blue chevrons */
    0x813ed2107127fdb9ull,
    0xc29340d4487519b3ull,
    0xe99820d2c89a7038ull,  /* LED boards */
    0x633c1c390e9421b9ull,
    /* Merqury City */
    0x9ace7bb122dc44d0ull,  /* neon sign, lit */
    0xf3a0e214385d02a8ull,  /* neon sign */
    0x1214c36205caca04ull,  /* neon sign */
    0xc3f93a48437a475cull,  /* tree lights */
    0x07fc03dc41a89a62ull,  /* light tube */
    0xfab7c10fdd728fdcull,  /* neon sign */
    0x3d4bceff9f86d055ull,  /* neon lines */
    0x8e3eaee123d2f328ull,  /* neon sign */
    0xe4ffcda414dbe29bull,  /* screen */
    /* Snowdream */
    0x4bfead97cbb2619bull,  /* lit sign */
    0x79156a338f146423ull,  /* floodlights */
};

/* The halo atlas (ring, soft glow, star, square; the perspective groups >= 7):
 * the glow sprites of the lamps, the gates and the flares, which the bloom
 * replaces (light_draw 2). */
static const uint64_t k_halo_tex[] = {
    0xd0ca847a171ba325ull,
};

static int lighttex_is_halo(uint64_t key)
{
    size_t i;
    if (!key) return 0;
    for (i = 0; i < sizeof k_halo_tex / sizeof k_halo_tex[0]; i++) if (key == k_halo_tex[i]) return 1;
    return 0;
}

static struct {
    int      on;
    int      nadd, ndeny;
    uint64_t add[16], deny[16];
} g_lt = { -1 };

static int lighttex_list(const char *e, uint64_t *v, int max)
{
    int n = 0;
    while (e && *e && n < max) {
        char *end;
        unsigned long long x = strtoull(e, &end, 16);
        if (end == e) break;
        v[n++] = (uint64_t)x;
        e = end;
        while (*e == ',' || *e == ' ' || *e == ';') e++;
    }
    return n;
}

/* 1 if these level-0 bytes are a light texture. Off (no bloom, no speed
 * effect): 0 at once, nothing hashed. */
static int lighttex_is_light(const uint8_t *level0, uint32_t n0, uint64_t *out_key)
{
    uint64_t key;
    size_t i;
    int j;
    if (g_lt.on < 0) {
        g_lt.on = d3d8_lights_wanted();
        g_lt.nadd = lighttex_list(getenv("XBOX_LIGHT_TEX"), g_lt.add, 16);
        g_lt.ndeny = lighttex_list(getenv("XBOX_LIGHT_DENY"), g_lt.deny, 16);
    }
    if (!g_lt.on || !level0 || !n0) return 0;
    key = hdtex_key(level0, n0);
    *out_key = key;
    for (j = 0; j < g_lt.ndeny; j++) if (key == g_lt.deny[j]) return 0;
    for (j = 0; j < g_lt.nadd; j++) if (key == g_lt.add[j]) return 1;
    for (i = 0; i < sizeof k_light_tex / sizeof k_light_tex[0]; i++) if (key == k_light_tex[i]) return 1;
    return 0;
}

/* Just before the title's frame is presented (flip, or clear without flips). */
static void pass_phase_image_done(void)
{
    uint32_t now;
    int i;
    if (!g_ph.tags) return;                         /* no markers: nothing to say */
    now = g_pg.stats.draw_calls;
    g_ph.draws[g_ph.phase] += now - g_ph.draw_mark;
    g_ph.draw_mark = now;
    g_ph.images++;
    for (i = 0; i < PGRAPH_PHASE_COUNT; i++) g_ph.total[i] += g_ph.draws[i];
    if (!g_ph.trlog_read) {
        g_ph.trlog_read = 1;
        const char *e = getenv("XBOX_PASS_TAGS_TRLOG");
        g_ph.trlog = e && e[0] == '1';
    }
    if (g_ph.trlog)
        fprintf(stderr, "[PHASE] img %llu frame %u: 3d %u persp>=7 %u hud %u begin %u end %u"
                " untagged %u | ooo %llu lost_end %llu gaps %llu\n",
                g_ph.images, g_ph.last_begin,
                g_ph.draws[PGRAPH_PHASE_3D], g_ph.draws[PGRAPH_PHASE_AFTER3D_PERSP],
                g_ph.draws[PGRAPH_PHASE_HUD], g_ph.draws[PGRAPH_PHASE_BEGIN],
                g_ph.draws[PGRAPH_PHASE_END], g_ph.draws[PGRAPH_PHASE_UNTAGGED],
                g_ph.ooo, g_ph.lost_end, g_ph.gaps);
    memset(g_ph.draws, 0, sizeof g_ph.draws);
}

/* XBOX_PUMPLAG (port/src/pumplag.c, diagnostic): NOP 0x5D000000 | q before
 * each mesh part, q = 0 after the list. At the marker the port compares the
 * part's constant block with what the title drew it with; a rewritten part's
 * draws are then measured (plag_draw) and the frame saved. */
typedef int (*pgraph_plag_fn)(uint32_t q, uint32_t *cb, const uint8_t **snap);
static struct {
    pgraph_plag_fn check;
    int bad;                        /* the current part's matrix was rewritten */
    uint32_t cb;                    /* its block (guest VA) */
    const uint8_t *snap;            /* the block as the title drew the part */
    const uint8_t *patch;           /* va_fetch4: read the block from snap */
} g_plag;
void pgraph_d3d11_set_plag_check(pgraph_plag_fn fn) { g_plag.check = fn; }
/* Draw fence: the last NOP 0x5C000000 | n translated (XBOX_FIX_CONSTWAIT, pumplag.c). */
volatile uint32_t pgraph_d3d11_fork_fence;

static void nop_note(uint32_t param)
{
    unsigned i;
    g_nop.total++;
    if ((param >> 24) == 0x5Cu) {   /* fork draw fence (port/src/pumplag.c): passed */
        pgraph_d3d11_fork_fence = param & 0xFFFFFFu;
        return;
    }
    if ((param >> 24) == 0x5Du && g_plag.check) {
        uint32_t q = param & 0xFFFFFFu;
        g_plag.bad = q ? g_plag.check(q, &g_plag.cb, &g_plag.snap) == 1 : 0;
        return;
    }
    if ((param >> 16) == NV2A_PASS_TAG_MAGIC) {
        g_nop.tags++;
        g_nop.tag_type[(param >> 14) & 3u]++;
        pass_tag_seen(param);
        return;                     /* tags stay out of the title's histogram */
    }
    if ((param >> 16) == PGRAPH_HUD_TAG_MAGIC || (param >> 16) == PGRAPH_HUD_TAG_MAGIC_Y ||
        (param >> 16) == PGRAPH_BOX_TAG_MAGIC ||    /* 16:9 frame */
        (param >> 16) == PGRAPH_PANEL_TAG_MAGIC || (param >> 16) == PGRAPH_PANEL_TAG_MAGIC_R) {
        hud_tag_seen(param);
        return;
    }
    if ((param >> 16) == PGRAPH_HDGATE_TAG_MAGIC) {     /* this image's HD HUD gate */
        hdtex_frame_gate(param & 3u);
        return;
    }
    for (i = 0; i < g_nop.n; i++)
        if (g_nop.slot[i].param == param) { g_nop.slot[i].hits++; return; }
    if (g_nop.n < NOP_HIST_SLOTS) {
        g_nop.slot[g_nop.n].param = param;
        g_nop.slot[g_nop.n].hits = 1;
        g_nop.n++;
    } else {
        g_nop.other++;
    }
}

void pgraph_d3d11_report_nops(void)
{
    static unsigned long long last = ~0ull;
    unsigned i;
    if (g_nop.total == last) return;
    last = g_nop.total;
    fprintf(stderr, "[NV2A-NOP] %llu NOP (0x0100); %u distinct params%s; "
            "pass tags %llu (begin %llu end %llu group %llu ortho %llu)\n",
            g_nop.total, g_nop.n, g_nop.other ? " (table full)" : "",
            g_nop.tags, g_nop.tag_type[0], g_nop.tag_type[1],
            g_nop.tag_type[2], g_nop.tag_type[3]);
    if (g_ph.images) {
        int k;
        fprintf(stderr, "[NV2A-NOP] phases over %llu images (draws):", g_ph.images);
        for (k = 0; k < PGRAPH_PHASE_COUNT; k++)
            fprintf(stderr, " %s %llu", k_phase_name[k], g_ph.total[k]);
        fprintf(stderr, " | ooo %llu lost_end %llu gaps %llu\n", g_ph.ooo, g_ph.lost_end, g_ph.gaps);
    }
    for (i = 0; i < g_nop.n && i < 16; i++)
        fprintf(stderr, "[NV2A-NOP]   param %08X  x%llu\n",
                g_nop.slot[i].param, g_nop.slot[i].hits);
    if (g_nop.n > 16 || g_nop.other)
        fprintf(stderr, "[NV2A-NOP]   ... %u more params, %llu NOP beyond the table\n",
                g_nop.n > 16 ? g_nop.n - 16 : 0, g_nop.other);
}

static uint32_t va_read_color(uint32_t idx)
{
    int slot        = va_slot_diffuse();
    uint32_t fmt    = g_pg.vattr[slot].format;
    uint32_t type   = fmt & 0x0Fu;
    uint32_t size   = (fmt >> 4) & 0x0Fu;
    uint32_t stride = (fmt >> 8) & 0xFFFFFFu; /* STRIDE is bits 8..31 (cxbx
                                             * NV097_SET_VERTEX_DATA_ARRAY_FORMAT_STRIDE
                                             * is 0xFFFFFF00), not 8 bits -- an 8-bit
                                             * mask silently truncates any vertex wider
                                             * than 255 bytes to a bogus stride. */
    const uint8_t *p;

    va_const_init();
    if (size == 0 || stride == 0) {
        /* Unbound: the constant register is the value, not white. */
        const float *c = g_pg.vattr_const[slot];
        #define CC8(v) ((uint32_t)((v) <= 0.0f ? 0.0f : ((v) >= 1.0f ? 255.0f : (v) * 255.0f)))
        return (CC8(c[3]) << 24) | (CC8(c[0]) << 16) | (CC8(c[1]) << 8) | CC8(c[2]);
        #undef CC8
    }

    if (type == NV2A_VA_TYPE_F) {
        float r = va_read(slot, idx, 0, 1.0f);
        float g = va_read(slot, idx, 1, 1.0f);
        float b = va_read(slot, idx, 2, 1.0f);
        float a = va_read(slot, idx, 3, 1.0f);
        #define CLAMP8(v) ((uint32_t)((v) <= 0.0f ? 0.0f : ((v) >= 1.0f ? 255.0f : (v) * 255.0f)))
        return (CLAMP8(a) << 24) | (CLAMP8(r) << 16) | (CLAMP8(g) << 8) | CLAMP8(b);
        #undef CLAMP8
    }

    p = va_ptr(g_pg.vattr[slot].offset + idx * stride, stride);
    if (!p)
        return 0xFFFFFFFFu;

    if (type == NV2A_VA_TYPE_UB_D3D) {
        /* Stored B,G,R,A in memory order, which is D3DCOLOR verbatim. */
        uint32_t c;
        memcpy(&c, p, 4);
        return c;
    }
    if (type == NV2A_VA_TYPE_UB_OGL) {
        /* Stored R,G,B,A in memory order. */
        return ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) |
               ((uint32_t)p[1] << 8)  |  (uint32_t)p[2];
    }
    return 0xFFFFFFFFu;
}

/* Render state shared by both draw paths. The inline path still sets this up
 * itself, interleaved with its game-specific texture selection; this is the
 * generic subset the vertex-array path needs. */
/* ══════════════════════════════════════════════════════════════════════
 * Texture upload
 *
 * The title programs SET_TEXTURE_OFFSET / _FORMAT / _CONTROL0 per stage and
 * expects the GPU to sample straight out of guest memory. Until now the draw
 * path bound no texture at all and selected DIFFUSE, so everything rasterised
 * flat white; the inline path had a hardcoded table of VRAM offsets to asset
 * names, which only ever covered the handful of surfaces someone had looked
 * up by hand.
 *
 * Uncompressed Xbox textures are swizzled (Morton order). The mask generation
 * and fill_pattern below follow the nouveau/xemu routine that cxbx-reloaded
 * also carries (reference/cxbx-reloaded/src/devices/video/swizzle.cpp) -- it
 * packs the remaining bits of the larger axis tightly when the texture is not
 * square, which a naive bit-interleave gets wrong.
 *
 * Everything uncompressed is converted to A8R8G8B8 so one upload path covers
 * every source format. DXT blocks are stored linearly on Xbox and map straight
 * onto BC1/2/3, so those pass through untouched.
 * ══════════════════════════════════════════════════════════════════════ */

/* Format register field accessors (cxbx nv2a_regs.h:1431-1498). */
#define TEXFMT_COLOR(f)      (((f) >> 8)  & 0xFFu)
#define TEXFMT_MIPS(f)       (((f) >> 16) & 0x0Fu)
#define TEXFMT_SIZE_U(f)     (((f) >> 20) & 0x0Fu)
#define TEXFMT_SIZE_V(f)     (((f) >> 24) & 0x0Fu)

/* Xbox D3DFMT codes understood by our d3d8 shim. */
#define XFMT_A8R8G8B8  6
/* The *linear* A8R8G8B8 code. This path has already decoded the NV2A swizzle
 * into the locked rect, so the texture has to be declared linear -- the D3D8
 * shim's UnlockRect unswizzles anything whose format is a swizzled Xbox code,
 * and 6 is one. Declaring it as 6 made the data get unswizzled a second time
 * on its way to the GPU, which scrambled every texture in the title. It was
 * invisible to inspection because LockRect hands back the CPU-side copy, taken
 * before that second pass: a dumped font atlas read back perfectly while the
 * screen showed shredded glyphs. */
#define XFMT_LIN_A8R8G8B8 0x12
#define XFMT_DXT1     12
#define XFMT_DXT3     14
#define XFMT_DXT5     15

static void tex_swizzle_masks(unsigned w, unsigned h, uint32_t *mx, uint32_t *my)
{
    uint32_t x = 0, y = 0, bit = 1, mask_bit = 1;
    int done;
    do {
        done = 1;
        if (bit < w) { x |= mask_bit; mask_bit <<= 1; done = 0; }
        if (bit < h) { y |= mask_bit; mask_bit <<= 1; done = 0; }
        bit <<= 1;
    } while (!done);
    *mx = x; *my = y;
}

static uint32_t tex_fill_pattern(uint32_t pattern, uint32_t value)
{
    uint32_t result = 0, bit = 1;
    while (value) {
        if (pattern & bit) {
            result |= (value & 1) ? bit : 0;
            value >>= 1;
        }
        bit <<= 1;
    }
    return result;
}

/* A texel's swizzled index is tex_fill_pattern(mask_x, x) |
 * tex_fill_pattern(mask_y, y), the two masks disjoint; one table per axis
 * per level holds those two terms, so the decode reads the same addresses
 * with one OR per texel instead of two bit loops. Pump thread only. */
static uint32_t g_swz_x[4096], g_swz_y[4096];

static void tex_swizzle_tables(uint32_t mask_x, uint32_t mask_y, uint32_t lw, uint32_t lh)
{
    uint32_t i;
    for (i = 0; i < lw; i++) g_swz_x[i] = tex_fill_pattern(mask_x, i);
    for (i = 0; i < lh; i++) g_swz_y[i] = tex_fill_pattern(mask_y, i);
}

/* The decoded levels of one texture, reused from one texture to
 * the next (kept up to 16 MB). Pump thread only. */
static uint8_t *g_tex_scratch;
static size_t g_tex_scratch_n;

static uint8_t *tex_scratch(size_t n)
{
    if (n > g_tex_scratch_n) {
        uint8_t *b = (uint8_t *)realloc(g_tex_scratch, n);
        if (!b) return NULL;
        g_tex_scratch = b;
        g_tex_scratch_n = n;
    }
    return g_tex_scratch;
}

static void tex_scratch_trim(void)
{
    if (g_tex_scratch_n > (16u << 20)) {
        free(g_tex_scratch);
        g_tex_scratch = NULL;
        g_tex_scratch_n = 0;
    }
}

/* One source texel -> 0xAARRGGBB. Returns 0 for a format not decoded yet. */
static int tex_texel_to_argb(const uint8_t *p, uint32_t color, uint32_t *out)
{
    switch (color) {
    case 0x00: /* SZ_Y8 */
    case 0x13: /* LU_IMAGE_Y8 */
        *out = 0xFF000000u | (p[0] * 0x010101u);
        return 1;
    case 0x19: /* SZ_A8 */
    case 0x1F: /* LU_IMAGE_A8 */
        *out = ((uint32_t)p[0] << 24) | 0x00FFFFFFu;
        return 1;
    case 0x01: /* SZ_AY8 */
    case 0x1B: /* LU_IMAGE_AY8 */
        *out = ((uint32_t)p[0] << 24) | (p[0] * 0x010101u);
        return 1;
    case 0x1A: /* SZ_A8Y8 */
    case 0x20: /* LU_IMAGE_A8Y8 */
        *out = ((uint32_t)p[1] << 24) | (p[0] * 0x010101u);
        return 1;
    case 0x02: /* SZ_A1R5G5B5 */
    case 0x03: /* SZ_X1R5G5B5 */
    case 0x10: /* LU_IMAGE_A1R5G5B5 */
    case 0x1C: /* LU_IMAGE_X1R5G5B5 */
    {
        uint16_t v = (uint16_t)(p[0] | (p[1] << 8));
        uint32_t r = (v >> 10) & 0x1F, g = (v >> 5) & 0x1F, b = v & 0x1F;
        uint32_t a = (color == 0x02 || color == 0x10)
                   ? ((v & 0x8000) ? 0xFFu : 0u) : 0xFFu;
        /* Nearest 8-bit value of c/31, the value a native 5-bit UNORM
         * texture samples to (xemu loads these formats natively; so does
         * our D3D8 texture path, d3d8_resources.c). Plain c*255/31
         * truncated and came out one level dark on 15 of 32 codes. */
        *out = (a << 24) | (((r * 255 + 15) / 31) << 16)
             | (((g * 255 + 15) / 31) << 8) | ((b * 255 + 15) / 31);
        return 1;
    }
    case 0x04: /* SZ_A4R4G4B4 */
    case 0x1D: /* LU_IMAGE_A4R4G4B4 */
    {
        uint16_t v = (uint16_t)(p[0] | (p[1] << 8));
        uint32_t a = (v >> 12) & 0xF, r = (v >> 8) & 0xF;
        uint32_t g = (v >> 4) & 0xF, b = v & 0xF;
        *out = ((a * 17) << 24) | ((r * 17) << 16) | ((g * 17) << 8) | (b * 17);
        return 1;
    }
    case 0x05: /* SZ_R5G6B5 */
    case 0x11: /* LU_IMAGE_R5G6B5 */
    {
        uint16_t v = (uint16_t)(p[0] | (p[1] << 8));
        uint32_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
        /* Nearest 8-bit value of c/31 and c/63 (see A1R5G5B5 above). */
        *out = 0xFF000000u | (((r * 255 + 15) / 31) << 16)
             | (((g * 255 + 31) / 63) << 8) | ((b * 255 + 15) / 31);
        return 1;
    }
    case 0x06: /* SZ_A8R8G8B8 */
    case 0x12: /* LU_IMAGE_A8R8G8B8 */
        *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8)
             | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        return 1;
    case 0x07: /* SZ_X8R8G8B8 */
    case 0x1E: /* LU_IMAGE_X8R8G8B8 */
        *out = 0xFF000000u | (uint32_t)p[0] | ((uint32_t)p[1] << 8)
             | ((uint32_t)p[2] << 16);
        return 1;
    default:
        return 0;
    }
}

static uint32_t tex_bytes_per_texel(uint32_t color)
{
    switch (color) {
    case 0x00: case 0x01: case 0x13: case 0x19: case 0x1B: case 0x1F:
        return 1;
    case 0x02: case 0x03: case 0x04: case 0x05: case 0x10: case 0x11:
    case 0x1A: case 0x1C: case 0x1D: case 0x20:
        return 2;
    case 0x06: case 0x07: case 0x12: case 0x1E:
        return 4;
    default:
        return 0;
    }
}

/* The SZ_* family is swizzled; LU_IMAGE_* and the DXT codes are linear. */
static int tex_is_swizzled(uint32_t color)
{
    if (color == 0x0C || color == 0x0E || color == 0x0F) return 0;
    return color < 0x10;
}

static int tex_dxt_format(uint32_t color, uint32_t *xfmt, uint32_t *block_bytes)
{
    switch (color) {
    case 0x0C: *xfmt = XFMT_DXT1; *block_bytes = 8;  return 1;
    case 0x0E: *xfmt = XFMT_DXT3; *block_bytes = 16; return 1;
    case 0x0F: *xfmt = XFMT_DXT5; *block_bytes = 16; return 1;
    default:   return 0;
    }
}

/* Build (or reuse) a D3D texture for one stage from guest memory. */
/* Uploaded textures, keyed by the (VRAM offset, format) pair they were built
 * from.
 *
 * This held 16 textures in a linear list. A race scene binds far
 * more than that each frame, so the least recently used one was always the
 * next one needed: every bind re-decoded its texture (swizzle, format
 * conversion, upload) and texture decoding took a fifth of the render thread,
 * which is what the game waits on. Now 2048 entries in 1024 hash buckets;
 * the least recently used entry is evicted only when all are in use. */
#define TC_POOL    2048
#define TC_BUCKETS 1024
typedef struct {
    uint32_t offset, format, sig;
    IDirect3DTexture8 *tex;
    unsigned last_use;
    int next;                   /* bucket chain, or free list */
    uint32_t hd_bytes;          /* GPU bytes of an HD replacement, else 0 */
    uint32_t hd_tick;           /* pump tick of its last use */
    HdJob   *hd_job;            /* its HD copy, being loaded */
    int8_t   hd_gate;           /* a font / HUD atlas under the per-image gate: its HDTEX_GATE_*, else -1 */
    IDirect3DTexture8 *hd_tex;  /* such an entry's HD copy, kept beside its own picture (tex) */
    int      light;             /* fork: a light texture (light_draw) */
    uint64_t lkey;              /* fork: its key, 0 = not computed */
} TcEntry;
static TcEntry g_tc[TC_POOL];
static int g_tc_head[TC_BUCKETS];
static int g_tc_free = -1, g_tc_ready = 0;
static unsigned g_texcache_clock, g_tc_uploads, g_tc_live;
static uint64_t g_tc_hd_bytes;  /* live HD replacements, in GPU bytes */
static uint32_t g_sig_gen = 1;  /* pump tick, see tex_sig */
static int g_tc_found_light;    /* fork: the light flag of texcache_find's hit */
static uint64_t g_tc_found_lkey;
static int g_tc_found_index = -1;   /* the entry of texcache_find's hit, -1 after a miss */
/* +1 whenever an entry is added or removed or its texture changes (an HD
 * copy arriving): an earlier hit stays the hit while it is unchanged (the
 * lookup memo of tex_upload_impl). */
static unsigned g_tc_gen = 1;

static unsigned tc_bucket(uint32_t offset, uint32_t format)
{
    return ((offset >> 5) * 2654435761u ^ format * 40503u) >> 22 & (TC_BUCKETS - 1);
}

static void tc_init(void)
{
    int i;
    for (i = 0; i < TC_BUCKETS; i++) g_tc_head[i] = -1;
    for (i = 0; i < TC_POOL; i++) g_tc[i].next = i + 1 < TC_POOL ? i + 1 : -1;
    g_tc_free = 0;
    g_tc_ready = 1;
    g_tc_gen++;
}

/* Unlink entry i from its bucket, release its texture, return it to the pool. */
static void tc_remove_why(int i, int over_budget);
static void tc_remove(int i) { tc_remove_why(i, 0); }
static void tc_remove_why(int i, int over_budget)
{
    unsigned b = tc_bucket(g_tc[i].offset, g_tc[i].format);
    int *link = &g_tc_head[b];
    g_tc_gen++;
    while (*link >= 0 && *link != i) link = &g_tc[*link].next;
    if (*link == i) *link = g_tc[i].next;
    if (g_tc[i].tex) g_tc[i].tex->lpVtbl->Release(g_tc[i].tex);
    g_tc[i].tex = NULL;
    if (g_tc[i].hd_tex) g_tc[i].hd_tex->lpVtbl->Release(g_tc[i].hd_tex);
    g_tc[i].hd_tex = NULL;
    if (g_tc[i].hd_bytes) {
        g_tc_hd_bytes -= g_tc[i].hd_bytes;
        hdtex_note_evicted(g_tc[i].hd_bytes, over_budget);
        g_tc[i].hd_bytes = 0;
    }
    if (g_tc[i].hd_job) {
        hdtex_cancel(g_tc[i].hd_job);
        g_tc[i].hd_job = NULL;
    }
    g_tc[i].next = g_tc_free;
    g_tc_free = i;
    g_tc_live--;
}

extern int d3d8_pump_cache_on(void);
static uint32_t tex_sig_raw(uint32_t offset, uint32_t size);

/* XBOX_FIX_PUMP_CACHE: the signature of a texture range is
 * computed once per pump round (nv2a_live_pb_tick) instead of on every bind
 * (~2,600 per frame). Exact: the game rewrites a texture already referenced
 * by commands only after a fence, which the pump acknowledges only at the
 * end of its round (ack late); within a round, the content read is the
 * same. Direct-mapped cache, invalidated by generation. */
static struct { uint32_t offset, size, gen, sig; } g_sigc[2048];

void pgraph_d3d11_tick_begin(void)
{
    g_sig_gen++;
    /* Texture mods (nv2a_modtex.h): after the game changed them, every
     * texture is uploaded again, so the ones on screen pick the change up. */
    if (modtex_tick() && g_tc_ready) {
        int i;
        for (i = 0; i < TC_POOL; i++)
            if (g_tc[i].tex) tc_remove(i);
    }
}

static uint32_t tex_sig(uint32_t offset, uint32_t size)
{
    if (d3d8_pump_cache_on()) {
        unsigned h = ((offset >> 6) ^ (offset >> 17) ^ (size * 0x9E3779B1u)) & 2047u;
        if (g_sigc[h].gen == g_sig_gen && g_sigc[h].offset == offset && g_sigc[h].size == size)
            return g_sigc[h].sig;
        g_sigc[h].offset = offset; g_sigc[h].size = size; g_sigc[h].gen = g_sig_gen;
        return g_sigc[h].sig = tex_sig_raw(offset, size);
    }
    return tex_sig_raw(offset, size);
}

static uint32_t tex_sig_raw(uint32_t offset, uint32_t size)
{
    const uint32_t *p;
    uint32_t h = 2166136261u, i, n, step;
    if (size < 4) return 0;
    if (g_perf_on) perf_count(PC_TEXSIG, 1);
    p = (const uint32_t *)va_ptr(offset, size);
    if (!p) return 0;
    n = size / 4;
    step = n / 97u ? n / 97u : 1u;
    for (i = 0; i < n; i += step)
        h = (h ^ p[i]) * 16777619u;
    return (h ^ p[n - 1]) * 16777619u;
}

/* HD replacements past their GPU budget go, least recently used
 * first -- never one used in this pump tick (it may still be bound; the budget
 * is then exceeded until the next HD texture arrives). */
static void tc_hd_budget(void)
{
    while (g_tc_hd_bytes > hdtex_budget()) {
        int k, victim = -1;
        unsigned oldest = ~0u;
        for (k = 0; k < TC_POOL; k++)
            if (g_tc[k].tex && g_tc[k].hd_bytes && g_tc[k].hd_tick != g_sig_gen &&
                g_tc[k].last_use < oldest) { oldest = g_tc[k].last_use; victim = k; }
        if (victim < 0) break;
        tc_remove_why(victim, 1);
    }
}

static IDirect3DTexture8 *texcache_find(uint32_t offset, uint32_t format, uint32_t sig)
{
    int i;
    if (!g_tc_ready) tc_init();
    g_tc_found_index = -1;
    for (i = g_tc_head[tc_bucket(offset, format)]; i >= 0; i = g_tc[i].next)
        if (g_tc[i].offset == offset && g_tc[i].format == format) {
            if (g_tc[i].sig != sig) {          /* rewritten: drop it */
                tc_remove(i);
                return NULL;
            }
            g_tc[i].last_use = ++g_texcache_clock;
            g_tc[i].hd_tick = g_sig_gen;
            if (g_tc[i].hd_job) {              /* its HD copy is ready? */
                IDirect3DTexture8 *hd;
                uint32_t bytes;
                if (hdtex_collect(g_tc[i].hd_job, &hd, &bytes)) {
                    g_tc_gen++;                /* the entry changes (or loses its job) */
                    g_tc[i].hd_job = NULL;
                    if (hd && g_tc[i].hd_gate >= 0) {
                        g_tc[i].hd_tex = hd;   /* gated: the title's texture stays for the images without */
                        g_tc[i].hd_bytes = bytes;
                        g_tc_hd_bytes += bytes;
                        tc_hd_budget();
                    } else if (hd) {
                        g_tc[i].tex->lpVtbl->Release(g_tc[i].tex);
                        g_tc[i].tex = hd;
                        g_tc[i].hd_bytes = bytes;
                        g_tc_hd_bytes += bytes;
                        tc_hd_budget();
                    }
                }
            }
            g_tc_found_light = g_tc[i].light;
            g_tc_found_lkey = g_tc[i].lkey;
            g_tc_found_index = i;
            if (g_tc[i].hd_tex && hdtex_gate_now(g_tc[i].hd_gate)) return g_tc[i].hd_tex;
            return g_tc[i].tex;
        }
    return NULL;
}

static void texcache_put(uint32_t offset, uint32_t format, uint32_t sig, IDirect3DTexture8 *tex,
                         HdJob *hd_job, int hd_gate, int light, uint64_t lkey)
{
    unsigned b;
    int i;
    if (!g_tc_ready) tc_init();
    if (g_tc_free < 0) {                        /* full: evict the least recently used */
        int k, victim = 0;
        unsigned oldest = ~0u;
        for (k = 0; k < TC_POOL; k++)
            if (g_tc[k].tex && g_tc[k].last_use < oldest) { oldest = g_tc[k].last_use; victim = k; }
        tc_remove(victim);
    }
    i = g_tc_free;
    g_tc_free = g_tc[i].next;
    g_tc_gen++;
    b = tc_bucket(offset, format);
    g_tc[i].offset   = offset;
    g_tc[i].format   = format;
    g_tc[i].sig      = sig;
    g_tc[i].tex      = tex;
    g_tc[i].last_use = ++g_texcache_clock;
    g_tc[i].hd_bytes = 0;
    g_tc[i].hd_tick  = g_sig_gen;
    g_tc[i].hd_job   = hd_job;
    g_tc[i].hd_gate  = (int8_t)hd_gate;
    g_tc[i].hd_tex   = NULL;
    g_tc[i].light    = light;
    g_tc[i].lkey     = lkey;
    g_tc[i].next     = g_tc_head[b];
    g_tc_head[b]     = i;
    g_tc_live++;
    g_tc_uploads++;
    {   /* one line per 600 frames: uploads per frame should fall to ~0 */
        static unsigned last_seq = 0, last_up = 0;
        unsigned seq = d3d8_PresentSeq();
        if (seq - last_seq >= 600 && xbox_log_stats()) {
            fprintf(stderr, "[TEXCACHE] %u textures kept, %u uploads in the last %u frames\n",
                    g_tc_live, g_tc_uploads - last_up, seq - last_seq);
            last_seq = seq;
            last_up = g_tc_uploads;
        }
    }
}

/* Test only -- XBOX_HD_TEXTURES_ALT=<N>: from present N on, one
 * presented frame in two (odd PresentSeq) binds every texture freshly decoded
 * from the guest bytes, bypassing the texture cache and everything the HD path added
 * to it (no lookup, no HD request, no swap, no budget); the other frames take
 * the normal path. The decode code is the same. In a frozen scene
 * (pump_ident, N after the pause starts) every capture must then be identical
 * whatever its parity: with HD textures off, the cache hands out exactly the
 * guest textures. Within one fresh frame a texture is decoded once (a table
 * of that frame only); fresh textures are released two presents later. */
static int hd_alt_fresh(void)
{
    static long from = -1;
    unsigned seq;
    if (from < 0) { const char *e = getenv("XBOX_HD_TEXTURES_ALT"); from = e && e[0] ? atol(e) : 0; if (from < 0) from = 0; }
    if (!from) return 0;
    seq = d3d8_PresentSeq();
    return seq >= (unsigned)from && (seq & 1u);
}

static struct { uint32_t offset, format, sig; unsigned seq; IDirect3DTexture8 *tex; } g_alt_memo[4096];

static IDirect3DTexture8 *hd_alt_memo_find(uint32_t offset, uint32_t format, uint32_t sig)
{
    unsigned h = (offset * 2654435761u ^ format * 40503u ^ sig) & 4095u, seq = d3d8_PresentSeq();
    if (g_alt_memo[h].seq == seq && g_alt_memo[h].tex && g_alt_memo[h].offset == offset &&
        g_alt_memo[h].format == format && g_alt_memo[h].sig == sig)
        return g_alt_memo[h].tex;
    return NULL;
}

static void hd_alt_memo_put(uint32_t offset, uint32_t format, uint32_t sig, IDirect3DTexture8 *tex)
{
    unsigned h = (offset * 2654435761u ^ format * 40503u ^ sig) & 4095u;
    g_alt_memo[h].offset = offset; g_alt_memo[h].format = format; g_alt_memo[h].sig = sig;
    g_alt_memo[h].seq = d3d8_PresentSeq(); g_alt_memo[h].tex = tex;
}

static struct { IDirect3DTexture8 *tex; unsigned seq; } g_alt_keep[16384];
static int g_alt_n;

static void hd_alt_keep(IDirect3DTexture8 *t)
{
    static unsigned last = ~0u;
    unsigned seq = d3d8_PresentSeq();
    if (seq != last) {                       /* once per frame: drop the old ones */
        int i, k = 0;
        for (i = 0; i < g_alt_n; i++)
            if (seq - g_alt_keep[i].seq >= 2) g_alt_keep[i].tex->lpVtbl->Release(g_alt_keep[i].tex);
            else g_alt_keep[k++] = g_alt_keep[i];
        g_alt_n = k;
        last = seq;
    }
    if (g_alt_n < (int)(sizeof g_alt_keep / sizeof g_alt_keep[0])) {
        g_alt_keep[g_alt_n].tex = t;
        g_alt_keep[g_alt_n].seq = seq;
        g_alt_n++;
    }                                        /* full: kept alive (test only) */
}

/* Bytes in mip level `level` of a w x h texture. */
static uint32_t tex_level_bytes(uint32_t color, uint32_t w, uint32_t h, uint32_t level)
{
    uint32_t lw = w >> level, lh = h >> level, xf, bb;
    if (!lw) lw = 1;
    if (!lh) lh = 1;
    if (tex_dxt_format(color, &xf, &bb))
        return ((lw + 3) / 4) * ((lh + 3) / 4) * bb;
    return lw * lh * tex_bytes_per_texel(color);
}

static IDirect3DTexture8 *tex_upload_impl(IDirect3DDevice8 *dev, int stage);

/* The texture lookup memo (XBOX_FIX_PUMP_TEXMEMO, default 1; =0 the whole
 * lookup on every bind; off with the other pump optimizations on the
 * XBOX_FIX_PUMP_ALT frames). A program draw looks its textures up about three
 * times (stage 0 twice: apply_draw_state_ex, then the stage loop), and most
 * lookups repeat one just made. The lookup reads the stage's offset, format,
 * IMAGE_RECT and CONTROL1, the texture memory (through the signature, the same
 * for a whole pump round: see tex_sig) and the cache. So a hit kept with the
 * signatures' generation and the cache's (g_tc_gen) is the hit the lookup
 * would make again while both are unchanged: it is replayed without the size,
 * signature and bucket work, and the entry's use is noted as the lookup notes
 * it (same clock, same eviction order). Only plain hits are kept: not an entry
 * whose HD copy is pending or gated by image, not the previous-frame texture,
 * not the XBOX_HD_TEXTURES_ALT test. */
#define TM_SLOTS 32u
static struct {
    uint32_t offset, format, image_rect, control1, sig_gen, tc_gen;
    int entry;
    IDirect3DTexture8 *tex;             /* NULL: free */
} g_tm[TM_SLOTS];

static unsigned tm_slot(uint32_t offset, uint32_t format)
{
    return (((offset >> 6) * 2654435761u) ^ (format * 40503u)) >> 27;   /* TM_SLOTS = 32 */
}

static int pump_texmemo_on(void)
{
    return (d3d8_pump_flags() & PF_TEXMEMO) != 0;   /* with the signature cache and the ALT frames (d3d8_pumpflags.h) */
}


/* SetTexture, skipped where it would change nothing (d3d8_device.c: the same
 * texture recorded, its view already bound as the state cache records it,
 * the colour operation as the call leaves it). Under XBOX_FIX_PUMP_TEXMEMO. */
extern int d3d8_SetTextureNoop(DWORD stage, IDirect3DBaseTexture8 *t);
static void set_texture(IDirect3DDevice8 *dev, int st, IDirect3DTexture8 *t)
{
    if (pump_texmemo_on() && d3d8_SetTextureNoop((DWORD)st, (IDirect3DBaseTexture8 *)t)) {
        return;
    }
    dev->lpVtbl->SetTexture(dev, st, (IDirect3DBaseTexture8 *)t);
}

/* Timed wrapper for the frame-rate log (XBOX_FPS_LOG). */
extern volatile long g_tex_uploads_log;
extern volatile double g_tex_upload_ms;
static IDirect3DTexture8 *tex_upload(IDirect3DDevice8 *dev, int stage)
{
    /* The start is read from the TSC (a few cycles) rather than QPC,
     * on every bind (~3,000 per image), and converted to ms only when an
     * upload happened (rare), with the TSC rate measured against QPC since
     * the first bind. Diagnostic only (XBOX_FPS_LOG). Without XBOX_FPS_LOG,
     * the only reader of the two sums (d3d8_device.c), no clock is read on a
     * bind at all: the TSC read cost about 20 ns on each of them. */
    static LARGE_INTEGER f, q0;
    static unsigned long long c0;
    static int fps_log = -1;
    unsigned long long a;
    unsigned before = g_tc_uploads;
    IDirect3DTexture8 *t;
    double pt = g_perf_on ? perf_now() : 0.0;
    if (fps_log < 0) { const char *e = getenv("XBOX_FPS_LOG"); fps_log = e && e[0] == '1'; }
    if (!fps_log) {
        t = tex_upload_impl(dev, stage);
        if (g_perf_on) {
            perf_add(PZ_TEX, perf_now() - pt);
            if (g_tc_uploads != before) perf_count(PC_TEXUP, 1);
        }
        return t;
    }
    if (!f.QuadPart) { QueryPerformanceFrequency(&f); QueryPerformanceCounter(&q0); c0 = __rdtsc(); }
    a = __rdtsc();
    t = tex_upload_impl(dev, stage);
    if (g_perf_on) perf_add(PZ_TEX, perf_now() - pt);
    if (g_tc_uploads != before) {
        LARGE_INTEGER q;
        unsigned long long b = __rdtsc();
        double el_ms;
        QueryPerformanceCounter(&q);
        el_ms = (double)(q.QuadPart - q0.QuadPart) * 1000.0 / (double)f.QuadPart;
        g_tex_uploads_log++;
        if (g_perf_on) perf_count(PC_TEXUP, 1);
        if (el_ms > 0.0 && b > c0)
            g_tex_upload_ms += (double)(b - a) * el_ms / (double)(b - c0);
    }
    return t;
}

static IDirect3DTexture8 *tex_upload_impl(IDirect3DDevice8 *dev, int stage)
{
    uint32_t fmt    = g_pg.tex[stage].format;
    uint32_t offset = g_pg.tex[stage].offset;
    uint32_t color  = TEXFMT_COLOR(fmt);
    uint32_t w      = 1u << TEXFMT_SIZE_U(fmt);
    uint32_t h      = 1u << TEXFMT_SIZE_V(fmt);
    uint32_t xfmt = 0, block_bytes = 0, sig = 0;
    int fresh = hd_alt_fresh();              /* test (XBOX_HD_TEXTURES_ALT) */
    const uint8_t *src;
    uint8_t *dec = NULL;                     /* the decoded levels, level 0 first */
    IDirect3DTexture8 *tex = NULL;
    D3DLOCKED_RECT lr;
    HRESULT hr;
    int linear = !tex_is_swizzled(color) && !tex_dxt_format(color, &xfmt, &block_bytes);

    g_pg.tex[stage].light = 0;               /* fork: set below for a light texture */
    g_pg.tex[stage].lkey = 0;

    /* A linear image's size is its IMAGE_RECT; the format's log2 size fields
     * are zero (they decoded as 1x1, so a linear texture was one texel). */
    if (linear && g_pg.tex[stage].image_rect) {
        w = g_pg.tex[stage].image_rect >> 16;
        h = g_pg.tex[stage].image_rect & 0xFFFFu;
    }
    xfmt = 0; block_bytes = 0;

    /* A linear texture at the frame buffer that was just presented is the
     * previous frame, which exists only on the host: SSX's chrome "Master"
     * outfits reflect it. Bind the D3D layer's copy of it; the
     * shader normalises the coordinates by the image rect, so the copy's
     * render resolution does not matter. Not cached -- it changes every frame. */
    if (linear && offset && offset == g_pg.prev_surface_offset) {
        IDirect3DTexture8 *pf = d3d8_PrevFrameTexture();
        if (pf) {
            g_pg.tex[stage].d3d = pf;
            g_pg.tex[stage].d3d_offset = offset;
            g_pg.tex[stage].d3d_format = fmt;
            return pf;
        }
    }

    if (!dev || w == 0 || h == 0 || w > 4096 || h > 4096)
        return NULL;

    if (!fresh && pump_texmemo_on()) {       /* the lookup memo (see g_tm) */
        unsigned m = tm_slot(offset, fmt);
        if (g_tm[m].tex && g_tm[m].offset == offset && g_tm[m].format == fmt &&
            g_tm[m].image_rect == g_pg.tex[stage].image_rect && g_tm[m].control1 == g_pg.tex[stage].control1 &&
            g_tm[m].sig_gen == g_sig_gen && g_tm[m].tc_gen == g_tc_gen) {
            int e = g_tm[m].entry;
            {
                g_tc[e].last_use = ++g_texcache_clock;   /* as texcache_find notes a hit */
                g_tc[e].hd_tick = g_sig_gen;
                g_tc_found_light = g_tc[e].light;
                g_tc_found_lkey = g_tc[e].lkey;
                g_tc_found_index = e;
                g_pg.tex[stage].light = g_tc[e].light;
                g_pg.tex[stage].lkey = g_tc[e].lkey;
                g_pg.tex[stage].d3d = g_tm[m].tex;
                g_pg.tex[stage].d3d_offset = offset;
                g_pg.tex[stage].d3d_format = fmt;
                return g_tm[m].tex;
            }
        }
    }

    /* XBOX_TEX_DUMP=<prefix> writes each uploaded texture as a 24-bit BMP.
     * Whether a garbled glyph is a sampling problem or a decode problem is not
     * answerable from the framebuffer -- the atlas itself has to be looked at. */
    {
        static int want = -1;
        if (want < 0) {
            const char *e = getenv("XBOX_TEX_DUMP");
            want = (e && e[0]) ? 1 : 0;
        }
        (void)want;
    }

    /* Mip levels. The chain sits in memory straight after level
     * 0, each level half the size down to 1 texel (a DXT level is at least
     * one block), each swizzled on its own -- as xemu lays it out. Only
     * level 0 used to be uploaded, which left distant snow and ice shimmering
     * with every texel aliasing. Linear images carry no mips.
     * XBOX_NV2A_MIPS=0 (diagnostic) uploads level 0 only. */
    uint32_t levels = TEXFMT_MIPS(fmt), total = 0, level, dxt;
    dxt = tex_dxt_format(color, &xfmt, &block_bytes);
    {
        static int mips_on = -1;
        uint32_t full = 1, d = w > h ? w : h;
        if (mips_on < 0) { const char *e = getenv("XBOX_NV2A_MIPS"); mips_on = !(e && e[0] == '0'); }
        while (d > 1) { d >>= 1; full++; }
        if (levels < 1) levels = 1;
        if (levels > full) levels = full;
        if (!mips_on || (!dxt && !tex_is_swizzled(color))) levels = 1;
        if (!dxt && tex_bytes_per_texel(color) == 0) levels = 1;
        for (level = 0; level < levels; level++)
            total += tex_level_bytes(color, w, h, level);
        /* A chain that runs off the end of mapped memory is not a chain. */
        if (levels > 1 && !va_ptr(offset, total)) {
            levels = 1;
            total = tex_level_bytes(color, w, h, 0);
        }
    }

    /* Already built for this exact (offset, format) and content? */
    {
        uint32_t sz;
        IDirect3DTexture8 *hit;
        if (dxt)
            sz = total;
        else {
            uint32_t bpt = tex_bytes_per_texel(color);
            uint32_t pitch = tex_is_swizzled(color) ? w * bpt
                           : ((g_pg.tex[stage].control1 >> 16) & 0xFFFFu);
            if (!pitch) pitch = w * bpt;
            sz = tex_is_swizzled(color) ? total : pitch * h;
        }
        sig = tex_sig(offset, sz);
        if (linear) sig ^= g_pg.tex[stage].image_rect * 0x9E3779B1u;   /* same bytes, other shape */
        g_tc_found_light = 0;
        g_tc_found_lkey = 0;
        hit = fresh ? hd_alt_memo_find(offset, fmt, sig) : texcache_find(offset, fmt, sig);
        if (hit) {
            int e = g_tc_found_index;
            g_pg.tex[stage].light = g_tc_found_light;
            g_pg.tex[stage].lkey = g_tc_found_lkey;
            g_pg.tex[stage].d3d = hit;
            g_pg.tex[stage].d3d_offset = offset;
            g_pg.tex[stage].d3d_format = fmt;
            if (!fresh && e >= 0 && hit == g_tc[e].tex && !g_tc[e].hd_job && !g_tc[e].hd_tex && pump_texmemo_on()) {
                unsigned m = tm_slot(offset, fmt);   /* kept for the lookups that repeat it */
                g_tm[m].offset = offset;
                g_tm[m].format = fmt;
                g_tm[m].image_rect = g_pg.tex[stage].image_rect;
                g_tm[m].control1 = g_pg.tex[stage].control1;
                g_tm[m].sig_gen = g_sig_gen;
                g_tm[m].tc_gen = g_tc_gen;
                g_tm[m].entry = e;
                g_tm[m].tex = hit;
            }
            return hit;
        }
    }

    /* Every level is finished first (DXT: the guest's own blocks;
     * otherwise decoded into one reused buffer), then the texture is made in
     * one call with them as initial data (d3d8_CreateTextureWithData): the
     * same texels in the same format as CreateTexture + LockRect / UnlockRect
     * per level, without the level-0 copy kept for the texture's life and
     * one UpdateSubresource per level. */
    (void)lr;
    if (dxt) {
        uint32_t off = 0;
        const void *bits[16];

        src = va_ptr(offset, total);
        if (!src) return NULL;

        for (level = 0; level < levels; level++) {
            bits[level] = src + off;
            off += tex_level_bytes(color, w, h, level);
        }
        hr = d3d8_CreateTextureWithData(w, h, levels, xfmt, bits, &tex);
        if (FAILED(hr) || !tex) return NULL;
    } else {
        uint32_t bpt = tex_bytes_per_texel(color);
        uint32_t pitch, need, y, x, off = 0, doff = 0, dsize = 0;
        int swizzled = tex_is_swizzled(color);
        const void *bits[16];

        if (bpt == 0) return NULL;

        /* Linear textures carry their own pitch; swizzled ones are tightly
         * packed by definition. */
        pitch = swizzled ? (w * bpt)
                         : ((g_pg.tex[stage].control1 >> 16) & 0xFFFFu);
        if (pitch == 0) pitch = w * bpt;

        need = swizzled ? total : (pitch * h);
        src = va_ptr(offset, need);
        if (!src) return NULL;

        for (level = 0; level < levels; level++) {
            uint32_t lw = w >> level, lh = h >> level;
            dsize += (lw ? lw : 1) * (lh ? lh : 1) * 4;
        }
        dec = tex_scratch(dsize);
        if (!dec) return NULL;

        for (level = 0; level < levels; level++) {
            uint32_t lw = w >> level, lh = h >> level;
            uint32_t mask_x = 0, mask_y = 0;
            const uint8_t *ls = src + off;
            if (!lw) lw = 1;
            if (!lh) lh = 1;
            if (swizzled) {
                tex_swizzle_masks(lw, lh, &mask_x, &mask_y);
                tex_swizzle_tables(mask_x, mask_y, lw, lh);
            }
            bits[level] = dec + doff;
            for (y = 0; y < lh; y++) {
                uint32_t *row = (uint32_t *)(dec + doff + (size_t)y * lw * 4);
                uint32_t sy = swizzled ? g_swz_y[y] : 0;
                for (x = 0; x < lw; x++) {
                    const uint8_t *p = swizzled
                        ? ls + bpt * (g_swz_x[x] | sy)
                        : ls + y * pitch + x * bpt;
                    uint32_t argb;
                    if (!tex_texel_to_argb(p, color, &argb))
                        argb = 0xFFFF00FFu;   /* undecoded format: obvious magenta */
                    row[x] = argb;
                }
            }
            doff += lw * lh * 4;
            off += lw * lh * bpt;
        }
        hr = d3d8_CreateTextureWithData(w, h, levels, XFMT_LIN_A8R8G8B8, bits, &tex);
        if (FAILED(hr) || !tex) return NULL;
    }

    {
        /* XBOX_TEX_RAW=<dir> (diagnostic): the guest bytes of each
         * decoded texture (whole mip chain, as read) to
         * <dir>/<offset>_c<colour>_<w>x<h>_L<levels>.raw, for an offline
         * decode independent of this one. XBOX_TEX_RAW_COLORS=05,06,0C
         * limits the colour formats; XBOX_TEX_RAW_FROM=<present> starts
         * there (the race, not the menus); at most 2000 writes. */
        static int init;
        static const char *dir;
        static char colors[64];
        static unsigned rn, from;
        if (!init) {
            const char *c = getenv("XBOX_TEX_RAW_COLORS");
            init = 1; dir = getenv("XBOX_TEX_RAW");
            if (getenv("XBOX_TEX_RAW_FROM")) from = (unsigned)atoi(getenv("XBOX_TEX_RAW_FROM"));
            if (c) { char *e; const char *q = c; while (*q) { unsigned long v = strtoul(q, &e, 16); if (e == q) break; if (v < 64) colors[v] = 1; q = *e ? e + 1 : e; } }
            else memset(colors, 1, sizeof colors);
        }
        if (dir && tex && rn < 2000 && d3d8_PresentSeq() >= from && color < 64 && colors[color]) {
            uint32_t n = dxt ? total : (tex_is_swizzled(color) ? total : 0);
            const uint8_t *raw = n ? va_ptr(offset, n) : NULL;
            if (raw) {
                char path[600];
                FILE *f;
                snprintf(path, sizeof path, "%s/%08X_c%02X_%ux%u_L%u.raw", dir, offset, (unsigned)color, w, h, levels);
                if ((f = fopen(path, "wb")) != NULL) { fwrite(raw, 1, n, f); fclose(f); rn++; }
            }
        }
    }
    {
        const char *pre = getenv("XBOX_TEX_DUMP");
        static unsigned dn = 0;
        D3DLOCKED_RECT dr;
        /* The decoded level 0 (the texture keeps no copy to lock);
         * DXT textures, not BGRA, are not dumped. */
        dr.pBits = dec;
        dr.Pitch = (INT)(w * 4);
        if (pre && tex && dn < 40 && dec) {
            char path[512];
            FILE *f;
            unsigned row = (w * 3 + 3) & ~3u, imgsz = row * h, y, x;
            unsigned char hdr[54];
            snprintf(path, sizeof path, "%s%02u_%08X_c%02X_%ux%u.bmp",
                     pre, dn++, offset, (unsigned)color, w, h);
            f = fopen(path, "wb");
            if (f) {
                memset(hdr, 0, sizeof hdr);
                hdr[0] = 'B'; hdr[1] = 'M';
                *(unsigned *)(hdr + 2)  = 54 + imgsz;
                *(unsigned *)(hdr + 10) = 54;
                *(unsigned *)(hdr + 14) = 40;
                *(int *)(hdr + 18) = (int)w;
                *(int *)(hdr + 22) = (int)h;
                *(unsigned short *)(hdr + 26) = 1;
                *(unsigned short *)(hdr + 28) = 24;
                *(unsigned *)(hdr + 34) = imgsz;
                fwrite(hdr, 1, sizeof hdr, f);
                for (y = 0; y < h; y++) {
                    const unsigned char *sp =
                        (const unsigned char *)dr.pBits + (h - 1 - y) * dr.Pitch;
                    unsigned char pad[4] = {0, 0, 0, 0};
                    /* Premultiply by alpha: a font atlas is white RGB with
                     * the glyph shape entirely in the alpha channel, so an
                     * RGB-only dump is a blank white square. */
                    for (x = 0; x < w; x++) {
                        unsigned a = sp[x * 4 + 3];
                        unsigned char px[3];
                        px[0] = (unsigned char)((sp[x * 4 + 0] * a) / 255);
                        px[1] = (unsigned char)((sp[x * 4 + 1] * a) / 255);
                        px[2] = (unsigned char)((sp[x * 4 + 2] * a) / 255);
                        fwrite(px, 1, 3, f);
                    }
                    fwrite(pad, 1, row - w * 3, f);
                }
                fclose(f);
                fprintf(stderr, "  [TEX] %ux%u color %02X from %08X tex=%p -> %s\n",
                        w, h, (unsigned)color, offset, (void *)tex, path);
                fflush(stderr);
            }
        }
    }

    {   /* XBOX_TEXUP_LOG=1 (diagnostic): every texture decoded, for pairing
         * with a RAM dump (savemem.py) and checking its mip levels offline. */
        static int on = -1;
        if (on < 0) { const char *e = getenv("XBOX_TEXUP_LOG"); on = e && e[0] == '1'; }
        if (on)
            fprintf(stderr, "[TEXUP] off %08X fmt %08X color %02X %ux%u levels %u bytes %u\n",
                    offset, fmt, (unsigned)color, w, h, levels, total);
    }
    {
        /* The guest texture is drawn until its HD copy, if the pack
         * has one (XBOX_HD_TEXTURES), is loaded and swapped in by texcache_find.
         * Linear images (render targets, video frames) never. */
        HdJob *job = NULL;
        int gate = -1;
        int cm = 0;
        {   /* Custom map pictures (nv2a_cmtex.h): a tagged texture, or the
             * venue screen's video while a custom map is chosen, shows the
             * host's picture; nothing else is looked up for it. */
            uint32_t n0 = tex_level_bytes(color, w, h, 0);
            IDirect3DTexture8 *pic = cmtex_lookup(offset, va_ptr(offset, n0 < 64 ? n0 : 64), n0 < 64 ? n0 : 64, w, h);
            if (pic) {
                tex->lpVtbl->Release(tex);
                tex = pic;
                cm = 1;
            }
        }
        if (!cm && !linear && modtex_wants(w, h)) {
            /* Texture mods (nv2a_modtex.h): a texture a mod replaces, matched
             * by the key of its level-0 bytes, shows the mod's picture;
             * nothing else is looked up for it. */
            uint32_t n0 = tex_level_bytes(color, w, h, 0);
            const uint8_t *l0 = va_ptr(offset, n0);
            IDirect3DTexture8 *mt = l0 ? modtex_lookup(hdtex_key(l0, n0), w, h) : NULL;
            if (mt) {
                tex->lpVtbl->Release(tex);
                tex = mt;
                cm = 1;
            }
        }
        if (fresh) {
            hd_alt_keep(tex);                /* not cached: the reference frame */
            hd_alt_memo_put(offset, fmt, sig, tex);
        } else {
            /* Button icons (XBOX_BUTTON_ICONS): a button atlas is swapped at
             * once for its composed copy; nothing else is looked up for it. */
            IDirect3DTexture8 *icons = NULL;
            if (!cm && !linear && btnicons_on()) {
                uint32_t n0 = tex_level_bytes(color, w, h, 0);
                icons = btnicons_compose(va_ptr(offset, n0), n0, w, h, color, dec);
                if (icons) {
                    tex->lpVtbl->Release(tex);
                    tex = icons;
                }
            }
            if (!cm && !icons && !linear && hdtex_on()) {
                uint32_t n0 = tex_level_bytes(color, w, h, 0);
                job = hdtex_request(va_ptr(offset, n0), n0, w, h, levels, &gate);
            }
            {   /* fork: a light texture? (only with the bloom or the speed effect) */
                int light = 0;
                uint64_t lkey = 0;
                if (!linear && d3d8_lights_wanted()) {
                    uint32_t n0 = tex_level_bytes(color, w, h, 0);
                    light = lighttex_is_light(va_ptr(offset, n0), n0, &lkey);
                }
                g_pg.tex[stage].light = light;
                g_pg.tex[stage].lkey = lkey;
                texcache_put(offset, fmt, sig, tex, job, gate, light, lkey);
            }
        }
    }
    tex_scratch_trim();
    g_pg.tex[stage].d3d        = tex;
    g_pg.tex[stage].d3d_offset = offset;
    g_pg.tex[stage].d3d_format = fmt;

    {
        static int told = 0;
        if (told < 12) {
            uint32_t dummy_fmt, dummy_bb;
            told++;
            fprintf(stderr, "[PGRAPH-D3D11] texture stage %d: %ux%u color=0x%02X %s "
                            "from 0x%08X\n", stage, w, h, color,
                    tex_dxt_format(color, &dummy_fmt, &dummy_bb) ? "DXT"
                        : (tex_is_swizzled(color) ? "swizzled" : "linear"),
                    offset);
            fflush(stderr);
        }
    }
    return tex;
}

/* XBOX_FIX_PUMP_RSKIP, default 1; 0 = every call as before: a D3D8
 * render state or texture stage state that the device already holds is not
 * set again. dev_SetRenderState and dev_SetTextureStageState (d3d8_device.c)
 * only store the value, and the first counts the call for a log line; none
 * of the render states set here lies in the range that marks the combiners
 * dirty (D3DRS_PSALPHAINPUTS0..D3DRS_PSINPUTTEXTURE, 200..253). The device's
 * own arrays are compared, so whatever else wrote them in between is seen.
 * Decided once per draw (apply_draw_state); off on the frames
 * XBOX_FIX_PUMP_ALT turns the pump optimizations off. */
extern const DWORD *d3d8_GetRenderStates(void);
extern const DWORD *d3d8_GetTSS(DWORD stage);
static int g_rskip;

static int pump_rskip_on(void) { return (d3d8_pump_flags() & PF_RSKIP) != 0; }   /* XBOX_FIX_PUMP_RSKIP */

/* 256 render states, 4 stages of 32 stage states: the arrays the device
 * keeps (MAX_RENDER_STATES, MAX_TEXTURE_STAGES, MAX_TSS_STATES in
 * d3d8_device.c); anything beyond them is passed on as before. */
static void rs_set(IDirect3DDevice8 *dev, D3DRENDERSTATETYPE s, DWORD v)
{
    static const DWORD *rs;
    if (g_rskip) {
        if (!rs) rs = d3d8_GetRenderStates();
        if (rs && (DWORD)s < 256 && rs[s] == v) {
            if (g_perf_detail) perf_count(PC_RSKIP, 1);    /* a call per write costs about what it saves */
            return;
        }
    }
    dev->lpVtbl->SetRenderState(dev, s, v);
}

static void tss_set(IDirect3DDevice8 *dev, DWORD st, D3DTEXTURESTAGESTATETYPE t, DWORD v)
{
    if (g_rskip && st < 4 && (DWORD)t < 32) {
        static const DWORD *tp[4];      /* the device's static arrays, asked once (as rs above) */
        const DWORD *tss = tp[st] ? tp[st] : (tp[st] = d3d8_GetTSS(st));
        if (tss && tss[t] == v) {
            if (g_perf_detail) perf_count(PC_RSKIP, 1);    /* XBOX_PERF_DETAIL only, as above */
            return;
        }
    }
    dev->lpVtbl->SetTextureStageState(dev, st, t, v);
}

/* prog: called by draw_program, which sets ZENABLE, FOGENABLE,
 * SPECULARENABLE, STENCILENABLE, COLORWRITEENABLE, ALPHABLENDENABLE,
 * SRCBLEND and DESTBLEND again right after, unconditionally, before anything
 * reads them: with XBOX_FIX_PUMP_RSKIP those eight are left to it, so
 * that they do not change twice per draw and its own compare can skip them. */
static void apply_draw_state_ex(IDirect3DDevice8 *dev, int prog)
{
    int all;
    g_rskip = pump_rskip_on();
    all = !(prog && g_rskip);
    if (all) rs_set(dev, D3DRS_ZENABLE, FALSE);
    rs_set(dev, D3DRS_LIGHTING, FALSE);
    rs_set(dev, D3DRS_CULLMODE, D3DCULL_NONE);
    if (all) {
        rs_set(dev, D3DRS_FOGENABLE, FALSE);
        rs_set(dev, D3DRS_SPECULARENABLE, FALSE);
        rs_set(dev, D3DRS_STENCILENABLE, FALSE);
        rs_set(dev, D3DRS_COLORWRITEENABLE, 0xF);
    }
    /* XBOX_TEST_NOBLEND=1 forces blending off. Every draw here uses
     * SRCALPHA/INVSRCALPHA, so a source alpha of zero makes the draw a no-op
     * and is indistinguishable from "the draw never happened" when all you can
     * see is the frame buffer. This separates the two. Diagnostic; default on
     * (i.e. blending enabled) so behaviour is unchanged unless asked for. */
    {
        static int noblend = -1;
        if (noblend < 0) {
            const char *e = getenv("XBOX_TEST_NOBLEND");
            noblend = (e && e[0] == '1') ? 1 : 0;
        }
        if (all) rs_set(dev, D3DRS_ALPHABLENDENABLE, noblend ? FALSE : TRUE);
    }
    if (all) {
        rs_set(dev, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        rs_set(dev, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    }
    dev->lpVtbl->SetVertexShader(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    /* Sample the title's own texture when it has bound one. Stage 0 is
     * enabled by SET_TEXTURE_CONTROL0 bit 30; without that, or when the
     * format is one we cannot decode yet, fall back to vertex colour so the
     * geometry still shows rather than vanishing. */
    {
        IDirect3DTexture8 *t = g_pg.tex[0].enabled ? tex_upload(dev, 0) : NULL;
        if (t) {
            set_texture(dev, 0, t);
            tss_set(dev, 0, 1, 4 /*COLOROP   = MODULATE*/);
            tss_set(dev, 0, 2, 2 /*COLORARG1 = TEXTURE*/);
            tss_set(dev, 0, 3, 0 /*COLORARG2 = DIFFUSE*/);
            tss_set(dev, 0, 4, 4 /*ALPHAOP   = MODULATE*/);
            tss_set(dev, 0, 5, 2 /*ALPHAARG1 = TEXTURE*/);
            tss_set(dev, 0, 6, 0 /*ALPHAARG2 = DIFFUSE*/);
            /* The title's own address modes (checked against xemu): clamping
             * every texture smeared the wrapped ones. */
            {
                uint32_t au = g_pg.tex[0].address & 0xF, av = (g_pg.tex[0].address >> 8) & 0xF;
                tss_set(dev, 0, 13, au >= 1 && au <= 4 ? au : 3 /*ADDRESSU*/);
                tss_set(dev, 0, 14, av >= 1 && av <= 4 ? av : 3 /*ADDRESSV*/);
            }
        } else {
            set_texture(dev, 0, NULL);
            tss_set(dev, 0, 1, 2 /*COLOROP  = SELECTARG1*/);
            tss_set(dev, 0, 2, 0 /*COLORARG1 = DIFFUSE*/);
            tss_set(dev, 0, 4, 2 /*ALPHAOP  = SELECTARG1*/);
            tss_set(dev, 0, 5, 0 /*ALPHAARG1 = DIFFUSE*/);
        }
    }
}

static void apply_draw_state(IDirect3DDevice8 *dev) { apply_draw_state_ex(dev, 0); }

/* ══════════════════════════════════════════════════════════════════════
 * Vertex-program draws
 *
 * After START skips the attract movie, the title's frontend draws its 3D
 * scene as indexed geometry (ARRAY_ELEMENT16, ~8 M commands in 30 s) in
 * object space, transformed by a vertex program. Neither was implemented:
 * the indices were dropped and positions would have been read as screen
 * coordinates. This path runs the program on the CPU (nv2a_vsh_cpu.c) for
 * each vertex, which yields screen-space positions -- the Xbox D3D runtime
 * folds the viewport transform into every program -- and feeds the existing
 * XYZRHW draw.
 *
 * XBOX_VSH_CPU=0 turns it off; XBOX_VSH_LOG=1 prints each new program.
 * ══════════════════════════════════════════════════════════════════════ */

static struct {
    unsigned prog_draws, prog_verts, prog_tris, culled_w, raw_indexed, decoded;
    unsigned z_neg, z_over, xy_off, w_neg;   /* per report window */
} g_vs;

static void idx_push(uint32_t v)
{
    if (g_pg.idx_count == g_pg.idx_cap) {
        uint32_t cap = g_pg.idx_cap ? g_pg.idx_cap * 2 : 4096;
        uint32_t *n = (uint32_t *)realloc(g_pg.idx, cap * sizeof *n);
        if (!n) return;
        g_pg.idx = n;
        g_pg.idx_cap = cap;
    }
    g_pg.idx[g_pg.idx_count++] = v;
    if (v < g_pg.idx_lo) g_pg.idx_lo = v;       /* kept for gpu_prepare */
    if (v > g_pg.idx_hi) g_pg.idx_hi = v;
}

/* A new, empty index list (BEGIN, END). */
static void idx_reset(void)
{
    g_pg.idx_count = 0;
    g_pg.idx_lo = 0xFFFFFFFFu;
    g_pg.idx_hi = 0;
}

/* XBOX_FIX_PUMP_IDX, default 1; 0 = one call per word as before:
 * whole runs of index words and of transform constants in one call from the
 * push-buffer parser (nv2a_live_pb.c) instead of one pgraph_d3d11_method per
 * word -- about half the title's ~84,000 method words per image are index
 * words. Same values, same order, same counters; the smallest / largest
 * index is kept as the list grows, so gpu_prepare does not scan it again.
 * Off on the frames XBOX_FIX_PUMP_ALT turns the pump optimizations off. */
static int pump_idx_on(void) { return (d3d8_pump_flags() & PF_IDX) != 0; }   /* XBOX_FIX_PUMP_IDX */

int pgraph_d3d11_index16_run(int subchannel, const uint32_t *w, uint32_t n)
{
    uint32_t need, i, lo, hi, *dst;
    if (!g_pg.initialized || subchannel != 0 || n == 0 || !pump_idx_on())
        return 0;
    need = g_pg.idx_count + 2u * n;
    if (need > g_pg.idx_cap) {          /* the capacities idx_push would reach */
        uint32_t cap = g_pg.idx_cap ? g_pg.idx_cap : 4096;
        uint32_t *nb;
        while (cap < need) cap *= 2;
        nb = (uint32_t *)realloc(g_pg.idx, cap * sizeof *nb);
        if (!nb) return 0;              /* one word at a time, as before */
        g_pg.idx = nb;
        g_pg.idx_cap = cap;
    }
    dst = g_pg.idx + g_pg.idx_count;
    lo = g_pg.idx_lo;
    hi = g_pg.idx_hi;
    for (i = 0; i < n; i++) {           /* two 16-bit indices per word, low half first */
        uint32_t a = w[i] & 0xFFFFu, b = w[i] >> 16;
        dst[2 * i] = a;
        dst[2 * i + 1] = b;
        if (a < lo) lo = a;
        if (a > hi) hi = a;
        if (b < lo) lo = b;
        if (b > hi) hi = b;
    }
    g_pg.idx_count = need;
    g_pg.idx_lo = lo;
    g_pg.idx_hi = hi;
    g_pg.stats.methods_handled += n;
    return 1;
}

/* The words of an incrementing run from SET_TRANSFORM_CONSTANT + 4 * k,
 * as pgraph_d3d11_method would take them one by one; returns how many were
 * taken (those that stay inside the 32-word register window), 0 = none. */
uint32_t pgraph_d3d11_xfconst_run(int subchannel, uint32_t method, const uint32_t *w, uint32_t n)
{
    uint32_t slot, i;
    if (!g_pg.initialized || subchannel != 0 || n == 0 || !pump_idx_on() ||
        method < NV097_SET_TRANSFORM_CONSTANT || method > NV097_SET_TRANSFORM_CONSTANT + 0x7C)
        return 0;
    slot = (method - NV097_SET_TRANSFORM_CONSTANT) / 4;
    if (n > 32u - slot) n = 32u - slot;
    for (i = 0; i < n; i++, slot++) {
        if (g_pg.const_load < VSHCPU_CONSTANTS) {
            vc_set(&g_pg.vconst[g_pg.const_load][slot % 4], w[i]);
            if (slot % 4 == 3)
                g_pg.const_load++;
        }
    }
    g_pg.stats.methods_handled += n;
    if (g_perf_detail) g_mg_brk = 1;    /* a state write (merge count, XBOX_PERF_DETAIL) */
    return n;
}

/* A vertex stream's offset / format set (SET_VERTEX_DATA_ARRAY_OFFSET /
 * _FORMAT + 4 * slot): one place for the word-by-word path and the runs, so
 * that the first eight of each are logged once, as before. */
static void va_offset_set(uint32_t slot, uint32_t param)
{
    static int logged = 0;
    g_pg.vattr[slot].offset = param;
    if (logged < 8) {
        logged++;
        fprintf(stderr, "[PGRAPH-D3D11] bind attr %u offset=0x%08X "
                "(format currently 0x%08X)\n", slot, param, g_pg.vattr[slot].format);
        fflush(stderr);
    }
}

static void va_format_set(uint32_t slot, uint32_t param)
{
    static int logged = 0;
    g_pg.vattr[slot].format = param;
    if (logged < 8) {
        logged++;
        fprintf(stderr, "[PGRAPH-D3D11] attr %u format=0x%08X "
                "(type %u size %u stride %u)\n", slot, param,
                param & 0xF, (param >> 4) & 0xF, (param >> 8) & 0xFFFFFF);
        fflush(stderr);
    }
}

/* XBOX_FIX_PUMP_IDX: an incrementing run of plain register words from
 * `method` taken in one call, as pgraph_d3d11_method would take them one by
 * one -- transform constants and program words, vertex stream offsets and
 * formats, attribute constants (SET_VERTEX_DATA4F_M): about a third of the
 * title's words after the indices. Same stores in the same order, same
 * counters and log lines. Returns how many words it took from the front of
 * the run (those inside the method's array), 0 = none: the caller goes on
 * word by word. */
uint32_t pgraph_d3d11_run(int subchannel, uint32_t method, const uint32_t *w, uint32_t n)
{
    uint32_t i, slot;
    if (!g_pg.initialized || subchannel != 0 || n == 0 || !pump_idx_on())
        return 0;
    if (method >= NV097_SET_TRANSFORM_CONSTANT && method <= NV097_SET_TRANSFORM_CONSTANT + 0x7C)
        return pgraph_d3d11_xfconst_run(subchannel, method, w, n);
    if (method >= NV097_SET_TRANSFORM_PROGRAM && method <= NV097_SET_TRANSFORM_PROGRAM + 0x7C) {
        slot = (method - NV097_SET_TRANSFORM_PROGRAM) / 4;
        if (n > 32u - slot) n = 32u - slot;
        for (i = 0; i < n; i++, slot++) {
            if (g_pg.prog_load < VSHCPU_SLOTS) {
                g_pg.prog[g_pg.prog_load][slot % 4] = w[i];
                g_pg.prog_dirty = 1;
                if (slot % 4 == 3)
                    g_pg.prog_load++;
            }
        }
        if (g_perf_detail) g_mg_brk = 1;
    } else if (method >= NV2A_VA_OFFSET_BASE && method < NV2A_VA_OFFSET_BASE + NV2A_VA_SLOTS * 4) {
        slot = (method - NV2A_VA_OFFSET_BASE) >> 2;
        if (n > NV2A_VA_SLOTS - slot) n = NV2A_VA_SLOTS - slot;
        for (i = 0; i < n; i++)
            va_offset_set(slot + i, w[i]);           /* stream offsets: no break of the merge count */
    } else if (method >= NV2A_VA_FORMAT_BASE && method < NV2A_VA_FORMAT_BASE + NV2A_VA_SLOTS * 4) {
        slot = (method - NV2A_VA_FORMAT_BASE) >> 2;
        if (n > NV2A_VA_SLOTS - slot) n = NV2A_VA_SLOTS - slot;
        for (i = 0; i < n; i++)
            va_format_set(slot + i, w[i]);
        if (g_perf_detail) g_mg_brk = 1;
    } else if (method >= NV097_SET_VERTEX_DATA4F_M && method <= NV097_SET_VERTEX_DATA4F_M + 0xFC) {
        slot = (method - NV097_SET_VERTEX_DATA4F_M) / 4;
        if (n > 64u - slot) n = 64u - slot;
        va_const_init();
        for (i = 0; i < n; i++, slot++)
            g_pg.vattr_const[slot / 4][slot % 4] = u2f(w[i]);
        if (g_perf_detail) g_mg_brk = 1;
    } else
        return 0;
    g_pg.stats.methods_handled += n;
    return n;
}

/* One attribute as a vertex program reads it: absent components default to
 * (0,0,0,1) and a disabled array reads the attribute's constant register. */
static void va_fetch4(int attr, uint32_t idx, float o[4])
{
    uint32_t fmt    = g_pg.vattr[attr].format;
    uint32_t type   = fmt & 0x0Fu;
    uint32_t size   = (fmt >> 4) & 0x0Fu;
    uint32_t stride = (fmt >> 8) & 0xFFFFFFu;
    const uint8_t *p;
    uint32_t k;

    va_const_init();
    if (size == 0) {
        memcpy(o, g_pg.vattr_const[attr], 4 * sizeof(float));
        return;
    }
    o[0] = o[1] = o[2] = 0.0f;
    o[3] = 1.0f;
    p = va_ptr(g_pg.vattr[attr].offset + idx * stride, 16);
    if (!p)
        return;
    if (g_plag.patch && stride == 0) {  /* XBOX_PUMPLAG: the block as the title drew the part */
        uint32_t off = (g_pg.vattr[attr].offset & 0x0FFFFFFFu) - (g_plag.cb & 0x0FFFFFFFu);
        if (off + 16u <= 0xE0u) p = g_plag.patch + off;
    }
    switch (type) {
    case NV2A_VA_TYPE_F:
        for (k = 0; k < size && k < 4; k++) {
            uint32_t bits;
            memcpy(&bits, p + k * 4, 4);
            o[k] = u2f(bits);
        }
        break;
    case NV2A_VA_TYPE_UB_D3D:
        /* D3DCOLOR byte order (B,G,R,A): the hardware swaps red and blue. */
        for (k = 0; k < size && k < 4; k++)
            o[k] = (float)p[k] / 255.0f;
        if (size >= 3) { float t = o[0]; o[0] = o[2]; o[2] = t; }
        break;
    case NV2A_VA_TYPE_UB_OGL:
        for (k = 0; k < size && k < 4; k++)
            o[k] = (float)p[k] / 255.0f;
        break;
    case NV2A_VA_TYPE_S1:
        for (k = 0; k < size && k < 4; k++) {
            int16_t v;
            memcpy(&v, p + k * 2, 2);
            o[k] = (float)v / 32767.0f;
        }
        break;
    case NV2A_VA_TYPE_S32K:
        for (k = 0; k < size && k < 4; k++) {
            int16_t v;
            memcpy(&v, p + k * 2, 2);
            o[k] = (float)v;
        }
        break;
    case NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_CMP: {
        /* Packed normal: x 11 bits, y 11 bits, z 10 bits, all signed. */
        uint32_t v;
        int32_t x, y, z;
        memcpy(&v, p, 4);
        x = (int32_t)(v << 21) >> 21;
        y = (int32_t)(v << 10) >> 21;
        z = (int32_t)v >> 22;
        o[0] = (float)x / 1023.0f;
        o[1] = (float)y / 1023.0f;
        o[2] = (float)z / 511.0f;
        break;
    }
    default:
        break;
    }
}

static int vsh_active(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("XBOX_VSH_CPU");
        enabled = !(e && e[0] == '0');
    }
    if (!enabled || g_pg.xf_mode != 2)
        return 0;
    if (g_pg.prog_dirty) {
        g_pg.prog_dirty = 0;
        double pt = g_perf_on ? perf_now() : 0.0;
        g_pg.prog_len = vshcpu_decode((const uint32_t (*)[4])g_pg.prog,
                                      (int)g_pg.prog_start, g_pg.prog_dec);
        if (g_perf_on) perf_add(PZ_VSDEC, perf_now() - pt);
        g_vs.decoded++;
        if (g_perf_on) perf_count(PC_DECODE, 1);
        {
            /* Which inputs the program reads: fetching all 16 attributes per
             * vertex was most of the per-vertex cost, and most programs read
             * three or four. One function with the shader prewarm
             * thread (nv2a_vsh_cpu.h). */
            int wc;
            g_pg.prog_hash = vshcpu_digest(g_pg.prog_dec, g_pg.prog_len, &g_pg.prog_inputs, &wc);
            g_pg.prog_writes_c = (uint8_t)wc;
            /* A program that stores to constant memory runs on the CPU
             * only (gpu_prepare) and its stores bypass vc_set: every constant
             * counts as changed until the next GPU draw, which can only come
             * after another program is decoded here. */
            if (g_pg.prog_writes_c)
                memset(g_pg.vdirty, 0xFF, sizeof g_pg.vdirty);
        }
        {
            static int log = -1;
            if (log < 0) { const char *e = getenv("XBOX_VSH_LOG"); log = e && e[0] == '1'; }
            if (log && g_vs.decoded <= 40) {
                int k;
                fprintf(stderr, "[VSH] program at slot %u: %d instructions\n",
                        g_pg.prog_start, g_pg.prog_len);
                for (k = 0; k < g_pg.prog_len; k++) {
                    char b[200];
                    vshcpu_format(&g_pg.prog_dec[k], b, sizeof b);
                    fprintf(stderr, "[VSH]   %2d %s\n", k, b);
                }
                fflush(stderr);
            }
        }
    }
    return g_pg.prog_len > 0;
}

/* Run the program for one vertex. Returns 0 when the vertex is behind the
 * eye (w <= 0): the hardware clips those, and a pre-transformed draw cannot.
 *
 * Program-path vertex: everything the NV2A pixel pipeline reads --
 * screen position + rhw, oD0, oD1, the fog factor and all four texture
 * coordinates as float4 (projective lookups divide by w). d3d8_nv2a.c's
 * vertex shader consumes exactly this layout. */
typedef struct {
    float x, y, z, rhw;
    float d0[4], d1[4];
    float fog;
    float t[4][4];
} ProgVertex;

/* Fog factor from the program's oFog.x, per xemu's vsh.c for vertex-program
 * mode: linear f = p0 + d*p1 - 1; exp f = p0 + 2^(16*d*p1) - 1.5; exp2
 * f = p0 + 2^(-32*(d*p1)^2) - 1.5; the ABS modes take |d|. With fog off the
 * factor is 1, as in xemu. */
static float vsh_fog_factor(float d)
{
    float f;
    const float p0 = g_pg.fog_param[0], p1 = g_pg.fog_param[1];
    if (!g_pg.fog_enable)
        return 1.0f;
    switch (g_pg.fog_mode) {
    case NV097_SET_FOG_MODE_V_LINEAR_ABS:
        d = fabsf(d);
        /* fallthrough */
    case NV097_SET_FOG_MODE_V_LINEAR:
        if (isinf(d)) d = 0.0f;
        f = p0 + d * p1 - 1.0f;
        break;
    case NV097_SET_FOG_MODE_V_EXP_ABS:
        d = fabsf(d);
        f = p0 + exp2f(d * p1 * 16.0f) - 1.5f;
        break;
    case NV097_SET_FOG_MODE_V_EXP:
        if (isinf(d)) d = 0.0f;
        f = p0 + exp2f(d * p1 * 16.0f) - 1.5f;
        break;
    case NV097_SET_FOG_MODE_V_EXP2:
    case NV097_SET_FOG_MODE_V_EXP2_ABS:
        f = p0 + exp2f(-d * d * p1 * p1 * 32.0f) - 1.5f;
        break;
    default:
        return 1.0f;
    }
    if (!(f == f)) return 1.0f;
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

static int vsh_vertex(uint32_t idx, ProgVertex *ov, float *psize)
{
    float in[16][4], out[VSHCPU_OUT_REGS][4], w;
    int a;
    for (a = 0; a < 16; a++) {
        if (g_pg.prog_inputs & (1u << a))
            va_fetch4(a, idx, in[a]);
        else
            in[a][0] = in[a][1] = in[a][2] = 0.0f, in[a][3] = 1.0f;
    }
    vshcpu_run(g_pg.prog_dec, g_pg.prog_len, (const float (*)[4])in, g_pg.vconst, out);

    w = out[VSHCPU_OUT_POS][3];
    ov->x = truncf(out[VSHCPU_OUT_POS][0] * 16.0f) / 16.0f;
    ov->y = truncf(out[VSHCPU_OUT_POS][1] * 16.0f) / 16.0f;
    ov->z = (g_pg.clip_max > 0.0f) ? out[VSHCPU_OUT_POS][2] / g_pg.clip_max
                                   : out[VSHCPU_OUT_POS][2];
    if (ov->z < 0.0f) g_vs.z_neg++;
    else if (ov->z > 1.0f) g_vs.z_over++;
    if (ov->x < -64.0f || ov->x > 704.0f || ov->y < -64.0f || ov->y > 544.0f) g_vs.xy_off++;
    if (w <= 0.0f) g_vs.w_neg++;
    /* Near-plane clipping, as xemu's vsh-prog.c: keep w's sign,
     * clamp it away from zero and infinity, and let the rasteriser clip in
     * homogeneous space -- d3d8_nv2a.c's VS multiplies x, y, z back by w.
     * Triangles with a vertex behind the eye used to be dropped whole, so
     * any surface running past the camera (floors, the course) lost every
     * triangle that crossed the eye plane. */
    if (w >= 0.0f) { if (w < 5.421011e-20f) w = 5.421011e-20f; if (w > 1.8446744e19f) w = 1.8446744e19f; }
    else           { if (w > -5.421011e-20f) w = -5.421011e-20f; if (w < -1.8446744e19f) w = -1.8446744e19f; }
    ov->rhw = 1.0f / w;
    memcpy(ov->d0, out[VSHCPU_OUT_D0], sizeof ov->d0);
    memcpy(ov->d1, out[VSHCPU_OUT_D1], sizeof ov->d1);
    {
        /* Colours as xemu hands them to the pixel stage: NaN -> 1; oD1 only
         * with SET_SPECULAR_ENABLE (else 0,0,0,1), and its alpha only with
         * SET_LIGHT_CONTROL's ALPHA_FROM_MATERIAL_SPECULAR (else 1). */
        int c;
        for (c = 0; c < 4; c++) {
            if (ov->d0[c] != ov->d0[c]) ov->d0[c] = 1.0f;
            if (ov->d1[c] != ov->d1[c]) ov->d1[c] = 1.0f;
        }
        if (!g_pg.specular_enable) {
            ov->d1[0] = ov->d1[1] = ov->d1[2] = 0.0f;
            ov->d1[3] = 1.0f;
        } else if (!(g_pg.light_control & (1u << 17))) {
            ov->d1[3] = 1.0f;
        }
    }
    ov->fog = vsh_fog_factor(out[VSHCPU_OUT_FOG][0]);
    memcpy(ov->t, out[VSHCPU_OUT_T0], sizeof ov->t);   /* oT0..oT3 are consecutive */
    if (psize)
        *psize = g_pg.point_params_enable ? out[VSHCPU_OUT_PTS][0] * d3d8_PointZoom()
                                          : (g_pg.point_size ? g_pg.point_size / 8.0f : 1.0f);
    /* Only a vertex the rasteriser cannot place is unusable now. */
    return isfinite(ov->x) && isfinite(ov->y) && isfinite(ov->z) && isfinite(ov->rhw);
}

/* Expand an NV2A primitive over `n` vertices into a D3D list, dropping any
 * triangle with a vertex behind the eye. Returns the output vertex count. */
static uint32_t assemble(uint32_t mode, const ProgVertex *v, const uint8_t *ok,
                         uint32_t n, ProgVertex *dst, int *prim)
{
    uint32_t o = 0, i;
    /* XBOX_VSH_KEEPW=1 (diagnostic) keeps triangles with a vertex at w <= 0. */
    static int keepw = -1;
    if (keepw < 0) { const char *e = getenv("XBOX_VSH_KEEPW"); keepw = e && e[0] == '1'; }
    #define TRI(a, b, c) do { \
        if (keepw || (ok[a] && ok[b] && ok[c])) { dst[o++] = v[a]; dst[o++] = v[b]; dst[o++] = v[c]; } \
        else g_vs.culled_w++; } while (0)
    switch (mode) {
    case 1:                                     /* points */
    case 2:                                     /* lines */
    case 3: case 4:                             /* line loop / strip */
        *prim = nv2a_draw_mode_to_d3d(mode);
        for (i = 0; i < n; i++) dst[o++] = v[i];
        return o;
    case 5:                                     /* triangles */
        for (i = 0; i + 2 < n; i += 3) TRI(i, i + 1, i + 2);
        break;
    case 6:                                     /* triangle strip */
        for (i = 0; i + 2 < n; i++) {
            if (i & 1) TRI(i + 1, i, i + 2);
            else       TRI(i, i + 1, i + 2);
        }
        break;
    case 7:                                     /* triangle fan */
    case 10:                                    /* polygon */
        for (i = 1; i + 1 < n; i++) TRI(0, i, i + 1);
        break;
    case 8:                                     /* quads */
        for (i = 0; i + 3 < n; i += 4) { TRI(i, i + 1, i + 2); TRI(i, i + 2, i + 3); }
        break;
    case 9:                                     /* quad strip */
        for (i = 0; i + 3 < n; i += 2) { TRI(i, i + 1, i + 3); TRI(i, i + 3, i + 2); }
        break;
    default:
        break;
    }
    #undef TRI
    *prim = D3DPT_TRIANGLELIST;
    return o;
}

/* NV2A zpass pixel counter and reports (fork).
 *
 * The title's D3D brackets each visibility test (LensFX's sun, MeshDrawMode_
 * VisibilityTestedMesh) with CLEAR_REPORT_VALUE(1) + SET_ZPASS_PIXEL_COUNT_
 * ENABLE(1) ... ENABLE(0) + GET_REPORT((addr & 0x2FFFFFF) | 1 << 24), having
 * set the 16-byte report's status word (+0xC) to 0xFFFFFFFF; the GPU then
 * writes {timestamp, value, status 0} at that physical address (reports live
 * in MmAllocateContiguousMemoryEx(.., 0xFFFFFF, ..) pages, below 16 MB, so
 * the DMA offset is the physical address). D3DDevice_GetVisibilityTestResult
 * (0x169010) reads status/value; Render_ReadVisibilityTestResult spins up to
 * 0x100000 times while the status reads "pending". These methods used to be
 * ignored, and the report pages were not allocated either: no report
 * landed, every test read 0 at once (its wait did not turn), and the lens
 * flare never showed.
 *
 * Each ENABLE(1)..ENABLE(0) span is one D3D11 occlusion query; GET_REPORT
 * queues a report job over the spans counted since the last clear; the pump
 * polls jobs without blocking and writes value then status when all spans
 * are done. Counts are scaled back to title pixels. XBOX_FIX_OCCLUSION=0
 * restores the old behaviour (methods ignored).
 *
 * Gone past: the title reads an image's reports at the start of its
 * next image (LensFX, 0x1046A0), before that image's own tests and before
 * its end. A report still pending when the pump reaches a test or the end of
 * a later image was written after the title had gone past that read: its
 * wait ran out and it took 1 pixel for the test (a faint halo, or the sun
 * cut, for one image), or it did not wait for that report. Each is counted
 * once; the first is logged, the total is in [OCCL] (XBOX_LOG_STATS=1). The
 * count is a lower bound of the reports written late, and no bound of the
 * title's waits that ran out, either way: a report written after the title
 * went on but before the pump reached its next test or end (the poll at the
 * head of a tick comes before the write pointer is read) is not counted, and
 * a report the title did not wait for is. Only the title's own wait loop can
 * count its waits that ran out. It is counted only while the title flips its
 * surfaces (pgraph_d3d11_flipping): on the clear path (menus, videos) an
 * image ends at every clear after draws, several to one of the title's, and
 * the count would mean nothing there.
 *
 * Diagnostic: XBOX_OCCL_LOG=2 logs every report requested and every
 * report written, with its image; [OCCL] (XBOX_LOG_STATS=1) counts the
 * reports requested, written and pending (requested = written + pending at
 * any time: a report lost on the way breaks it), where they were written, and
 * the reports requested with a fence mark (O-B); a third line counts the
 * reports that waited for an older one at their address (Order below), those
 * whose value the scale of the moment of the write would have changed (Scale
 * below: the value written before that fix), and the reports past their mark
 * whose query still said "not yet" without a flush (O-B: a driver that does
 * not have the result by then; they are written at the head, no sooner).
 *
 * Scale: a report's samples are scaled back to title pixels with the
 * scale of its GET_REPORT (d3d8_OcclusionScale then: the target its spans
 * were counted on), not with the one of the moment it is written. A change of
 * anti-aliasing, size or render scale applied at a Present, or a later span
 * begun on a target of another scale, no longer changes a report still
 * pending, and its value no longer depends on where it is written.
 *
 * Sooner (O-B): the poll at the head of the pump's tick comes after the
 * end of the image, its post, the Present's waits and the DXGI Present, all
 * translated in the tick before: a report whose queries the GPU finished
 * during those waited for them all. Each GET_REPORT now also puts a fence
 * mark after its queries (d3d8_OcclusionMark, before the flush that sends
 * them), and the reports whose mark the GPU is past are written at the end
 * of the image too (occ_image_end) and just before the DXGI Present (after
 * its waits: d3d8_sync_set_before_present), on the pump's thread. The fence
 * is read without GetData, which under DXVK may submit when it answers "not
 * yet"; the Signal submits what is queued, as the flush that follows it does,
 * so no submission is added with DXVK's default settings (see
 * d3d8_OcclusionMark for the two cases where one is). The values are those of
 * the head's poll: a finished query's count is final, and the sum, the scale
 * (that of the GET_REPORT, see above), the rounding and the order, value then
 * status, are the same; only the moment they are written changes, and with
 * it the timestamp (the QPC of the write), which the title does not read
 * (0x169010 is called with 0 for it).
 * On by default; XBOX_FIX_OCCL_EARLY=0 (diagnostic): at the head only, as
 * before. With XBOX_FIX_PUMP_ALT=1 (identity test) the reports requested in
 * one presented frame in two get a mark (those with the flush), and only they
 * are written sooner, wherever that falls.
 *
 * Order: the GPU writes the reports in the order of the push buffer.
 * Two reports pending at one address (the title went past the first one and
 * asked again) were written in the order of the table, which a removal
 * reshuffled (the last job took the place of the one written), and a newer
 * report done first was written first: the older one then overwrote it. The
 * jobs are now kept in their order, and a report waits while an older one at
 * its address is pending, wherever it is written: at one address the last
 * value written is the newest's, and no place can write a report ahead of an
 * older one there (with XBOX_FIX_PUMP_ALT=1, an unmarked report is older than
 * the marked one of the next frame). */
#define OCC_SPANS 16
#define OCC_JOBS  64
typedef struct { int h; int refs; int ready; unsigned long long n; } OccSpan;
static OccSpan  g_occ_span[256];
static int      g_occ_open = -1;                 /* span being counted */
static int      g_occ_cur[OCC_SPANS], g_occ_ncur;/* spans since the last clear */
static unsigned long long g_occ_past;            /* reports gone past before they were written */
static unsigned long long g_occ_at[5];           /* written at the tick's head, the image's end, before the DXGI Present;
                                                  * in a Present's wait (S2: removed, 3 stays 0),
                                                  * between two draws (S2b) */
static unsigned long long g_occ_requested, g_occ_marked;   /* reports queued, and those with a fence mark */
static unsigned long long g_occ_held, g_occ_rescaled, g_occ_notyet;   /* third [OCCL] line, see Diagnostic */
static DWORD    g_occ_tid;                       /* the pump's thread (the jobs are its own) */
static struct { uint32_t addr; int span[OCC_SPANS]; int n; LARGE_INTEGER t0; unsigned img; int past;
                unsigned long long mark; float scale; int held, notyet; int halo; } g_occ_job[OCC_JOBS];
static int      g_occ_njob;
/* Above 60 (xbox_occl_older_on): the title no longer waits for a report when
 * an earlier one at its address is recent (xbox_memory_layout.c), so a report
 * keeps its mark after its queries but loses its own flush: its queries go to
 * the GPU with the next submission (the Present, the pump's idle flush, the
 * driver's own), and it is written once the GPU is past its mark, at the
 * image's end, before the DXGI Present or at a tick's head. At a tick's head a
 * report whose mark the GPU is not past is not polled (GetData would submit);
 * past it, GetData as before (a driver that needs that flush still answers).
 * No early sends (S3), no polls between draws (S2b). Without a D3D11 fence (no
 * mark), everything as at 60. */
static int      g_occ_nofence;
static unsigned long long g_occ_lazy;
int xbox_occl_older_on(void);           /* xbox_memory_layout.c */
int xbox_occl_request(const volatile void *report);                            /* xbox_memory_layout.c: */
void xbox_occl_written(int halo, const volatile void *report, uint32_t count); /* each report's halo */
static int      g_s3_prev, g_s3_now, g_s3_sent, g_s3_n;   /* S3: image before tested; this one; its GET_REPORT seen; draws */
static int      s3_on(void);
static void     s3_draw(void);
static unsigned long long g_occ_reports, g_occ_lat_us, g_occ_dropped;
void xbox_occl_wake(void);              /* xbox_memory_layout.c: the title's wait asleep on a status (XBOX_FIX_OCCLWAIT) */
void xbox_occl_wait_report(void);

/* No room for a query, a span or a report: an error, written when it
 * happens (the first 20); the [OCCL] summary is a statistic. */
static void occ_drop(const char *what)
{
    if (g_occ_dropped++ < 20u)
        fprintf(stderr, "[OCCL] %s: dropped\n", what);
}

static int occ_enabled(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("XBOX_FIX_OCCLUSION"); on = !(e && e[0] == '0'); }
    return on;
}

static void occ_unref(int s)
{
    if (s < 0) return;
    if (--g_occ_span[s].refs <= 0) {
        d3d8_OcclusionRelease(g_occ_span[s].h);
        g_occ_span[s].h = -1; g_occ_span[s].refs = 0;
    }
}

static void occ_clear(void)
{
    int i;
    for (i = 0; i < g_occ_ncur; i++) occ_unref(g_occ_cur[i]);
    g_occ_ncur = 0;
}

/* At a test, or at the end of an image: the reports still pending from
 * an earlier image were gone past (see above). */
static void occ_past(void)
{
    int j;
    if (!pgraph_d3d11_flipping()) return;            /* the clear path: see Gone past */
    for (j = 0; j < g_occ_njob; j++) {
        if (g_occ_job[j].past || g_occ_job[j].img == g_pg.frame_no) continue;
        g_occ_job[j].past = 1;
        if (!g_occ_past++) {
            fprintf(stderr, "[OCCL] a visibility test's report gone past before it was written (image %u, at image %u): "
                    "the title went on without it (its wait ran out, or it did not wait for it); counted in [OCCL] "
                    "(XBOX_LOG_STATS=1), a lower bound\n", g_occ_job[j].img, g_pg.frame_no);
            xbox_log_flush();
        }
    }
}

/* XBOX_OCCL_LOG=2 (diagnostic): every report requested and written. */
static int occ_log_all(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("XBOX_OCCL_LOG"); on = e && e[0] == '2'; }
    return on;
}

static void occ_enable(int on)
{
    if (on && g_occ_open < 0) {
        int h = d3d8_OcclusionBegin(), s;
        if (h < 0) { occ_drop("no occlusion query free (256 in use, or none created): span"); return; }
        s = h;                                    /* one span slot per query handle */
        g_occ_span[s].h = h; g_occ_span[s].refs = 1; g_occ_span[s].ready = 0; g_occ_span[s].n = 0;
        g_occ_open = s;
    } else if (!on && g_occ_open >= 0) {
        d3d8_OcclusionEnd(g_occ_span[g_occ_open].h);
        if (g_occ_ncur < OCC_SPANS) g_occ_cur[g_occ_ncur++] = g_occ_open;
        else { occ_unref(g_occ_open); occ_drop("16 spans since the last clear: span"); }
        g_occ_open = -1;
    }
}

static void occ_poll(int at);
static void occ_before_present(void);
static void occ_between_draws(void);
void d3d8_sync_set_before_present(void (*fn)(void));    /* d3d8_sync.h */

/* O-B: on by default; XBOX_FIX_OCCL_EARLY=0 (diagnostic): the reports
 * are written at the head of the pump's tick only. First called at the first
 * report, on the pump's thread. */
static int occ_early_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("XBOX_FIX_OCCL_EARLY");
        on = !(e && e[0] == '0');
        if (on) {
            g_occ_tid = GetCurrentThreadId();
            d3d8_sync_set_before_present(occ_before_present);
        } else
            fprintf(stderr, "[OCCL] XBOX_FIX_OCCL_EARLY=0: visibility reports written at the pump's next tick only\n");
    }
    return on;
}

static void occ_get_report(uint32_t param)
{
    int i, j;
    {   /* XBOX_OCCL_LOG=1 (diagnostic): the first reports requested */
        static int left = -1;
        if (left < 0) { const char *e = getenv("XBOX_OCCL_LOG"); left = (e && e[0] == '1') ? 40 : 0; }
        if (left > 0) {
            left--;
            fprintf(stderr, "[OCCL] GET_REPORT %08X spans %d open %d jobs %d status %08X\n", param, g_occ_ncur,
                    g_occ_open, g_occ_njob,
                    (g_pg_mem_base && (param & 0xFFFFFF) + 16 <= g_pg_mem_size)
                    ? *(uint32_t *)(g_pg_mem_base + (param & 0xFFFFFF) + 12) : 0xDEADDEADu);
        }
    }
    if ((param >> 24) != 1) return;                   /* only the zpass pixel count */
    /* The halo this report belongs to, paired in the push buffer's
     * order with the title's numbering of its tests (xbox_memory_layout.c),
     * kept or dropped below: every report is paired, so the order holds. */
    int halo = (g_pg_mem_base && (param & 0xFFFFFFu) + 16 <= g_pg_mem_size)
             ? xbox_occl_request(g_pg_mem_base + (param & 0xFFFFFFu)) : -1;
    g_s3_now = g_s3_sent = 1;                         /* S3: sent by this GET_REPORT's flush from here */
    if (g_occ_njob) occ_past();                       /* before this test, the earlier images' reports are read */
    if (g_occ_njob >= OCC_JOBS) { occ_drop("64 reports pending: report"); return; }
    j = g_occ_njob++;
    g_occ_job[j].addr = param & 0x00FFFFFFu;
    g_occ_job[j].halo = halo;
    g_occ_job[j].n = g_occ_ncur;
    for (i = 0; i < g_occ_ncur; i++) { g_occ_job[j].span[i] = g_occ_cur[i]; g_occ_span[g_occ_cur[i]].refs++; }
    QueryPerformanceCounter(&g_occ_job[j].t0);
    g_occ_job[j].img = g_pg.frame_no;
    g_occ_job[j].past = 0;
    g_occ_job[j].mark = 0;
    g_occ_job[j].scale = d3d8_OcclusionScale();       /* that of its spans, whenever it is written */
    g_occ_job[j].held = g_occ_job[j].notyet = 0;
    g_occ_requested++;
    {   /* Fork: the title spins on this report until the pump writes it;
         * send the queries to the GPU now rather than at the next poll.
         * XBOX_FIX_PUMP_OCCFLUSH=0: no flush here (the old latency), and no
         * mark: the report is written at the head of a tick only.
         * Above 60 the title does not wait for it (see g_occ_nofence): its
         * mark, but no flush of its own. */
        static int fl = -1;
        extern void d3d8_OcclusionFlush(void);
        extern int d3d8_pump_alt_off(void);
        if (fl < 0) { const char *e = getenv("XBOX_FIX_PUMP_OCCFLUSH"); fl = !(e && e[0] == '0'); }
        if (fl && !d3d8_pump_alt_off()) {
            int early = occ_early_on();
            if (early) g_occ_job[j].mark = d3d8_OcclusionMark();   /* after its queries */
            if (early && !g_occ_job[j].mark) g_occ_nofence = 1;   /* no fence: as at 60 */
            if (g_occ_job[j].mark && xbox_occl_older_on()) g_occ_lazy++;   /* above 60: no flush of its own */
            else d3d8_OcclusionFlush();
        }
    }
    if (g_occ_job[j].mark) g_occ_marked++;
    if (occ_log_all())      /* XBOX_OCCL_LOG=2 (diagnostic) */
        fprintf(stderr, "[OCCL] request at %08X, image %u%s\n", g_occ_job[j].addr, g_occ_job[j].img,
                g_occ_job[j].mark ? ", marked" : "");
}

/* The end of an image, before its Present (both paths): the reports
 * gone past, then (O-B) the reports done are written. */
static void occ_image_end(void)
{
    g_s3_prev = g_s3_now && s3_on() && !xbox_occl_older_on();   /* S3: this image had a test (at 60) */
    g_s3_now = g_s3_sent = g_s3_n = 0;
    if (!g_occ_njob) return;
    occ_past();
    if (occ_early_on()) occ_poll(1);
}

/* Reports the title is (or will be) waiting for: the pump does not sleep
 * while there is one (XBOX_FIX_PUMP_OCCWAIT, xbox_memory_layout.c). */
int pgraph_d3d11_reports_pending(void) { return g_occ_njob; }

/* 1 while a report older than job j is pending at its address (the
 * jobs are in their order: those before j are older, and pending). */
static int occ_older_at_addr(int j)
{
    int k;
    for (k = 0; k < j; k++)
        if (g_occ_job[k].addr == g_occ_job[j].addr) return 1;
    return 0;
}

/* Pump thread: write the reports whose spans are all counted, in their
 * order at each address (see Order above). at 0: the head of a tick, every
 * report, GetData flag 0 (as before); 1, 2 (O-B): the end of an image,
 * just before the DXGI Present, only the reports whose mark the GPU is past,
 * GetData without its flush; 4 (S2b): between two draws, the same as 1
 * and 2 (3, a Present's wait, was S2: removed, never written). */
static void occ_poll(int at)
{
    unsigned long long passed = 0;
    int j = 0, i;
    int lazy = !at && !g_occ_nofence && xbox_occl_older_on();   /* above 60, a tick's head: marks first too */
    if (at && !(passed = d3d8_OcclusionMarkDone())) return;
    if (lazy && g_occ_njob) passed = d3d8_OcclusionMarkDone();
    while (j < g_occ_njob) {
        unsigned long long sum = 0;
        int done = 1;
        if (at && (!g_occ_job[j].mark || g_occ_job[j].mark > passed)) { j++; continue; }
        if (lazy && g_occ_job[j].mark > passed) { j++; continue; }   /* above 60: not before its mark (no submission) */
        if (occ_older_at_addr(j)) {                     /* after the older one */
            if (!g_occ_job[j].held) { g_occ_job[j].held = 1; g_occ_held++; }
            j++;
            continue;
        }
        for (i = 0; i < g_occ_job[j].n; i++) {
            OccSpan *sp = &g_occ_span[g_occ_job[j].span[i]];
            if (!sp->ready) {
                int r = at ? d3d8_OcclusionPollDone(sp->h, &sp->n) : d3d8_OcclusionPoll(sp->h, &sp->n);
                if (r == 0) {
                    if (at && !g_occ_job[j].notyet) { g_occ_job[j].notyet = 1; g_occ_notyet++; }
                    done = 0;
                    break;
                }
                sp->ready = 1;
                if (r < 0) sp->n = 0;
            }
            sum += sp->n;
        }
        if (!done) { j++; continue; }
        {
            uint8_t *p = (g_pg_mem_base && g_occ_job[j].addr + 16 <= g_pg_mem_size)
                       ? g_pg_mem_base + g_occ_job[j].addr : NULL;
            float scale = g_occ_job[j].scale;               /* taken at its GET_REPORT */
            uint32_t v = (uint32_t)((double)sum / (scale > 0.0f ? scale : 1.0f) + 0.5);
            float now = d3d8_OcclusionScale();             /* the scale of this moment (as before the fix) */
            LARGE_INTEGER t1, f;
            if ((uint32_t)((double)sum / (now > 0.0f ? now : 1.0f) + 0.5) != v) g_occ_rescaled++;
            QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&f);
            if (p) {
                uint64_t ts = (uint64_t)t1.QuadPart;
                memcpy(p, &ts, 8);
                *(volatile uint32_t *)(p + 8) = v;
                MemoryBarrier();
                *(volatile uint32_t *)(p + 12) = 0;          /* status: done */
                xbox_occl_wake();                            /* the game thread, if asleep on it (XBOX_FIX_OCCLWAIT) */
                xbox_occl_written(g_occ_job[j].halo, p, v);  /* its halo's newest count */
            }
            {   /* XBOX_OCCL_LOG=1 (diagnostic): a sample of the values written */
                static int logv = -1;
                if (logv < 0) { const char *e = getenv("XBOX_OCCL_LOG"); logv = e && e[0] == '1'; }
                if (logv && (g_occ_reports < 60 || g_occ_reports % 50 == 0))
                    fprintf(stderr, "[OCCL] report #%llu at %08X = %u px (%llu samples / %.2f)\n",
                            g_occ_reports, g_occ_job[j].addr, v, sum, scale);
            }
            g_occ_reports++;
            g_occ_lat_us += (unsigned long long)((t1.QuadPart - g_occ_job[j].t0.QuadPart) * 1000000 / f.QuadPart);
            g_occ_at[at]++;
            {   /* XBOX_OCCL_LOG=2 (diagnostic): every report written, with its image */
                static const char *const where[5] = { "at the tick's head", "at the image's end", "just before the DXGI Present",
                                                      "in a Present's wait", "between two draws" };
                if (occ_log_all())
                    fprintf(stderr, "[OCCL] report at %08X = %u px, image %u, written at image %u, %s%s\n",
                            g_occ_job[j].addr, v, g_occ_job[j].img, g_pg.frame_no, where[at],
                            g_occ_job[j].past ? ", gone past" : "");
            }
        }
        for (i = 0; i < g_occ_job[j].n; i++) occ_unref(g_occ_job[j].span[i]);
        g_occ_njob--;                       /* the others keep their order */
        memmove(&g_occ_job[j], &g_occ_job[j + 1], (size_t)(g_occ_njob - j) * sizeof g_occ_job[0]);
    }
}

/* Pump thread, every tick: write the reports whose spans are all counted. */
void pgraph_d3d11_poll_reports(void) { occ_poll(0); }

/* O-B: d3d8_sync_present, after its waits, just before the DXGI
 * Present; on the pump's thread only (a Present from another thread leaves
 * the reports to the pump). */
static void occ_before_present(void)
{
    if (GetCurrentThreadId() == g_occ_tid && g_occ_njob) occ_poll(2);   /* the jobs: the pump's own */
}

/* Fork (S2b): a report whose queries the GPU finished while the pump
 * translates a long run of commands (the rest of the image after the test)
 * waited for the next tick's head or the image's end. Every OCC_DRAWPOLL draws
 * while one is pending, the same poll as before the DXGI Present (place 4):
 * one read of the fence (GetCompletedValue), and GetData without its flush for
 * a report whose mark the GPU is past. The same values, in the same order, no
 * command added; only the moment a status is written changes. On by default;
 * XBOX_FIX_OCCL_DRAWPOLL=0: off (comparison). At 60 only: above 60 the title
 * does not wait for a report (see g_occ_nofence). */
/* Fork (S3, on): when the image before had a visibility test, the
 * draws of this image are sent to the GPU every 64 draws until its first
 * GET_REPORT, so that the GPU has the scene before the test in hand when the
 * test is sent (the GET_REPORT's own flush sends the rest). The commands and
 * their order are the same; only when the driver submits them changes. The
 * title waits for that report in the middle of its next render: sent late, the
 * test kept the GPU, then the pump, behind (M-SUN: the pump's lag).
 * Developer builds only: XBOX_SUN_SEND_EARLY=0 turns it off (comparison) and
 * XBOX_SUN_SEND_DRAWS=N changes the 64. Under DXVK a Flush is a submission.
 * At 60 only: above 60 the title does not wait for that report. */
void d3d8_OcclusionFlush(void);                  /* d3d8_device.c */
static int s3_on(void)
{
    static int on = -1;
    if (on < 0) {
        on = 1;
    }
    return on;
}
static void s3_draw(void)
{
    static int every = -1;
    if (every < 0) {
        every = 64;
    }
    if (++g_s3_n < every) return;
    g_s3_n = 0;
    d3d8_OcclusionFlush();
}

#define OCC_DRAWPOLL 16
static void occ_between_draws(void)
{
    static int on = -1, n;
    if (on < 0) {
        const char *e = getenv("XBOX_FIX_OCCL_DRAWPOLL");
        on = !(e && e[0] == '0');
        if (!on) fprintf(stderr, "[OCCL] XBOX_FIX_OCCL_DRAWPOLL=0: no report written between two draws\n");
    }
    if (!on || !g_occ_tid || xbox_occl_older_on() || ++n < OCC_DRAWPOLL) return;   /* above 60: no hurry */
    n = 0;
    if (GetCurrentThreadId() == g_occ_tid) occ_poll(4);   /* the jobs: the pump's own */
}

void pgraph_d3d11_report_occlusion(void)
{
    static unsigned long long last;
    if (g_occ_reports == last) return;
    last = g_occ_reports;
    fprintf(stderr, "[OCCL] %llu reports requested, %llu with a fence mark; written at the tick's head %llu, "
            "at the image's end %llu, before the DXGI Present %llu; %llu gone past before they were written "
            "(a lower bound of the late ones)\n", g_occ_requested, g_occ_marked, g_occ_at[0], g_occ_at[1],
            g_occ_at[2], g_occ_past);
    fprintf(stderr, "[OCCL] %llu waited for an older report at their address; %llu whose value the scale of the "
            "moment of the write would change; %llu past their fence mark but not yet ready without a flush\n",
            g_occ_held, g_occ_rescaled, g_occ_notyet);
    fprintf(stderr, "[OCCL] %llu reports written, mean latency %.2f ms, %d pending, %llu dropped\n",
            g_occ_reports, g_occ_reports ? (double)g_occ_lat_us / 1000.0 / (double)g_occ_reports : 0.0,
            g_occ_njob, g_occ_dropped);
    fprintf(stderr, "[OCCL] %llu written in a Present's wait, %llu between two draws; %llu marked without a flush of their "
            "own (above 60)%s\n", g_occ_at[3], g_occ_at[4], g_occ_lazy,
            g_occ_nofence ? "; no D3D11 fence: read at a tick's head" : "");
    xbox_occl_wait_report();
}

static void drawlog_program_draw(const uint32_t *indices, uint32_t v0, uint32_t count)
{
    static unsigned seq;
    float in[16][4], out[VSHCPU_OUT_REGS][4];
    int a, st, nst = (int)(g_pg.comb_control & 0xFF);
    {
        static int dry2 = -1;
        if (dry2 < 0) { const char *e = getenv("XBOX_NV2A_DRAWLOG_DRY"); dry2 = e && atoi(e) == 2; }
        if (dry2) { Sleep(1); return; }
    }
    for (a = 0; a < 16; a++) va_fetch4(a, v0, in[a]);
    vshcpu_run(g_pg.prog_dec, g_pg.prog_len, (const float (*)[4])in, g_pg.vconst, out);
    {   /* XBOX_NV2A_DRAWLOG_DRY=1: stop here (the CPU work, no output);
         * =2: skip the CPU work too and only sleep 1 ms per draw. Separates
         * a side effect of the log from the time it takes. */
        static int dry = -1;
        if (dry < 0) { const char *e = getenv("XBOX_NV2A_DRAWLOG_DRY"); dry = e ? atoi(e) : 0; }
        if (dry == 1) return;
    }
    fprintf(stderr, "[DRAW]   depth func %X clip %g..%g vp z scale %g off %g\n", g_pg.depth_func,
            g_pg.clip_min, g_pg.clip_max, g_pg.vconst[0x3A][2], g_pg.vconst[0x3B][2]);
    fprintf(stderr, "[DRAW] f%u #%u mode %u n %u prog@%u blend %d %X/%X alphatest %d z %d/%d "
            "stages %d prog %08X cw0 %08X cw1 %08X\n",
            d3d8_PresentSeq(), seq++, g_pg.draw_mode, count, g_pg.prog_start, g_pg.blend_enable,
            g_pg.blend_sfactor, g_pg.blend_dfactor, g_pg.alpha_test, g_pg.depth_test,
            g_pg.depth_mask, nst, g_pg.shader_stage_program, g_pg.spec_fog_cw0, g_pg.spec_fog_cw1);
    for (st = 0; st < 4; st++) {
        uint32_t f = g_pg.tex[st].format;
        if (!g_pg.tex[st].enabled) continue;
        fprintf(stderr, "[DRAW]   t%d off %08X fmt %08X (color %02X %ux%u mips %u cube %u dim %u) "
                "addr %08X filter %08X  oT%d %g %g %g %g\n", st, g_pg.tex[st].offset, f, TEXFMT_COLOR(f),
                1u << TEXFMT_SIZE_U(f), 1u << TEXFMT_SIZE_V(f), TEXFMT_MIPS(f), (f >> 2) & 1,
                (f >> 4) & 0xF, g_pg.tex[st].address, g_pg.tex[st].filter, st, out[VSHCPU_OUT_T0 + st][0],
                out[VSHCPU_OUT_T0 + st][1], out[VSHCPU_OUT_T0 + st][2], out[VSHCPU_OUT_T0 + st][3]);
    }
    for (st = 0; st < nst && st < 8; st++)
        fprintf(stderr, "[DRAW]   s%d rgb %08X->%08X alpha %08X->%08X k %08X %08X\n", st,
                g_pg.comb_color_icw[st], g_pg.comb_color_ocw[st], g_pg.comb_alpha_icw[st],
                g_pg.comb_alpha_ocw[st], g_pg.comb_factor0[st], g_pg.comb_factor1[st]);
    {
        /* Input-position bounding box over the draw's vertices (first 4096),
         * and how many sit absurdly far out: CPU-skinned meshes arrive in
         * world space, so a bad bone shows up here as a spike. */
        float mn[3] = { 1e30f, 1e30f, 1e30f }, mx[3] = { -1e30f, -1e30f, -1e30f }, p[4];
        uint32_t k, far_out = 0, nv = count < 4096 ? count : 4096;
        int c;
        for (k = 0; k < nv; k++) {
            va_fetch4(0, indices ? indices[k] : v0 + k, p);
            for (c = 0; c < 3; c++) {
                if (p[c] < mn[c]) mn[c] = p[c];
                if (p[c] > mx[c]) mx[c] = p[c];
            }
            if (fabsf(p[0]) > 1e5f || fabsf(p[1]) > 1e5f || fabsf(p[2]) > 1e5f || p[0] != p[0])
                far_out++;
        }
        fprintf(stderr, "[DRAW]   v0 box %.1f..%.1f %.1f..%.1f %.1f..%.1f far %u/%u\n",
                mn[0], mx[0], mn[1], mx[1], mn[2], mx[2], far_out, nv);
    }
    for (a = 0; a < 16; a++)
        if (g_pg.vattr[a].format & 0xF0u)
            fprintf(stderr, "[DRAW]   v%-2d fmt %08X off %08X = %g %g %g %g\n", a,
                    g_pg.vattr[a].format, g_pg.vattr[a].offset,
                    in[a][0], in[a][1], in[a][2], in[a][3]);
    {
        /* XBOX_NV2A_DRAWLOG_VERTS=N: the first N vertices' attributes and
         * program texture outputs, one line each. */
        static int nverts = -1;
        uint32_t k;
        if (nverts < 0) { const char *e = getenv("XBOX_NV2A_DRAWLOG_VERTS"); nverts = e ? atoi(e) : 0; }
        for (k = 0; k < (uint32_t)nverts && k < count; k++) {
            float vin[16][4], vout[VSHCPU_OUT_REGS][4];
            uint32_t vi = indices ? indices[k] : v0 + k;
            for (a = 0; a < 16; a++) va_fetch4(a, vi, vin[a]);
            vshcpu_run(g_pg.prog_dec, g_pg.prog_len, (const float (*)[4])vin, g_pg.vconst, vout);
            fprintf(stderr, "[VERT] %4u #%-5u", k, vi);
            for (a = 0; a < 16; a++)
                if ((g_pg.vattr[a].format & 0xF0u) || k == 0)   /* first vertex: constant registers too */
                    fprintf(stderr, " v%d%s(%g %g %g %g)", a, (g_pg.vattr[a].format & 0xF0u) ? "" : "c",
                            vin[a][0], vin[a][1], vin[a][2], vin[a][3]);
            if (k == 0) {
                /* XBOX_NV2A_DRAWLOG_CONSTS=LO-HI: those constant registers too
                 * (default 98-99, the fog colour and parameters). */
                static int clo = -1, chi = -1;
                int ci;
                if (clo < 0) {
                    const char *e = getenv("XBOX_NV2A_DRAWLOG_CONSTS");
                    clo = 98; chi = 99;
                    if (e) sscanf(e, "%d-%d", &clo, &chi);
                }
                for (ci = clo; ci <= chi && ci < 192; ci++)
                    fprintf(stderr, " c%d(%g %g %g %g)", ci, g_pg.vconst[ci][0], g_pg.vconst[ci][1],
                            g_pg.vconst[ci][2], g_pg.vconst[ci][3]);
            }
            for (a = 0; a < 4; a++)
                fprintf(stderr, " oT%d(%g %g %g %g)", a, vout[VSHCPU_OUT_T0 + a][0],
                        vout[VSHCPU_OUT_T0 + a][1], vout[VSHCPU_OUT_T0 + a][2], vout[VSHCPU_OUT_T0 + a][3]);
            fprintf(stderr, " oPos(%g %g %g %g) oD0(%g %g %g %g) oPts %g",
                    vout[VSHCPU_OUT_POS][0], vout[VSHCPU_OUT_POS][1], vout[VSHCPU_OUT_POS][2], vout[VSHCPU_OUT_POS][3],
                    vout[VSHCPU_OUT_D0][0], vout[VSHCPU_OUT_D0][1], vout[VSHCPU_OUT_D0][2], vout[VSHCPU_OUT_D0][3],
                    vout[VSHCPU_OUT_PTS][0]);
            fprintf(stderr, "\n");
        }
    }
    {
        /* The program listing, once per distinct program. */
        static uint32_t seen[64];
        static int nseen;
        uint32_t h = 2166136261u;
        int k;
        for (k = 0; k < g_pg.prog_len; k++) {
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][1]) * 16777619u;
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][2]) * 16777619u;
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][3]) * 16777619u;
        }
        for (k = 0; k < nseen && seen[k] != h; k++) ;
        fprintf(stderr, "[DRAW]   program %08X len %d inputs %04X\n", h, g_pg.prog_len, g_pg.prog_inputs);
        if (k == nseen && nseen < 64) {
            seen[nseen++] = h;
            for (k = 0; k < g_pg.prog_len; k++) {
                char b[200];
                vshcpu_format(&g_pg.prog_dec[k], b, sizeof b);
                fprintf(stderr, "[DRAW]     %2d %s\n", k, b);
            }
        }
    }
    fprintf(stderr, "[DRAW]   oD0 %.3g %.3g %.3g %.3g oD1 %.3g %.3g %.3g %.3g oFog %.3g oPts %.4g pos %.1f %.1f %.4f %.3g\n",
            out[VSHCPU_OUT_D0][0], out[VSHCPU_OUT_D0][1], out[VSHCPU_OUT_D0][2], out[VSHCPU_OUT_D0][3],
            out[VSHCPU_OUT_D1][0], out[VSHCPU_OUT_D1][1], out[VSHCPU_OUT_D1][2], out[VSHCPU_OUT_D1][3],
            out[VSHCPU_OUT_FOG][0], out[VSHCPU_OUT_PTS][0], out[VSHCPU_OUT_POS][0], out[VSHCPU_OUT_POS][1],
            out[VSHCPU_OUT_POS][2], out[VSHCPU_OUT_POS][3]);
}

/* Window clip -> scissor. One inclusive rectangle -- all eight
 * slots equal, which is what a write to slot 0 produces -- becomes a D3D11
 * scissor for every draw; the whole surface or no clip at all turns it off.
 * Any other shape (several rectangles, exclusive) is left to the pixel-shader
 * test in draw_program (wclip_in_shader). XBOX_NV2A_WCLIP=0 disables both. */
static int wclip_in_shader;

static void wclip_update(void)
{
    static int on = -1;
    int k, same = 1;
    uint32_t x0, x1, y0, y1;
    if (on < 0) { const char *e = getenv("XBOX_NV2A_WCLIP"); on = !(e && e[0] == '0'); }
    wclip_in_shader = 0;
    if (!on || !g_pg.wclip_seen) { d3d8_SetWindowClip(0, 0, 0, 0, 0); return; }
    for (k = 1; k < 8; k++)
        if (g_pg.wclip_x[k] != g_pg.wclip_x[0] || g_pg.wclip_y[k] != g_pg.wclip_y[0]) same = 0;
    x0 = g_pg.wclip_x[0] & 0xFFF; x1 = ((g_pg.wclip_x[0] >> 16) & 0xFFF) + 1;
    y0 = g_pg.wclip_y[0] & 0xFFF; y1 = ((g_pg.wclip_y[0] >> 16) & 0xFFF) + 1;
    if (g_pg.wclip_type == 0 && same) {
        if (x0 == 0 && y0 == 0 && x1 >= 640 && y1 >= 480)
            d3d8_SetWindowClip(0, 0, 0, 0, 0);
        else
            d3d8_SetWindowClip(1, (long)x0, (long)y0, (long)x1, (long)y1);
    } else {
        d3d8_SetWindowClip(0, 0, 0, 0, 0);
        wclip_in_shader = 1;
    }
}

/* Draw the current BEGIN/END's vertex list through the vertex program.
 * `indices` NULL means `count` consecutive vertices from `start`. */
/* ── Vertex programs on the GPU ─────────────────────────────
 *
 * The CPU interpreter below was two thirds of the render thread in a race,
 * and the game thread waits on the render thread (D3D_BlockOnTime), so it set
 * the frame rate. gpu_prepare() describes a program draw for
 * d3d8_nv2a_draw_program_gpu(), which runs the program as a generated HLSL
 * vertex shader (d3d8_nv2a_vsh.c) on the title's own vertex data. Anything it
 * cannot express stays on the CPU path: point sprites (expanded here),
 * programs that write constant registers, attribute formats or alignments
 * the input assembler cannot read. XBOX_VSH_GPU=0 keeps everything on the
 * CPU, for comparison. */
#include <dxgiformat.h>
#include "../d3d/d3d8_nv2a_vsh.h"
int d3d8_nv2a_vsh_ready(const Nv2aVshDraw *d);
unsigned int d3d8_GetBackbufferWidth(void);    /* d3d8_internal.h: the title's 640x480 */
unsigned int d3d8_GetBackbufferHeight(void);

/* DXGI format, shader-input kind and element bytes for an NV2A array format. */
static int gpu_attr_format(uint32_t type, uint32_t size, uint32_t *fmt, uint8_t *kind, uint32_t *bytes)
{
    static const uint32_t f32[5]  = { 0, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT,
                                      DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT };
    static const uint32_t ubd[5]  = { 0, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8G8_UNORM,
                                      DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM };
    static const uint32_t ubo[5]  = { 0, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8G8_UNORM,
                                      DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM };
    static const uint32_t s1[5]   = { 0, DXGI_FORMAT_R16_SNORM, DXGI_FORMAT_R16G16_SNORM,
                                      DXGI_FORMAT_R16G16B16A16_SNORM, DXGI_FORMAT_R16G16B16A16_SNORM };
    static const uint32_t s32k[5] = { 0, DXGI_FORMAT_R16_SINT, DXGI_FORMAT_R16G16_SINT,
                                      DXGI_FORMAT_R16G16B16A16_SINT, DXGI_FORMAT_R16G16B16A16_SINT };
    if (type == NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_CMP) {
        *fmt = DXGI_FORMAT_R32_UINT; *kind = NV2A_VSH_IN_CMP; *bytes = 4;
        return 1;
    }
    if (size < 1 || size > 4) return 0;
    *kind = (uint8_t)(size == 3 && type != NV2A_VA_TYPE_F ? NV2A_VSH_IN_W1 : 0);
    switch (type) {
    case NV2A_VA_TYPE_F:      *fmt = f32[size]; *bytes = 4 * size; break;
    case NV2A_VA_TYPE_UB_D3D: *fmt = ubd[size]; *bytes = size == 3 ? 4 : size; break;
    case NV2A_VA_TYPE_UB_OGL: *fmt = ubo[size]; *bytes = size == 3 ? 4 : size; break;
    case NV2A_VA_TYPE_S1:     *fmt = s1[size];  *bytes = size == 3 ? 8 : 2 * size; break;
    case NV2A_VA_TYPE_S32K:   *fmt = s32k[size]; *bytes = size == 3 ? 8 : 2 * size;
                              *kind |= NV2A_VSH_IN_INT; break;
    default: return 0;
    }
    return 1;
}

/* Why program draws stayed on the CPU: off, points, constant writes, mode,
 * format, alignment, unmapped range, no shader; and how many went to the GPU. */
static unsigned g_gpu_fb[8], g_gpu_ok;
#define GPU_NO(r) do { g_gpu_fb[r]++; return 0; } while (0)

/* The sprite is square in the title's pixels, which the
 * host stretches across a wider shape (sx > sy): x 1.33 at 16:9 --
 * what a widescreen TV did to the console's frame too -- 1.79 at
 * 21:9, 2.67 at 32:9. Round sprites scale the half-width by sy/sx.
 * Default: round beyond 16:9 only (no console ever showed those), as
 * on the console at 4:3 and 16:9; XBOX_ROUND_POINTS=1/0 forces it.
 * One function for the CPU squares and the geometry shader. */
static float points_kx(void)
{
    static int round_pts = -1;
    float kx = 1.0f;
    if (round_pts < 0) {
        const char *e = getenv("XBOX_ROUND_POINTS");
        round_pts = e ? e[0] == '1' : d3d8_HostAspect() > 16.0 / 9.0 + 0.01;
    }
    if (round_pts) {
        float sx, sy;
        d3d8_GetGuestScale(&sx, &sy);
        if (sx > 0.0f) kx = sy / sx;
    }
    {
        static float told = 1.0f;
        if (kx != told) { told = kx; fprintf(stderr, "[POINTS] half-width factor %.4f\n", kx); }
    }
    return kx;
}

static uint32_t g_gpu_lo;               /* first vertex of the current GPU draw */
static const uint32_t *g_gpu_ib;        /* its index list as built here, title order */

static int gpu_prepare(Nv2aVshDraw *d, const uint32_t *indices, uint32_t start, uint32_t count)
{
    static int on = -1;
    /* Two index buffers used in turn: the previous draw's list is
     * still intact while the next draw is prepared (zd_remember). */
    static uint32_t *ibs[2], caps[2];
    static int cur;
    uint32_t *ib, ib_cap;
    uint32_t lo, hi, i, a, n = 0, need;
    uint32_t mode = g_pg.draw_mode;

    if (on < 0) { const char *e = getenv("XBOX_VSH_GPU"); on = !(e && e[0] == '0'); }
    if (!on || g_pg.prog_len <= 0 || count == 0) GPU_NO(0);
    if (mode == 1 && !d3d8_points_gpu_on()) GPU_NO(1);      /* points on the GPU */
    if (g_pg.prog_writes_c) GPU_NO(2);

    memset(d, 0, sizeof *d);
    if (indices == g_pg.idx && count == g_pg.idx_count && pump_idx_on()) {
        lo = g_pg.idx_lo;               /* kept as the list was built */
        hi = g_pg.idx_hi;
    } else if (indices) {
        lo = hi = indices[0];
        for (i = 1; i < count; i++) {
            if (indices[i] < lo) lo = indices[i];
            if (indices[i] > hi) hi = indices[i];
        }
    } else {
        lo = start;
        hi = start + count - 1;
    }
    g_gpu_lo = lo;                      /* rebased index -> title index (zd_clip) */
    cur ^= 1;
    ib = ibs[cur];
    ib_cap = caps[cur];

    /* The index list, rebased to lo, in the primitive form assemble() builds. */
    need = count * 6u + 8u;
    if (need > ib_cap) {
        uint32_t *nb = (uint32_t *)realloc(ib, need * sizeof *nb);
        if (!nb) GPU_NO(0);
        ibs[cur] = ib = nb;
        caps[cur] = ib_cap = need;
    }
    #define IX(k) ((indices ? indices[k] : start + (k)) - lo)
    switch (mode) {
    case 1:                                     /* points: squares built by the GS */
    case 2: case 3: case 4:                     /* lines, loop, strip */
        for (i = 0; i < count; i++) ib[n++] = IX(i);
        d->topology = nv2a_draw_mode_to_d3d(mode);
        break;
    case 5:
        for (i = 0; i + 2 < count; i += 3) { ib[n++] = IX(i); ib[n++] = IX(i + 1); ib[n++] = IX(i + 2); }
        break;
    case 6:
        for (i = 0; i + 2 < count; i++) {
            if (i & 1) { ib[n++] = IX(i + 1); ib[n++] = IX(i); }
            else       { ib[n++] = IX(i);     ib[n++] = IX(i + 1); }
            ib[n++] = IX(i + 2);
        }
        break;
    case 7: case 10:
        for (i = 1; i + 1 < count; i++) { ib[n++] = IX(0); ib[n++] = IX(i); ib[n++] = IX(i + 1); }
        break;
    case 8:
        for (i = 0; i + 3 < count; i += 4) {
            ib[n++] = IX(i); ib[n++] = IX(i + 1); ib[n++] = IX(i + 2);
            ib[n++] = IX(i); ib[n++] = IX(i + 2); ib[n++] = IX(i + 3);
        }
        break;
    case 9:
        for (i = 0; i + 3 < count; i += 2) {
            ib[n++] = IX(i); ib[n++] = IX(i + 1); ib[n++] = IX(i + 3);
            ib[n++] = IX(i); ib[n++] = IX(i + 3); ib[n++] = IX(i + 2);
        }
        break;
    default:
        GPU_NO(3);
    }
    #undef IX
    if (mode >= 5) d->topology = D3DPT_TRIANGLELIST;
    if (n == 0) GPU_NO(3);
    d->indices = ib;
    g_gpu_ib = ib;
    d->nindices = n;

    va_const_init();
    for (a = 0; a < 16; a++) {
        uint32_t fmt = g_pg.vattr[a].format, type = fmt & 0x0Fu, size = (fmt >> 4) & 0x0Fu;
        uint32_t stride = (fmt >> 8) & 0xFFFFFFu, dx = 0, bytes = 0, total;
        uint8_t kind = 0;
        if (!(g_pg.prog_inputs & (1u << a))) continue;
        if (size == 0) { d->attr[a].kind = NV2A_VSH_IN_CONST; continue; }
        if (!gpu_attr_format(type, size, &dx, &kind, &bytes)) GPU_NO(4);
        /* The input assembler reads elements at 4-byte-aligned offsets. An
         * array that is not aligned (packed shorts, byte offsets) is copied
         * for this draw into a tight, aligned one -- far cheaper than running
         * the whole draw on the CPU. */
        if ((g_pg.vattr[a].offset & 3u) || (stride & 3u)) {
            static uint8_t *rep[16];
            static uint32_t rep_cap[16];
            uint32_t es = (bytes + 3u) & ~3u, nv = stride ? hi - lo + 1 : 1, v;
            const uint8_t *src = va_ptr(g_pg.vattr[a].offset + lo * stride, (hi - lo) * stride + bytes);
            if (!src) GPU_NO(6);
            if (nv * es > rep_cap[a]) {
                uint8_t *nb = (uint8_t *)realloc(rep[a], nv * es);
                if (!nb) GPU_NO(5);
                rep[a] = nb;
                rep_cap[a] = nv * es;
            }
            for (v = 0; v < nv; v++) memcpy(rep[a] + v * es, src + v * stride, bytes);
            d->attr[a].base = rep[a];
            d->attr[a].kind = kind;
            d->attr[a].dxgi_format = dx;
            d->attr[a].stride = stride ? es : 0;
            d->attr[a].bytes = nv * es;
            g_gpu_fb[5]++;                      /* counted, but drawn on the GPU */
            continue;
        }
        total = (hi - lo) * stride + bytes;
        d->attr[a].base = va_ptr(g_pg.vattr[a].offset + lo * stride, total);
        if (!d->attr[a].base) GPU_NO(6);
        d->attr[a].kind = kind;
        d->attr[a].dxgi_format = dx;
        d->attr[a].stride = stride;
        d->attr[a].bytes = total;
    }
    d->mem_lo = g_pg_mem_base;
    d->mem_hi = g_pg_mem_base ? g_pg_mem_base + g_pg_mem_size : NULL;
    d->prog = g_pg.prog_dec;
    d->prog_len = g_pg.prog_len;
    d->prog_hash = g_pg.prog_hash;
    d->inputs = g_pg.prog_inputs;
    d->attr_const = (const float (*)[4])g_pg.vattr_const;
    d->vconst = (const float (*)[4])g_pg.vconst;
    d->vgen = g_pg.vgen;
    d->vdirty = g_pg.vdirty;
    d->screen_w = (float)d3d8_GetBackbufferWidth();
    d->screen_h = (float)d3d8_GetBackbufferHeight();
    if (d->screen_w <= 0.0f) d->screen_w = 640.0f;
    if (d->screen_h <= 0.0f) d->screen_h = 480.0f;
    d->clip_max = g_pg.clip_max;
    d->fog_mode = 0;
    if (g_pg.fog_enable) {
        switch (g_pg.fog_mode) {
        case NV097_SET_FOG_MODE_V_LINEAR:     d->fog_mode = 1; break;
        case NV097_SET_FOG_MODE_V_LINEAR_ABS: d->fog_mode = 2; break;
        case NV097_SET_FOG_MODE_V_EXP:        d->fog_mode = 3; break;
        case NV097_SET_FOG_MODE_V_EXP_ABS:    d->fog_mode = 4; break;
        case NV097_SET_FOG_MODE_V_EXP2:
        case NV097_SET_FOG_MODE_V_EXP2_ABS:   d->fog_mode = 5; break;
        default:                              d->fog_mode = 0; break;
        }
    }
    d->fog_p0 = g_pg.fog_param[0];
    d->fog_p1 = g_pg.fog_param[1];
    d->specular = g_pg.specular_enable ? 1 : 0;
    d->spec_alpha = (g_pg.light_control & (1u << 17)) ? 1 : 0;
    d->point_params = g_pg.point_params_enable ? 1 : 0;
    d->point_size = g_pg.point_size ? g_pg.point_size / 8.0f : 1.0f;
    d->point_smooth = g_pg.point_smooth ? 1 : 0;
    d->point_kx = g_pg.draw_mode == 1 ? points_kx() : 1.0f;
    d->point_zoom = d3d8_PointZoom();
    d->hud_kx = d->hud_ax = d->hud_ky = d->hud_ay = 0.0f;
    if (!d3d8_nv2a_vsh_ready(d)) GPU_NO(7);
    g_gpu_ok++;
    return 1;
}

/* The CPU squares of `count` points: six vertices per
 * point into dst, the points whose vertex cannot be placed dropped. Also
 * the reference of the XBOX_POINTS_CHECK comparison. */
static uint32_t points_squares(const ProgVertex *vb, const uint8_t *okb, const float *psb,
                               uint32_t count, ProgVertex *tb)
{
    uint32_t i;
    uint32_t o = 0;
    float kx = points_kx();             /* shared with the GPU path */
    for (i = 0; i < count; i++) {
        ProgVertex q[4];
        float h = psb[i];
        int c;
        {
            static int keepw = -1;   /* XBOX_VSH_KEEPW=1 (diagnostic), as in assemble() */
            if (keepw < 0) { const char *e = getenv("XBOX_VSH_KEEPW"); keepw = e && e[0] == '1'; }
            if (!okb[i] && !keepw) { g_vs.culled_w++; continue; }
        }
        if (!(h >= 1.0f)) h = 1.0f;
        if (h > 2048.0f) h = 2048.0f;
        h *= 0.5f;
        for (c = 0; c < 4; c++) {
            q[c] = vb[i];
            q[c].x = vb[i].x + ((c & 1) ? h : -h) * kx;
            q[c].y = vb[i].y + ((c & 2) ? h : -h);
            if (g_pg.point_smooth) {
                q[c].t[3][0] = (c & 1) ? 1.0f : 0.0f;
                q[c].t[3][1] = (c & 2) ? 1.0f : 0.0f;
                q[c].t[3][2] = 1.0f;
                q[c].t[3][3] = 1.0f;
            }
        }
        tb[o++] = q[0]; tb[o++] = q[1]; tb[o++] = q[2];
        tb[o++] = q[2]; tb[o++] = q[1]; tb[o++] = q[3];
    }
    return o;
}

/* Lines at the target's scale. D3D11 rasterises a line one pixel of the
 * render target wide, whatever its size: right at 640x480, a third of the
 * title's width at 1440 lines. Above 480 lines (the 3D target's height,
 * render scale included) each segment becomes a quad one title pixel wide,
 * across its minor axis as the rasteriser does -- x-major segments one
 * title pixel tall, y-major ones one wide (that half-width scaled as the
 * point sprites', points_kx) -- so a line keeps its share of the image at
 * every resolution. At 480 lines and below the draw is not touched.
 * XBOX_LINES_SCALE=0 keeps the one-pixel lines. Returns 1 when lines are
 * widened for the current target. */
static int g_lines_scale = -1;

/* The diag port's `set linescale 0|1` (bench: both on one held frame). */
void pgraph_d3d11_set_lines_scale(int on)
{
    g_lines_scale = on ? 1 : 0;
}

/* ── Stable ties inside one mesh (XBOX_ZTIE) ─────────────────────────────
 * Some scenery meshes hold faces that lie in the same plane and overlap (the
 * steel trusses under Garibaldi's stands: two members of one mesh crossing
 * in the truss plane). Which face shows there depends on rounding and flips
 * with the smallest camera move -- on the console too, but small at 640x480.
 * XBOX_ZTIE=1 finds such meshes once (model space: two triangles that share
 * no edge, lie in one plane and overlap) and marks their draws (raster bit
 * 0x40); d3d8_nv2a.c then draws them so that, among the faces within a few
 * depth steps of the nearest, the first one in the mesh's order always wins.
 * On by default (a fix of a defect); XBOX_ZTIE=0 (diagnostics) or a mesh
 * with no such pair: nothing changes. */
static int g_ztie = -1;
static unsigned g_ztie_seen, g_ztie_marked, g_ztie_draws;

static void ztie_init(void)
{
    const char *e;
    if (g_ztie >= 0) return;
    e = getenv("XBOX_ZTIE");
    g_ztie = !(e && e[0] == '0');                  /* a fix of a defect: on by default */
    if (g_ztie) fprintf(stderr, "[ZTIE] on: stable ties inside one mesh\n");
}

/* Diagnostics port `set ztie 0|1` (same frame, both ways). */
void pgraph_d3d11_set_ztie(int on) { ztie_init(); g_ztie = on ? 1 : 0; }

static int ztie_pos(const Nv2aVshDraw *d, uint32_t i, float p[3])
{
    uint32_t st = d->attr[0].stride, off = i * st;
    if (off + 12u > d->attr[0].bytes) return 0;
    memcpy(p, d->attr[0].base + off, 12);
    return isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]);
}

/* 2D overlap of two triangles by separating axes, with a margin: touching
 * along an edge or at a corner is not an overlap. */
static int ztie_overlap2(const float a[3][2], const float b[3][2], float margin)
{
    const float (*t[2])[2];
    int s, e, k;
    t[0] = a; t[1] = b;
    for (s = 0; s < 2; s++)
        for (e = 0; e < 3; e++) {
            const float *p = t[s][e], *q = t[s][(e + 1) % 3];
            float nx = q[1] - p[1], ny = p[0] - q[0], len = sqrtf(nx * nx + ny * ny);
            float amin = 1e30f, amax = -1e30f, bmin = 1e30f, bmax = -1e30f;
            if (len <= 0.0f) return 0;
            nx /= len; ny /= len;
            for (k = 0; k < 3; k++) {
                float va = a[k][0] * nx + a[k][1] * ny, vb = b[k][0] * nx + b[k][1] * ny;
                if (va < amin) amin = va;
                if (va > amax) amax = va;
                if (vb < bmin) bmin = vb;
                if (vb > bmax) bmax = vb;
            }
            if (amax - margin <= bmin || bmax - margin <= amin) return 0;
        }
    return 1;
}

/* The triangles of the mesh that overlap another one in the same plane
 * (sharing no edge with it): flags in `inv`, their count returned. All
 * pairs, once per mesh. */
static uint32_t ztie_analyse(const Nv2aVshDraw *d, uint8_t *inv)
{
    uint32_t nt = d->nindices / 3u, i, j, k, found = 0;
    float (*pt)[3][3], (*nrm)[4], *sz;
    if (nt < 2 || nt > 2048u) return 0;
    pt = (float (*)[3][3])malloc(nt * sizeof *pt);
    nrm = (float (*)[4])malloc(nt * sizeof *nrm);
    sz = (float *)malloc(nt * sizeof *sz);
    if (!pt || !nrm || !sz) { free(pt); free(nrm); free(sz); return 0; }
    memset(inv, 0, nt);
    for (i = 0; i < nt; i++) {
        float e1[3], e2[3], n[3], l;
        for (k = 0; k < 3; k++)
            if (!ztie_pos(d, d->indices[3 * i + k], pt[i][k])) { free(pt); free(nrm); free(sz); return 0; }
        for (k = 0; k < 3; k++) { e1[k] = pt[i][1][k] - pt[i][0][k]; e2[k] = pt[i][2][k] - pt[i][0][k]; }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1];
        n[1] = e1[2] * e2[0] - e1[0] * e2[2];
        n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        sz[i] = sqrtf(fmaxf(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2],
                            e2[0] * e2[0] + e2[1] * e2[1] + e2[2] * e2[2]));
        if (l <= 1e-12f) { nrm[i][3] = NAN; continue; }   /* degenerate */
        for (k = 0; k < 3; k++) nrm[i][k] = n[k] / l;
        nrm[i][3] = nrm[i][0] * pt[i][0][0] + nrm[i][1] * pt[i][0][1] + nrm[i][2] * pt[i][0][2];
    }
    for (i = 0; i < nt; i++) {
        if (isnan(nrm[i][3])) continue;
        for (j = i + 1; j < nt; j++) {
            float c, eps, a2[3][2], b2[3][2];
            int shared = 0, ax, u, v, m;
            if (isnan(nrm[j][3]) || (inv[i] && inv[j])) continue;
            c = nrm[i][0] * nrm[j][0] + nrm[i][1] * nrm[j][1] + nrm[i][2] * nrm[j][2];
            if (fabsf(c) < 0.9999f) continue;                       /* not parallel (~0.8 deg) */
            eps = 1e-3f * fmaxf(sz[i], sz[j]) + 0.05f;              /* model units (cm) */
            for (k = 0; k < 3; k++) {
                float dist = nrm[i][0] * pt[j][k][0] + nrm[i][1] * pt[j][k][1] + nrm[i][2] * pt[j][k][2] - nrm[i][3];
                if (fabsf(dist) > eps) break;
            }
            if (k < 3) continue;                                     /* not in the same plane */
            for (k = 0; k < 3; k++)
                for (m = 0; m < 3; m++)
                    if (d->indices[3 * i + k] == d->indices[3 * j + m]) shared++;
            if (shared >= 2) continue;                               /* neighbours */
            ax = fabsf(nrm[i][0]) > fabsf(nrm[i][1]) ? (fabsf(nrm[i][0]) > fabsf(nrm[i][2]) ? 0 : 2)
                                                      : (fabsf(nrm[i][1]) > fabsf(nrm[i][2]) ? 1 : 2);
            u = ax == 0 ? 1 : 0;
            v = ax == 2 ? 1 : 2;
            for (k = 0; k < 3; k++) {
                a2[k][0] = pt[i][k][u]; a2[k][1] = pt[i][k][v];
                b2[k][0] = pt[j][k][u]; b2[k][1] = pt[j][k][v];
            }
            if (ztie_overlap2((const float (*)[2])a2, (const float (*)[2])b2, 1e-2f * fminf(sz[i], sz[j]))) {
                if (!inv[i]) { inv[i] = 1; found++; }
                if (!inv[j]) { inv[j] = 1; found++; }
            }
        }
    }
    free(pt); free(nrm); free(sz);
    return found;
}

/* The mesh's triangles that overlap in one plane, first, then the others
 * (a copy of the draw's indices in that order), and how many indices the
 * first part holds; 0 when the mesh has none. Cached by the vertex data's
 * address, the index count, a few positions and a few indices. A mesh is
 * looked at only when the same key comes back in a later image: geometry
 * rebuilt every image (riders, particles, trails) never is, and costs a
 * lookup. 16 slots are probed; when they are all taken, a key seen only
 * once goes first, then the one used least recently: the table never fills
 * up and the meshes already looked at stay. At most two meshes are
 * looked at per image. */
#define ZTIE_SLOTS 8192u
#define ZTIE_PROBE 16u
static struct { uint64_t key; uint32_t first, used, nsub; uint32_t *order; uint8_t state; } g_ztie_tab[ZTIE_SLOTS];
static unsigned g_ztie_evicted;
static unsigned long long g_ztie_inserts, g_ztie_slots_seen;   /* new keys (XBOX_ZDECAL_COST) */

static uint64_t zd_key(const Nv2aVshDraw *d);
static uint32_t ztie_marked(const Nv2aVshDraw *d, const uint32_t **order, uint64_t prekey)
{
    static uint32_t budget_frame, budget;
    uint64_t key = 1469598103934665603ULL;
    uint32_t i, h, step, now = g_pg.frame_no, victim = 0, vage = 0;
    float p[3];
    if (d->topology != D3DPT_TRIANGLELIST || !d->indices || d->nindices < 6 || d->nindices % 3u) return 0;
    if ((d->attr[0].kind & 0x0F) != NV2A_VSH_IN_FLOAT || !d->attr[0].base ||
        (d->attr[0].dxgi_format != DXGI_FORMAT_R32G32B32_FLOAT &&
         d->attr[0].dxgi_format != DXGI_FORMAT_R32G32B32A32_FLOAT)) return 0;
    if (prekey) key = prekey;           /* the draw's key, computed once for ZTIE and ZDECAL */
    else {
        key = (key ^ (uint64_t)(uintptr_t)d->attr[0].base) * 1099511628211ULL;
        key = (key ^ d->nindices) * 1099511628211ULL;
        step = d->nindices / 16u + 1u;
        for (i = 0; i < d->nindices; i += step) {
            key = (key ^ d->indices[i]) * 1099511628211ULL;
            if (ztie_pos(d, d->indices[i], p)) {
                uint32_t w[3];
                memcpy(w, p, 12);
                key = (key ^ w[0] ^ ((uint64_t)w[1] << 21) ^ ((uint64_t)w[2] << 42)) * 1099511628211ULL;
            }
        }
        if (!key) key = 1;
    }
    h = (uint32_t)(key ^ (key >> 29)) & (ZTIE_SLOTS - 1u);
    for (i = 0; i < ZTIE_PROBE; i++) {
        uint32_t s = (h + i) & (ZTIE_SLOTS - 1u);
        g_ztie_slots_seen++;
        if (g_ztie_tab[s].key == key) {
            g_ztie_tab[s].used = now;
            if (g_ztie_tab[s].state == 0 && now != g_ztie_tab[s].first) {   /* back in a later image */
                uint32_t nt = d->nindices / 3u, ninv, t, a = 0, b;
                uint8_t *inv;
                if (budget_frame != now) { budget_frame = now; budget = 0; }
                if (budget >= 2u) return 0;
                budget++;
                g_ztie_tab[s].state = 1;
                g_ztie_seen++;
                inv = (uint8_t *)malloc(nt ? nt : 1);
                ninv = inv ? ztie_analyse(d, inv) : 0;
                if (ninv) {
                    uint32_t *o = (uint32_t *)malloc(d->nindices * sizeof *o);
                    if (o) {
                        b = ninv * 3u;
                        for (t = 0; t < nt; t++) {
                            uint32_t *dst = inv[t] ? o + 3u * a++ : o + b + 3u * (t - a);
                            memcpy(dst, d->indices + 3u * t, 12);
                        }
                        g_ztie_tab[s].order = o;
                        g_ztie_tab[s].nsub = ninv * 3u;
                        g_ztie_marked++;
                        fprintf(stderr, "[ZTIE] mesh marked: %u of %u triangles overlap in one plane, program %016llX, t0 %08X (%u meshes looked at, %u marked)\n",
                                ninv, nt, (unsigned long long)d->prog_hash,
                                g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0, g_ztie_seen, g_ztie_marked);
                    }
                }
                free(inv);
            }
            if (g_ztie_tab[s].nsub) *order = g_ztie_tab[s].order;
            return g_ztie_tab[s].nsub;
        }
        if (!g_ztie_tab[s].key) { victim = s; vage = 0xFFFFFFFFu; break; }
        {   /* replace a key seen once (rebuilt geometry) before a mesh already looked at */
            uint32_t age = now - g_ztie_tab[s].used;
            if (g_ztie_tab[s].state == 0) age = age > 0x7FFFFFFFu ? 0xFFFFFFFEu : age + 0x80000000u;
            if (age >= vage) { victim = s; vage = age; }
        }
    }
    if (g_ztie_tab[victim].key) g_ztie_evicted++;
    free(g_ztie_tab[victim].order);
    memset(&g_ztie_tab[victim], 0, sizeof g_ztie_tab[victim]);
    g_ztie_inserts++;
    g_ztie_tab[victim].key = key;                       /* first sight: pending */
    g_ztie_tab[victim].first = g_ztie_tab[victim].used = now;
    return 0;
}

/* ── Stable decals over the previous draw (XBOX_ZDECAL) ────────────
 * Some scenery is drawn as a base and, right after it with the same
 * transform, a second mesh lying on it (Merqury's facades: the dark window
 * panes, then the lit windows on the same panes). Both test LESS and write
 * depth; the second one shows only where its depth rounds strictly nearer,
 * so parts of it vanish and come back with the smallest camera move -- on
 * the console too (640x480, same flicker), more visible here. A draw whose
 * triangles lie in the plane of the previous draw's triangles and overlap
 * them is found once (model space, as XBOX_ZTIE) and those triangles are
 * drawn with their depth pulled a few steps nearer (d3d8_nv2a.c, raster bit
 * 0x80): the later mesh wins its ties, always. Elsewhere: the same image.
 * On by default (a fix of a defect); XBOX_ZDECAL=0 or `set zdecal 0`
 * (diagnostics) draws as the title does. */
static int g_zdecal = -1;
static unsigned g_zd_seen, g_zd_marked, g_zd_draws;

static void zdecal_init(void)
{
    const char *e;
    if (g_zdecal >= 0) return;
    e = getenv("XBOX_ZDECAL");
    g_zdecal = !(e && e[0] == '0');
    if (!g_zdecal) fprintf(stderr, "[ZDECAL] off: decals over the previous draw as the title draws them\n");
}

/* Diagnostics port `set zdecal 0|1` (same frame, both ways). */
void pgraph_d3d11_set_zdecal(int on) { zdecal_init(); g_zdecal = on ? 1 : 0; }

static int zd_pos(const uint8_t *base, uint32_t stride, uint32_t bytes, uint32_t i, float p[3])
{
    uint32_t off = i * stride;
    if (off + 12u > bytes) return 0;
    memcpy(p, base + off, 12);
    return isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]);
}

/* Can a draw have a mesh key (a triangle list of float positions)? */
static int zd_keyable(const Nv2aVshDraw *d)
{
    if (d->topology != D3DPT_TRIANGLELIST || !d->indices || d->nindices < 3 || d->nindices % 3u) return 0;
    return (d->attr[0].kind & 0x0F) == NV2A_VSH_IN_FLOAT && d->attr[0].base &&
           (d->attr[0].dxgi_format == DXGI_FORMAT_R32G32B32_FLOAT ||
            d->attr[0].dxgi_format == DXGI_FORMAT_R32G32B32A32_FLOAT);
}

static unsigned long long g_zd_nkeys;  /* keys worked out (XBOX_ZDECAL_COST) */
static uint64_t zd_key_of(const uint8_t *base, uint32_t stride, uint32_t bytes, const uint32_t *indices, uint32_t nindices)
{
    uint64_t key = 1469598103934665603ULL;
    uint32_t i, step;
    float p[3];
    key = (key ^ (uint64_t)(uintptr_t)base) * 1099511628211ULL;
    key = (key ^ nindices) * 1099511628211ULL;
    g_zd_nkeys++;
    step = nindices / 16u + 1u;
    for (i = 0; i < nindices; i += step) {
        key = (key ^ indices[i]) * 1099511628211ULL;
        if (zd_pos(base, stride, bytes, indices[i], p)) {
            uint32_t w[3];
            memcpy(w, p, 12);
            key = (key ^ w[0] ^ ((uint64_t)w[1] << 21) ^ ((uint64_t)w[2] << 42)) * 1099511628211ULL;
        }
    }
    return key ? key : 1;
}

/* Key of a mesh draw (positions as three floats), 0 if it cannot be one. */
static uint64_t zd_key(const Nv2aVshDraw *d)
{
    if (!zd_keyable(d)) return 0;
    return zd_key_of(d->attr[0].base, d->attr[0].stride, d->attr[0].bytes, d->indices, d->nindices);
}

/* The previous program draw, when it can be a base: its positions in guest
 * memory (still there when the next draw comes) and a copy of its indices.
 * Its key is worked out only when the next draw can pair with it (most
 * draws never do): the same key, from the same indices and positions. */
static struct {
    uint64_t key, prog;
    const uint8_t *base;
    uint32_t stride, bytes, nidx, vgen, seq, t0;
    int ok;
    const uint32_t *idx;                /* gpu_prepare's previous buffer (two in turn) */
} g_zd_prev;

static uint64_t zd_prev_key(void)
{
    if (!g_zd_prev.key) g_zd_prev.key = zd_key_of(g_zd_prev.base, g_zd_prev.stride, g_zd_prev.bytes, g_zd_prev.idx, g_zd_prev.nidx);
    return g_zd_prev.key;
}

/* key: the draw's key, or 0 when not worked out yet (then it must be keyable). */
static void zd_remember(const Nv2aVshDraw *d, uint64_t key, int eligible)
{
    g_zd_prev.ok = 0;
    if (!eligible || !g_gpu_ib || !(key || zd_keyable(d))) return;
    if (d->attr[0].base < d->mem_lo || d->attr[0].base >= d->mem_hi) return;   /* a per-draw copy: gone by then */
    g_zd_prev.key = key;
    g_zd_prev.prog = d->prog_hash;
    g_zd_prev.base = d->attr[0].base;
    g_zd_prev.stride = d->attr[0].stride;
    g_zd_prev.bytes = d->attr[0].bytes;
    g_zd_prev.nidx = d->nindices;
    g_zd_prev.vgen = g_pg.vgen;
    g_zd_prev.seq = g_vs.prog_draws;
    g_zd_prev.t0 = g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0;
    g_zd_prev.idx = g_gpu_ib;          /* the title's order, not ZTIE's (that one can be freed) */
    g_zd_prev.ok = 1;
}

/* A triangle's plane (unit normal, offset) and size; 0 if degenerate. */
static int zd_plane(const float t[3][3], float n[4], float *sz)
{
    float e1[3], e2[3], l;
    int k;
    for (k = 0; k < 3; k++) { e1[k] = t[1][k] - t[0][k]; e2[k] = t[2][k] - t[0][k]; }
    n[0] = e1[1] * e2[2] - e1[2] * e2[1];
    n[1] = e1[2] * e2[0] - e1[0] * e2[2];
    n[2] = e1[0] * e2[1] - e1[1] * e2[0];
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    *sz = sqrtf(fmaxf(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2], e2[0] * e2[0] + e2[1] * e2[1] + e2[2] * e2[2]));
    if (!(l > 1e-12f)) return 0;
    for (k = 0; k < 3; k++) n[k] /= l;
    n[3] = n[0] * t[0][0] + n[1] * t[0][1] + n[2] * t[0][2];
    return 1;
}

/* The current draw's program at a model-space point (the other inputs from
 * vertex `ridx`, rebased, of the draw), as homogeneous rows linear in the
 * point: x' = (screen x - viewport x) * w, y' likewise, and w (the program's
 * screen-space tail divides by w, then scales and offsets). 0 if not finite. */
static int zd_clip(uint32_t ridx, const float pos[3], double r[3])
{
    float in[16][4], out[VSHCPU_OUT_REGS][4];
    int a;
    for (a = 0; a < 16; a++) {
        if (g_pg.prog_inputs & (1u << a))
            va_fetch4(a, g_gpu_lo + ridx, in[a]);
        else
            in[a][0] = in[a][1] = in[a][2] = 0.0f, in[a][3] = 1.0f;
    }
    in[0][0] = pos[0]; in[0][1] = pos[1]; in[0][2] = pos[2]; in[0][3] = 1.0f;
    vshcpu_run(g_pg.prog_dec, g_pg.prog_len, (const float (*)[4])in, g_pg.vconst, out);
    r[2] = out[VSHCPU_OUT_POS][3];
    r[0] = ((double)out[VSHCPU_OUT_POS][0] - g_pg.vp_offset[0]) * r[2];
    r[1] = ((double)out[VSHCPU_OUT_POS][1] - g_pg.vp_offset[1]) * r[2];
    return isfinite(r[0]) && isfinite(r[1]) && isfinite(r[2]);
}

/* The camera's position in model space: the point the program sends to
 * x' = y' = w = 0, from four transformed points around p0; and the view
 * axis (the direction w grows along, unit). 0 if not found. */
static int zd_camera(uint32_t ridx, const float p0[3], double c[3], double fwd[3])
{
    double f0[3], j[3][3], det, b[3];
    float q[3];
    const double S = 100.0;
    int i, k;
    if (!zd_clip(ridx, p0, f0)) return 0;
    for (i = 0; i < 3; i++) {
        double fi[3];
        q[0] = p0[0]; q[1] = p0[1]; q[2] = p0[2];
        q[i] += (float)S;
        if (!zd_clip(ridx, q, fi)) return 0;
        for (k = 0; k < 3; k++) j[k][i] = (fi[k] - f0[k]) / S;    /* row k, column i */
    }
    for (k = 0; k < 3; k++) b[k] = -f0[k];
    det = j[0][0] * (j[1][1] * j[2][2] - j[1][2] * j[2][1]) - j[0][1] * (j[1][0] * j[2][2] - j[1][2] * j[2][0])
        + j[0][2] * (j[1][0] * j[2][1] - j[1][1] * j[2][0]);
    if (!(fabs(det) > 1e-30)) return 0;
    {
        double l = sqrt(j[2][0] * j[2][0] + j[2][1] * j[2][1] + j[2][2] * j[2][2]);
        if (!(l > 0.0)) return 0;
        for (i = 0; i < 3; i++) fwd[i] = j[2][i] / l;
    }
    for (i = 0; i < 3; i++) {                                     /* Cramer */
        double m[3][3];
        int r2, c2;
        for (r2 = 0; r2 < 3; r2++) for (c2 = 0; c2 < 3; c2++) m[r2][c2] = c2 == i ? b[r2] : j[r2][c2];
        c[i] = p0[i] + (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                      + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0])) / det;
    }
    return isfinite(c[0]) && isfinite(c[1]) && isfinite(c[2]);
}

/* Census of the last analysis (logged with the mark): the largest offset of
 * a decal triangle off its base's plane (model units), how many are exactly
 * coplanar, how many lie a hair off it (histogram of the offsets). */
static float g_zd_off;
static uint32_t g_zd_flat, g_zd_hist[4];   /* offsets: <= 0.01, 0.1, 0.25, more (model units) */

/* The triangles of draw b that lie on a triangle of the previous draw (same
 * plane within ZD_EPS, overlapping it with real area): flags in `inv`, and
 * for each, its base's plane and its side of it (0: exactly coplanar, a tie
 * whichever side the camera is on; +1 / -1: a hair off it on the side of the
 * plane's normal / the other side -- a decal, which wins its ties only when
 * the camera is on its side, zd_order). Their count returned. */
#define ZD_EPS_FLAT(s) (1e-4f * (s) + 1e-3f)     /* float rounding of model data */
#define ZD_EPS(s)      (1e-4f * (s) + 2.0f)      /* a decal laid on its wall: 2 units (5 cm); Merqury's lit windows sit 1.26 off their panes */
static uint32_t zd_analyse(const Nv2aVshDraw *b, uint8_t *inv, float (*plane)[4], int8_t *side)
{
    uint32_t nta = g_zd_prev.nidx / 3u, ntb = b->nindices / 3u, i, j, k, found = 0;
    float (*pa)[3][3], (*na)[4], *sa, bmin[3] = { 1e30f, 1e30f, 1e30f }, bmax[3] = { -1e30f, -1e30f, -1e30f };
    g_zd_off = 0.0f; g_zd_flat = 0;
    memset(g_zd_hist, 0, sizeof g_zd_hist);
    if (!nta || !ntb || (uint64_t)nta * ntb > (1u << 18)) return 0;    /* at most 262 144 tests (~1 ms) */
    pa = (float (*)[3][3])malloc(nta * sizeof *pa);
    na = (float (*)[4])malloc(nta * sizeof *na);
    sa = (float *)malloc(nta * sizeof *sa);
    if (!pa || !na || !sa) { free(pa); free(na); free(sa); return 0; }
    memset(inv, 0, ntb);
    for (i = 0; i < nta; i++) {
        for (k = 0; k < 3; k++)
            if (!zd_pos(g_zd_prev.base, g_zd_prev.stride, g_zd_prev.bytes, g_zd_prev.idx[3 * i + k], pa[i][k]))
                break;
        if (k < 3 || !zd_plane((const float (*)[3])pa[i], na[i], &sa[i])) { na[i][3] = NAN; continue; }
        for (k = 0; k < 9; k++) {
            float v = pa[i][k / 3][k % 3];
            if (v < bmin[k % 3]) bmin[k % 3] = v;
            if (v > bmax[k % 3]) bmax[k % 3] = v;
        }
    }
    for (j = 0; j < ntb; j++) {
        float pb[3][3], nb[4], sb, soff = 0.0f;
        uint32_t best = 0xFFFFFFFFu;
        float boff = 1e30f;
        for (k = 0; k < 3; k++)
            if (!zd_pos(b->attr[0].base, b->attr[0].stride, b->attr[0].bytes, b->indices[3 * j + k], pb[k])) break;
        if (k < 3 || !zd_plane((const float (*)[3])pb, nb, &sb)) continue;
        {   /* outside the base mesh's box: nothing to lie on */
            int ax2;
            for (ax2 = 0; ax2 < 3; ax2++) {
                float lo2 = fminf(pb[0][ax2], fminf(pb[1][ax2], pb[2][ax2])), hi2 = fmaxf(pb[0][ax2], fmaxf(pb[1][ax2], pb[2][ax2]));
                if (hi2 < bmin[ax2] - 1.0f || lo2 > bmax[ax2] + 1.0f) break;
            }
            if (ax2 < 3) continue;
        }
        for (i = 0; i < nta; i++) {                               /* the base triangle it lies closest on */
            float c, off = 0.0f, sum = 0.0f, a2[3][2], b2[3][2];
            int ax, u, v;
            if (isnan(na[i][3])) continue;
            {   /* the same face drawn again (a second pass, or the next picture of a menu's
                 * slideshow on the same screen, its corners within 0.01 unit): the title's
                 * own layering, not a decal on a wall */
                int m, same = 0;
                for (k = 0; k < 3; k++)
                    for (m = 0; m < 3; m++) {
                        float dx = pb[k][0] - pa[i][m][0], dy = pb[k][1] - pa[i][m][1], dz = pb[k][2] - pa[i][m][2];
                        if (dx * dx + dy * dy + dz * dz <= 1e-4f) { same++; break; }
                    }
                if (same == 3) continue;
            }
            c = na[i][0] * nb[0] + na[i][1] * nb[1] + na[i][2] * nb[2];
            if (fabsf(c) < 0.9999f) continue;                     /* not parallel (~0.8 deg) */
            for (k = 0; k < 3; k++) {
                float dist = na[i][0] * pb[k][0] + na[i][1] * pb[k][1] + na[i][2] * pb[k][2] - na[i][3];
                if (fabsf(dist) > ZD_EPS(fmaxf(sa[i], sb))) break;
                if (fabsf(dist) > off) off = fabsf(dist);
                sum += dist;
            }
            if (k < 3 || off >= boff) continue;                    /* not in that plane, or a closer one found */
            ax = fabsf(na[i][0]) > fabsf(na[i][1]) ? (fabsf(na[i][0]) > fabsf(na[i][2]) ? 0 : 2)
                                                    : (fabsf(na[i][1]) > fabsf(na[i][2]) ? 1 : 2);
            u = ax == 0 ? 1 : 0;
            v = ax == 2 ? 1 : 2;
            for (k = 0; k < 3; k++) {
                a2[k][0] = pa[i][k][u]; a2[k][1] = pa[i][k][v];
                b2[k][0] = pb[k][u];    b2[k][1] = pb[k][v];
            }
            if (!ztie_overlap2((const float (*)[2])a2, (const float (*)[2])b2, 1e-2f * fminf(sa[i], sb)))
                continue;                                          /* no real overlap */
            best = i; boff = off; soff = sum;
        }
        if (best == 0xFFFFFFFFu) continue;
        memcpy(plane[found], na[best], sizeof plane[found]);
        /* The side is the offset's sign, however small: up close a hair is many
         * depth steps, and the title's result there is fixed (a menu's logo
         * kept behind its picture). Only an offset of exactly 0 is a tie. */
        side[found] = soff > 0.0f ? 1 : soff < 0.0f ? -1 : 0;
        if (boff <= ZD_EPS_FLAT(fmaxf(sa[best], sb))) g_zd_flat++;
        else g_zd_hist[boff <= 0.01f ? 0 : boff <= 0.1f ? 1 : boff <= 0.25f ? 2 : 3]++;
        if (boff > g_zd_off) g_zd_off = boff;
        inv[j] = 1; found++;
    }
    free(pa); free(na); free(sa);
    return found;
}

/* As ztie_marked, for the pair (previous draw, this draw): the triangles of
 * this draw lying on the previous one first (a copy of the indices), with
 * their bases' planes and sides; 0 when none. A pair is looked at when its
 * key is still the same ZD_STATIC images later, at most two pairs per image. */
#define ZD_SLOTS 4096u
#define ZD_STATIC 16u   /* geometry rebuilt every tick (particles, crowd cards, trails) never is */
#define ZD_PROBE 16u
typedef struct { uint64_t key; uint32_t first, used, nsub, nflat; uint32_t *order; float (*plane)[4]; int8_t *side; uint8_t state; } ZdEntry;
static ZdEntry g_zd_tab[ZD_SLOTS];
static unsigned long long g_zd_probes, g_zd_slots_seen, g_zd_inserts;  /* pairs looked up in g_zd_tab (XBOX_ZDECAL_COST) */

static void zd_free(ZdEntry *e) { free(e->order); free(e->plane); free(e->side); memset(e, 0, sizeof *e); }

/* Can this draw pair with the previous one (same program and transform,
 * drawn right after it)? Not a single card (two triangles) right after a
 * card of the same texture: crowd and plant cards, thousands of pairs
 * whose ties change nothing visible (Merqury's windows and facades are
 * meshes, or another texture than their base). XBOX_ZDECAL_SEL=0
 * (diagnostics): those cards too. */
static int zd_pairable(const Nv2aVshDraw *d)
{
    static int sel = -1;
    if (sel < 0) { const char *e = getenv("XBOX_ZDECAL_SEL"); sel = e && *e ? atoi(e) : 1; }
    return g_zd_prev.ok && g_zd_prev.seq + 1u == g_vs.prog_draws && g_zd_prev.vgen == g_pg.vgen &&
           g_zd_prev.prog == d->prog_hash &&
           !(sel && g_zd_prev.nidx == 6u && d->nindices == 6u &&
             g_zd_prev.t0 == (g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0u));
}

static ZdEntry *zd_marked(const Nv2aVshDraw *d, uint64_t kb)
{
    static uint32_t budget_frame, budget;
    uint64_t key;
    uint32_t i, h, now = g_pg.frame_no, victim = 0, vage = 0;
    static int mintri = -1;
    if (mintri < 0) { const char *e = getenv("XBOX_ZDECAL_MINTRI"); mintri = e && *e ? atoi(e) : 1; }
    /* XBOX_ZDECAL_MINTRI (diagnostics): decals of fewer triangles are left alone */
    if (d->nindices / 3u < (uint32_t)mintri) return NULL;
    if (!zd_pairable(d) || zd_prev_key() == kb) return NULL;
    g_zd_probes++;                      /* XBOX_ZDECAL_COST */
    key = (kb * 1099511628211ULL) ^ (g_zd_prev.key + 0x9E3779B97F4A7C15ULL + (kb << 6) + (kb >> 2));
    if (!key) key = 1;
    h = (uint32_t)(key ^ (key >> 29)) & (ZD_SLOTS - 1u);
    for (i = 0; i < ZD_PROBE; i++) {
        uint32_t s = (h + i) & (ZD_SLOTS - 1u);
        ZdEntry *e = &g_zd_tab[s];
        g_zd_slots_seen++;
        if (e->key == key) {
            e->used = now;
            if (e->state == 0 && now - e->first >= ZD_STATIC) {
                uint32_t nt = d->nindices / 3u, ninv, t, a = 0, b;
                uint8_t *inv;
                if (budget_frame != now) { budget_frame = now; budget = 0; }
                if (budget >= 2u) return NULL;
                budget++;
                e->state = 1;
                g_zd_seen++;
                inv = (uint8_t *)malloc(nt ? nt : 1);
                e->plane = (float (*)[4])malloc((nt ? nt : 1) * sizeof *e->plane);
                e->side = (int8_t *)malloc(nt ? nt : 1);
                ninv = inv && e->plane && e->side ? zd_analyse(d, inv, e->plane, e->side) : 0;
                if (ninv) {
                    uint32_t *o = (uint32_t *)malloc(d->nindices * sizeof *o);
                    if (o) {
                        b = ninv * 3u;
                        for (t = 0; t < nt; t++) {
                            uint32_t *dst = inv[t] ? o + 3u * a++ : o + b + 3u * (t - a);
                            memcpy(dst, d->indices + 3u * t, 12);
                        }
                        e->order = o;
                        e->nsub = ninv * 3u;
                        e->nflat = g_zd_flat;
                        g_zd_marked++;
                        fprintf(stderr, "[ZDECAL] decal marked: %u of %u triangles on the previous draw (%u triangles), program %016llX, t0 %08X on %08X, zfunc %X atest %d, off %.4f, flat %u, offsets %u/%u/%u/%u (%u pairs looked at, %u marked)\n",
                                ninv, nt, g_zd_prev.nidx / 3u, (unsigned long long)d->prog_hash,
                                g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0, g_zd_prev.t0, g_pg.depth_func, g_pg.alpha_test,
                                g_zd_off, g_zd_flat, g_zd_hist[0], g_zd_hist[1], g_zd_hist[2], g_zd_hist[3],
                                g_zd_seen, g_zd_marked);
                    }
                }
                free(inv);
                if (!e->nsub) { free(e->plane); free(e->side); e->plane = NULL; e->side = NULL; }
            }
            return e->nsub ? e : NULL;
        }
        if (!e->key) { victim = s; vage = 0xFFFFFFFFu; break; }
        {
            uint32_t age = now - e->used;
            if (e->state == 0) age = age > 0x7FFFFFFFu ? 0xFFFFFFFEu : age + 0x80000000u;
            if (age >= vage) { victim = s; vage = age; }
        }
    }
    g_zd_inserts++;
    zd_free(&g_zd_tab[victim]);
    g_zd_tab[victim].key = key;
    g_zd_tab[victim].first = g_zd_tab[victim].used = now;
    return NULL;
}

/* This image's order for a marked draw: first the triangles that win their
 * ties now -- exactly coplanar ones, and those a hair off their base on the
 * camera's side of it -- then all the others; their index count returned. A
 * decal a hair behind its base (camera on the other side) stays as the title
 * draws it. */
static unsigned long long g_zd_won, g_zd_kept, g_zd_cams;   /* g_zd_cams: camera worked out (XBOX_ZDECAL_COST) */

/* Does marked triangle t win its ties in this image? A plane facing the
 * screen squarely has one depth all over: its ties are fixed (the base
 * always wins with LESS), not a flicker -- left alone. Otherwise an exactly
 * coplanar one does; one a hair off its base does when the camera is on its
 * side. Without the camera: none. */
static int zd_wins(const ZdEntry *e, uint32_t t, int cam, const double c[3], const double fwd[3])
{
    const float *n = e->plane[t];
    double s;
    if (!cam) return 0;
    if (fabs(n[0] * fwd[0] + n[1] * fwd[1] + n[2] * fwd[2]) > 0.99999) return 0;   /* within ~0.26 deg of square-on */
    if (e->side[t] == 0) return 1;
    s = n[0] * c[0] + n[1] * c[1] + n[2] * c[2] - n[3];
    return (s > 0.0) == (e->side[t] > 0);
}
static uint32_t zd_order(const Nv2aVshDraw *d, const ZdEntry *e, const uint32_t **order)
{
    static uint32_t *buf, cap;
    uint32_t nm = e->nsub / 3u, t, a = 0, b, n = d->nindices;
    static uint32_t cframe = 0xFFFFFFFFu, cvgen;
    static uint64_t cprog;
    static double c[3], fwd[3];
    static int cam;
    float p0[3];
    if (n > cap) {
        uint32_t *nb = (uint32_t *)realloc(buf, n * sizeof *nb);
        if (!nb) return 0;
        buf = nb; cap = n;
    }
    if (cframe != g_pg.frame_no || cvgen != g_pg.vgen || cprog != d->prog_hash) {   /* once per image and transform */
        cframe = g_pg.frame_no; cvgen = g_pg.vgen; cprog = d->prog_hash;
        g_zd_cams++;
        cam = zd_pos(d->attr[0].base, d->attr[0].stride, d->attr[0].bytes, e->order[0], p0) &&
              zd_camera(e->order[0], p0, c, fwd);
    } else {
        p0[0] = p0[1] = p0[2] = 0.0f;
    }
    {
        static unsigned logged;
        if (logged < 6 && (g_pg.frame_no & 255u) == 0u) {
            logged++;
            fprintf(stderr, "[ZDECAL] camera in model space %s: %.1f %.1f %.1f (decal corner %.1f %.1f %.1f)\n",
                    cam ? "found" : "NOT found", cam ? c[0] : 0.0, cam ? c[1] : 0.0, cam ? c[2] : 0.0, p0[0], p0[1], p0[2]);
        }
    }
    for (t = 0; t < nm; t++) {
        if (zd_wins(e, t, cam, c, fwd)) memcpy(buf + 3u * a++, e->order + 3u * t, 12);
    }
    for (t = 0, b = 3u * a; t < nm; t++) {
        if (!zd_wins(e, t, cam, c, fwd)) { memcpy(buf + b, e->order + 3u * t, 12); b += 3u; }
    }
    memcpy(buf + e->nsub, e->order + e->nsub, (n - e->nsub) * sizeof *buf);
    g_zd_won += a; g_zd_kept += nm - a;
    *order = buf;
    return 3u * a;
}

/* ── Soft-edged cut-outs: depth written only where alpha >= 0.5 (XBOX_SOFTCUT) ──
 * Scenery drawn blended (SRC_ALPHA, INV_SRC_ALPHA) with alpha test and depth
 * write, with a texture whose alpha has soft steps (Garibaldi's speaker
 * towers: DXT3 lattice): the half-transparent edge texels are blended with
 * whatever is already drawn behind them and also write depth, hiding what is
 * drawn there later. The title's order of such objects changes from one
 * image to the next, so their edges show the sky (light) in one image and the
 * stands (dark) in the next. Drawn in two passes: the texels with alpha >= 0.5
 * as the title draws them (depth written), then the softer edge texels
 * blended without writing depth (depth LESS: the texels of the first pass,
 * at the very same depth, fail it -- nothing is blended twice). An edge then
 * never hides what is drawn after it. On by default (a fix of a defect);
 * XBOX_SOFTCUT=0 or `set softcut 0` (diagnostics) draws as the title does. */
static int g_softcut = -1;
static unsigned long long g_sc_draws, g_sc_frames0;
static unsigned g_sc_logged;

static void softcut_init(void)
{
    const char *e;
    if (g_softcut >= 0) return;
    e = getenv("XBOX_SOFTCUT");
    g_softcut = !(e && e[0] == '0');
    if (!g_softcut) fprintf(stderr, "[SOFTCUT] off: soft-edged cut-outs as the title draws them\n");
}

/* Diagnostics port `set softcut 0|1` (same frame, both ways). */
void pgraph_d3d11_set_softcut(int on) { softcut_init(); g_softcut = on ? 1 : 0; }

/* Texture formats whose alpha has more than one bit (A4R4G4B4, A8R8G8B8,
 * DXT3, DXT5, their linear forms, A8). */
static int softcut_alpha_fmt(uint32_t color)
{
    switch (color) {
    case 0x04: case 0x06: case 0x0E: case 0x0F: case 0x12: case 0x1D: case 0x19: return 1;
    default: return 0;
    }
}

/* Alpha of texel i of a level (DXT3, DXT5, A8R8G8B8, A4R4G4B4, A8). */
static uint32_t softcut_alpha(const uint8_t *p, uint32_t color, uint32_t i)
{
    if (color == 0x0E) {                          /* DXT3: 4-bit alpha, 8 bytes per block of 16 */
        const uint8_t *b = p + (i / 16u) * 16u;
        return ((b[(i % 16u) / 2u] >> (4u * (i & 1u))) & 15u) * 17u;
    }
    if (color == 0x0F) {                          /* DXT5: two endpoints, 3-bit indices */
        const uint8_t *b = p + (i / 16u) * 16u;
        uint32_t a0 = b[0], a1 = b[1], bit = 3u * (i % 16u), idx;
        uint64_t bits = 0;
        int k;
        for (k = 0; k < 6; k++) bits |= (uint64_t)b[2 + k] << (8 * k);
        idx = (uint32_t)(bits >> bit) & 7u;
        if (idx == 0) return a0;
        if (idx == 1) return a1;
        if (a0 > a1) return ((8u - idx) * a0 + (idx - 1u) * a1) / 7u;
        return idx == 6 ? 0u : idx == 7 ? 255u : ((6u - idx) * a0 + (idx - 1u) * a1) / 5u;
    }
    if (color == 0x06 || color == 0x12) return p[4u * i + 3u];
    if (color == 0x04 || color == 0x1D) return (p[2u * i + 1u] >> 4) * 17u;
    return p[i];
}

static uint32_t softcut_level_bytes(uint32_t color, uint32_t w, uint32_t h)
{
    if (color == 0x0E || color == 0x0F) return (w < 4u ? 4u : w) * (h < 4u ? 4u : h);   /* 16 bytes / 16 texels */
    if (color == 0x06 || color == 0x12) return 4u * w * h;
    if (color == 0x04 || color == 0x1D) return 2u * w * h;
    return w * h;
}

/* Which soft-edged cut-outs get the two passes. XBOX_SOFTCUT_SEL (diagnostics):
 *   0  every cut-out texture (at least 10 % empty texels, at most 45 % of the
 *      visible half-transparent at its first level);
 *   1  cut-outs whose thin parts fade out with distance: a mip
 *      chain of 3 levels or more, and at the third level at least 40 % of the
 *      visible texels half-transparent -- lattices, railings, branches seen from
 *      afar, whose edges are most of what is drawn there. Not the crowd cards
 *      (one level: their alpha stays sharp) nor solid sprites.
 *   2  (default) thin bars only: as 1, and sharp at the first level (at most 20 % of
 *      the visible texels half-transparent) -- bars a texel or two wide that
 *      only fade out in the smaller levels.
 * Garibaldi's speaker towers (01A59380): 51 % empty, 15 % half-transparent at
 * the first level, 47 % at the third. */
static int g_sc_sel = -1;

static int softcut_tex_cutout(uint32_t offset, uint32_t fmt)
{
    static struct { uint32_t off, fmt, sig, frame; int8_t ok, thin, used; } tab[4096];
    uint32_t color = TEXFMT_COLOR(fmt), w = 1u << TEXFMT_SIZE_U(fmt), h = 1u << TEXFMT_SIZE_V(fmt);
    uint32_t mips = TEXFMT_MIPS(fmt), n = w * h, b0, b1, b2, i, sig, slot, k, empty = 0, mid = 0, e2 = 0, m2 = 0, n2;
    const uint8_t *p;
    if (g_sc_sel < 0) { const char *e = getenv("XBOX_SOFTCUT_SEL"); g_sc_sel = e && *e ? atoi(e) : 2; }
    if (n > 1024u * 1024u) return 0;
    b0 = softcut_level_bytes(color, w, h);
    b1 = softcut_level_bytes(color, w > 1u ? w / 2u : 1u, h > 1u ? h / 2u : 1u);
    n2 = (w >= 4u ? w / 4u : 1u) * (h >= 4u ? h / 4u : 1u);
    b2 = softcut_level_bytes(color, w >= 4u ? w / 4u : 1u, h >= 4u ? h / 4u : 1u);
    p = va_ptr(offset, mips >= 3u ? b0 + b1 + b2 : b0);
    if (!p) return 0;
    sig = 2166136261u;
    for (i = 0; i < 64u && i < b0; i++) sig = (sig ^ p[i]) * 16777619u;
    /* by address and format (8 slots probed); a texture whose first bytes changed
     * (another one loaded there) is looked at again, at most every 600 images */
    slot = ((offset >> 4) * 2654435761u ^ fmt) & 4095u;
    for (k = 0; k < 8u; k++) {
        uint32_t s2 = (slot + k) & 4095u;
        if (!tab[s2].used) { slot = s2; break; }
        if (tab[s2].off == offset && tab[s2].fmt == fmt) {
            if (tab[s2].sig == sig || g_pg.frame_no - tab[s2].frame < 600u)
                return g_sc_sel == 0 ? tab[s2].ok : tab[s2].ok && tab[s2].thin;
            slot = s2; break;
        }
        if (k == 7u) slot = (slot + (g_pg.frame_no & 7u)) & 4095u;    /* all 8 taken: replace one */
    }
    for (i = 0; i < n; i++) {
        uint32_t a = softcut_alpha(p, color, i);
        if (a < 16u) empty++;
        else if (a <= 239u) mid++;
    }
    if (mips >= 3u && n2 >= 16u)
        for (i = 0; i < n2; i++) {
            uint32_t a = softcut_alpha(p + b0 + b1, color, i);
            if (a < 16u) e2++;
            else if (a <= 239u) m2++;
        }
    tab[slot].off = offset; tab[slot].fmt = fmt; tab[slot].sig = sig; tab[slot].frame = g_pg.frame_no; tab[slot].used = 1;
    tab[slot].ok = (int8_t)(empty * 10u >= n && mid * 100u <= 45u * (n - empty));
    tab[slot].thin = (int8_t)(mips >= 3u && n2 > e2 && m2 * 100u >= 40u * (n2 - e2) &&
                              (g_sc_sel != 2 || mid * 100u <= 20u * (n - empty)));
    fprintf(stderr, "[SOFTCUT] texture %08X colour %02X %ux%u, %u levels: empty %u%%, half-transparent %u%% of the visible, third level %u%% -> %s\n",
            offset, (unsigned)color, w, h, mips, empty * 100u / n, n > empty ? mid * 100u / (n - empty) : 0u,
            n2 > e2 ? m2 * 100u / (n2 - e2) : 0u,
            !tab[slot].ok ? "see-through, left alone" : tab[slot].thin ? "thin cut-out" : "cut-out");
    return g_sc_sel == 0 ? tab[slot].ok : tab[slot].ok && tab[slot].thin;
}

static int softcut_class(void)
{
    return g_pg.blend_enable && g_pg.blend_sfactor == 0x302 && g_pg.blend_dfactor == 0x303 &&
           g_pg.alpha_test && (g_pg.alpha_func == 0x204 || g_pg.alpha_func == 0x206) && (g_pg.alpha_ref & 0xFFu) < 127u &&
           g_pg.depth_test && g_pg.depth_mask && g_pg.depth_func == 0x201 && !g_pg.stencil_test &&
           g_pg.tex[0].enabled && softcut_alpha_fmt(TEXFMT_COLOR(g_pg.tex[0].format)) &&
           softcut_tex_cutout(g_pg.tex[0].offset, g_pg.tex[0].format);
}

static int lines_wide(void)
{
    float sx, sy;
    if (g_lines_scale < 0) { const char *e = getenv("XBOX_LINES_SCALE"); g_lines_scale = !(e && e[0] == '0'); }
    if (!g_lines_scale) return 0;
    d3d8_GetGuestScale(&sx, &sy);
    return sy > 1.001f;
}

/* The quads of a line list (mode 2) or strip (3, 4: a loop is drawn as a
 * strip, as the D3D11 path does) over `count` vertices, six vertices per
 * segment into dst; a segment with an unplaceable end is dropped, as a
 * point is. */
static uint32_t lines_quads(uint32_t mode, const ProgVertex *vb, const uint8_t *okb,
                            uint32_t count, ProgVertex *tb)
{
    uint32_t i, o = 0, step = mode == 2 ? 2u : 1u;
    float kx = points_kx();
    static int keepw = -1;              /* XBOX_VSH_KEEPW=1 (diagnostic), as in assemble() */
    if (keepw < 0) { const char *e = getenv("XBOX_VSH_KEEPW"); keepw = e && e[0] == '1'; }
    for (i = 0; i + 1 < count; i += step) {
        const ProgVertex *a = &vb[i], *b = &vb[i + 1];
        float ox = 0.0f, oy = 0.0f, dx = b->x - a->x, dy = b->y - a->y;
        ProgVertex q[4];
        if (!keepw && !(okb[i] && okb[i + 1])) { g_vs.culled_w++; continue; }
        if (fabsf(dx) >= fabsf(dy)) oy = 0.5f;
        else                        ox = 0.5f * kx;
        q[0] = *a; q[0].x -= ox; q[0].y -= oy;
        q[1] = *a; q[1].x += ox; q[1].y += oy;
        q[2] = *b; q[2].x -= ox; q[2].y -= oy;
        q[3] = *b; q[3].x += ox; q[3].y += oy;
        tb[o++] = q[0]; tb[o++] = q[1]; tb[o++] = q[2];
        tb[o++] = q[2]; tb[o++] = q[1]; tb[o++] = q[3];
    }
    return o;
}

/* XBOX_NV2A_PRIMLOG: program line draws widened (lines_wide), fixed-mode
 * point and line draws (draw_arrays), since the last 5 s report. */
static unsigned g_primlog_wide, g_primlog_ff[2];

/* The scale of the current HUD element, in the draw's pixels; 0 when
 * the draw is not part of one. */
static int hud_element(float *kx, float *ax, float *ky, float *ay)
{
    float sw = (float)d3d8_GetBackbufferWidth(), sh = (float)d3d8_GetBackbufferHeight();
    if (sw <= 0.0f) sw = 640.0f;
    if (sh <= 0.0f) sh = 480.0f;
    /* With the 16:9 frame, the mode of the image (its 3D is the frame
     * before's); without it (16:9, 16:10) only the 2D changes: the mode of
     * the frame being drawn (its frame tag comes first). */
    int wide = g_box.k > 0.0f ? g_box.img_wide : g_box.next_wide;
    /* a wide image shown in a 16:9 frame (tag 4): the x-scales of a 16:9
     * screen, the host squeezing the image by k169 */
    float k169 = g_box.k > 0.0f && wide && g_box.img_169 && g_box.k169 > 0.0f ? g_box.k169 : 1.0f;
    if (g_panel.on && g_ph.phase == PGRAPH_PHASE_HUD) {
        /* a panel: x at the 4:3 proportions of the image (k2d; in a
         * framed image, kboxed: 0.75 when it is shown at 16:9, 1 when at
         * 4:3), its ends to the screen's edges (the frame's, framed).
         * kx < 0 says so: then ky, ay are the left and right edges, in the
         * draw's pixels (hud_vertex, and the vertex shader). */
        int boxed = g_box.k > 0.0f && !wide;
        float k = boxed ? (g_box.kboxed > 0.0f ? g_box.kboxed : 0.75f) : g_box.k2d / k169;
        if (g_panel.wide_only && !wide) return 0;
        if (!(k > 0.0f && k < 1.0f)) {
            /* 4:3 (no race 2D, no frame), or an image already at 4:3 in
             * its frame: x as drawn, only the ends move */
            if (g_panel.scale_only || (!boxed && (g_box.k > 0.0f || g_box.k2d > 0.0f))) return 0;
            k = 1.0f;
        }
        *ax = 0.5f * sw;
        if (g_panel.scale_only) {
            *kx = k;
            *ky = 1.0f;
            *ay = 0.0f;
        } else {
            *kx = -k;
            *ky = g_panel.l * sw / 640.0f;
            *ay = g_panel.r * sw / 640.0f;
        }
        g_hud.draws++;
        return 1;
    }
    if (g_box.on && wide && (g_box.k2d > 0.0f || g_box.k > 0.0f) &&
        g_ph.phase == PGRAPH_PHASE_HUD) {
        /* framed: the title's 4:3 proportions, else the centred 16:9 */
        *kx = (g_box.k2d > 0.0f ? g_box.k2d : g_box.k) / k169;
        *ky = 1.0f;
        *ax = 0.5f * sw;
        *ay = 0.0f;
        g_hud.draws++;
        return 1;
    }
    if (!(g_hud.on && g_hud.kx > 0.0f && g_ph.phase == PGRAPH_PHASE_HUD)) return 0;
    *kx = g_hud.kx / k169;
    *ky = g_hud.ky;
    *ax = g_hud.ax * sw / 640.0f;
    *ay = g_hud.ay * sh / 480.0f;
    g_hud.draws++;
    return 1;
}

/* One vertex through hud_element's scale; kx < 0: a panel's end piece, the
 * vertices past its edges (ky, ay) to the screen's (0, width sw). Keep in
 * step with the vertex shader (d3d8_nv2a_vsh.c). */
static void hud_vertex(float *x, float *y, float kx, float ax, float ky, float ay)
{
    if (kx < 0.0f) {
        float sw = (float)d3d8_GetBackbufferWidth();
        if (sw <= 0.0f) sw = 640.0f;
        *x = *x <= ky ? 0.0f : *x >= ay ? sw : ax + (*x - ax) * -kx;
        return;
    }
    *x = ax + (*x - ax) * kx;
    *y = ay + (*y - ay) * ky;
}

/* A panel's end pieces on the CPU path (triangle list): x at the 4:3
 * proportions, and the vertices past the panel's edges to the screen's.
 * A piece is one quad holding a straight run and half of the bar's curve
 * (texture across the whole quad): moving its outer vertex alone would
 * stretch the curve. So the moved vertex takes the attributes (texture
 * coordinates, colours, fog) of the triangle's plane at its new place: the
 * texture keeps its 4:3 density and only runs on past the old end (the
 * straight run, with the texture clamped). */
static int panel_snap_list(ProgVertex *v, uint32_t n, float k, float ax, float el, float er)
{
    static ProgVertex *src;
    static uint32_t cap;
    float sw = (float)d3d8_GetBackbufferWidth();
    uint32_t t, j;
    int moved = 0;
    if (sw <= 0.0f) sw = 640.0f;
    if (n > cap) {
        ProgVertex *a = (ProgVertex *)realloc(src, n * sizeof *a);
        if (!a) return 0;
        src = a;
        cap = n;
    }
    for (j = 0; j < n; j++) {
        src[j] = v[j];
        src[j].x = ax + (v[j].x - ax) * k;      /* the 4:3 place of every vertex */
        v[j].x = src[j].x;
    }
    for (t = 0; t + 2 < n; t += 3) {
        const ProgVertex *a = &src[t], *b = &src[t + 1], *c = &src[t + 2];
        float d = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
        for (j = t; j < t + 3; j++) {
            float ox = ax + (src[j].x - ax) / k, nx, dx;
            const float *pa, *pb, *pc;
            float *out;
            int m;
            if (ox <= el) nx = 0.0f;
            else if (ox >= er) nx = sw;
            else continue;
            dx = nx - src[j].x;
            v[j].x = nx;
            moved++;
            if (!(d > 1e-6f || d < -1e-6f)) continue;
            /* d(attribute)/dx of the plane through a, b, c */
#define PANEL_EXTRA(field, cnt)             for (m = 0, pa = a->field, pb = b->field, pc = c->field, out = v[j].field; m < (cnt); m++)                 out[m] = src[j].field[m] + dx * (((pb[m] - pa[m]) * (c->y - a->y) - (pc[m] - pa[m]) * (b->y - a->y)) / d);
            PANEL_EXTRA(t[0], 4)
            PANEL_EXTRA(t[1], 4)
            PANEL_EXTRA(t[2], 4)
            PANEL_EXTRA(t[3], 4)
            PANEL_EXTRA(d0, 4)
            PANEL_EXTRA(d1, 4)
#undef PANEL_EXTRA
        }
    }
    return moved;
}

/* ── XBOX_CULLSTAT=N (diagnostic): which draws reach the screen ─────
 * Every N-th presented frame, each program draw is run through the CPU
 * vertex program (all its vertices) and classified: fully outside the
 * title frame (every vertex on the same outer side, or all behind the eye),
 * sub-pixel (screen box under 2x2 title pixels), or visible. One [CULL]
 * line per sampled frame: draws / vertices per class and per render group
 * (g0..g6 3D, 7 persp >= 7, 8 HUD, 9 other). Off by default; the sampled
 * frames are much slower (CPU transform of every vertex). */
static int g_cull_n = -1;
static int g_cull_grp = 9;
void cullstat_set_group(int ph, uint32_t tag)
{
    if (ph == 2) { if (((tag >> 14) & 3u) == 2u) { int g = (int)((tag >> 5) & 31u); g_cull_grp = g > 6 ? 6 : g; } }
    else g_cull_grp = ph == 3 ? 7 : ph == 4 ? 8 : 9;
}
static unsigned g_cull_frame = 0xFFFFFFFFu;
static struct { unsigned d[10][3]; unsigned long long v[10][3]; } g_cs;
static void cullstat_flush(unsigned f)
{
    int g, c;
    unsigned td[3] = {0, 0, 0};
    unsigned long long tv[3] = {0, 0, 0};
    char buf[1024];
    int o = 0;
    for (g = 0; g < 10; g++) for (c = 0; c < 3; c++) { td[c] += g_cs.d[g][c]; tv[c] += g_cs.v[g][c]; }
    if (td[0] + td[1] + td[2] == 0) return;
    for (g = 0; g < 10; g++)
        if (g_cs.d[g][0] + g_cs.d[g][1] + g_cs.d[g][2])
            o += snprintf(buf + o, sizeof buf - (size_t)o, " g%d %u/%u/%u", g,
                          g_cs.d[g][0], g_cs.d[g][1], g_cs.d[g][2]);
    fprintf(stderr, "[CULL] f%u draws vis/out/tiny %u/%u/%u verts %llu/%llu/%llu |%s\n", f,
            td[0], td[1], td[2], tv[0], tv[1], tv[2], buf);
    memset(&g_cs, 0, sizeof g_cs);
}
/* XBOX_PUMPLAG: a draw of a part whose matrix was rewritten. Its screen box
 * as drawn (the block now) and as the title meant it (the block when it drew
 * the part), both run through the CPU vertex program; the frame is saved
 * (XBOX_PUMPLAG_SHOTS). [PLAGD] lines, in title pixels (sw x sh). */
static void plag_box(const uint32_t *indices, uint32_t start, uint32_t count, float b[4], unsigned *front)
{
    uint32_t i;
    b[0] = b[1] = 1e30f; b[2] = b[3] = -1e30f; *front = 0;
    for (i = 0; i < count; i++) {
        float in[16][4], out[VSHCPU_OUT_REGS][4], x, y, w;
        uint32_t idx = indices ? indices[i] : start + i;
        int a;
        for (a = 0; a < 16; a++) {
            if (g_pg.prog_inputs & (1u << a)) va_fetch4(a, idx, in[a]);
            else in[a][0] = in[a][1] = in[a][2] = 0.0f, in[a][3] = 1.0f;
        }
        vshcpu_run(g_pg.prog_dec, g_pg.prog_len, (const float (*)[4])in, g_pg.vconst, out);
        x = out[VSHCPU_OUT_POS][0]; y = out[VSHCPU_OUT_POS][1]; w = out[VSHCPU_OUT_POS][3];
        if (!(w > 0.0f)) continue;
        (*front)++;
        if (x < b[0]) b[0] = x;
        if (y < b[1]) b[1] = y;
        if (x > b[2]) b[2] = x;
        if (y > b[3]) b[3] = y;
    }
}
static void plag_draw(const uint32_t *indices, uint32_t start, uint32_t count, float sw, float sh)
{
    static unsigned printed;
    extern void d3d8_PlagShot(void);
    float d[4], e[4];
    unsigned fd, fe;
    plag_box(indices, start, count, d, &fd);
    g_plag.patch = g_plag.snap;
    plag_box(indices, start, count, e, &fe);
    g_plag.patch = NULL;
    if (printed++ < 2000u)
        fprintf(stderr, "[PLAGD] f%u block %08X count %u drawn x %.1f..%.1f y %.1f..%.1f (%u in front) "
                "meant x %.1f..%.1f y %.1f..%.1f (%u in front) frame %.0fx%.0f\n",
                d3d8_PresentSeq(), g_plag.cb, count, d[0], d[2], d[1], d[3], fd, e[0], e[2], e[1], e[3], fe, sw, sh);
    d3d8_PlagShot();
}

static void cullstat_draw(const uint32_t *indices, uint32_t start, uint32_t count, float sw, float sh)
{
    unsigned f = d3d8_PresentSeq();
    uint32_t i;
    unsigned and_code = 0xFFu;
    float mnx = 1e30f, mny = 1e30f, mxx = -1e30f, mxy = -1e30f;
    int cls, front = 0;
    if (g_cull_n < 0) { const char *e = getenv("XBOX_CULLSTAT"); g_cull_n = e ? atoi(e) : 0; }
    if (g_cull_n <= 0) return;
    if (f != g_cull_frame) { if (g_cull_frame != 0xFFFFFFFFu) cullstat_flush(g_cull_frame); g_cull_frame = f; }
    if (f % (unsigned)g_cull_n) return;
    for (i = 0; i < count; i++) {
        float in[16][4], out[VSHCPU_OUT_REGS][4], x, y, z, w;
        uint32_t idx = indices ? indices[i] : start + i;
        unsigned code = 0;
        int a;
        for (a = 0; a < 16; a++) {
            if (g_pg.prog_inputs & (1u << a)) va_fetch4(a, idx, in[a]);
            else in[a][0] = in[a][1] = in[a][2] = 0.0f, in[a][3] = 1.0f;
        }
        vshcpu_run(g_pg.prog_dec, g_pg.prog_len, (const float (*)[4])in, g_pg.vconst, out);
        x = out[VSHCPU_OUT_POS][0]; y = out[VSHCPU_OUT_POS][1];
        z = out[VSHCPU_OUT_POS][2]; w = out[VSHCPU_OUT_POS][3];
        if (!(w > 0.0f)) code = 16;
        else {
            if (x < 0.0f) code |= 1;
            if (x > sw) code |= 2;
            if (y < 0.0f) code |= 4;
            if (y > sh) code |= 8;
            if (g_pg.clip_max > 0.0f && z > g_pg.clip_max) code |= 32;
            if (x < mnx) mnx = x;
            if (x > mxx) mxx = x;
            if (y < mny) mny = y;
            if (y > mxy) mxy = y;
            front = 1;
        }
        and_code &= code;
        if (!and_code && i > 64 && front && (mxx - mnx) * (mxy - mny) >= 4.0f) break;   /* visible: no need to finish */
    }
    if (and_code) cls = 1;
    else if (front && (mxx - mnx) < 2.0f && (mxy - mny) < 2.0f && i >= count) cls = 2;
    else cls = 0;
    g_cs.d[g_cull_grp][cls]++;
    g_cs.v[g_cull_grp][cls] += count;
}

/* XBOX_FIX_HUD_3D: the first vertex has a perspective w -- 3D, never a 2D
 * element, whatever tag holds (2D is drawn with w = 1). */
static int draw_is_perspective(const uint32_t *indices, uint32_t start, uint32_t count)
{
    ProgVertex v;
    if (!count || !vsh_vertex(indices ? indices[0] : start, &v, NULL) || v.rhw == 0.0f) return 0;
    return fabsf(1.0f / v.rhw - 1.0f) > 1e-3f;
}

/* XBOX_SNOW_RELIEF=0..100 (default 100, the original): strength of the
 * snow's per-pixel relief, the dot3 normal maps of the terrain (nv2a_psh.c).
 * 0 = flat normal, the smooth lighting of the surface. Rendering only; 100
 * generates the same shaders as before. Hidden (no launcher setting).
 * XBOX_SNOW_RELIEF_SHOW=color|unlit|normal|lightmap (diagnostic): the
 * terrain's raw textures (unlit = colour x lightmap); fade|depth|lit: the
 * snow look's relief weight, the view depth (log2 w / 16), the lit colour
 * before its clamp (colour x lightmap x (1 + v1), halved).
 * XBOX_SNOW_LOOK=original|mixed|ps2 (default original here; the launcher's
 * Snow look writes ps2 unless Original is picked, and never offers mixed):
 * the terrain's snow lit without the clamp that burns it white (nv2a_psh.c),
 * so the drawn trails of its colour show. mixed keeps some relief near the
 * camera (XBOX_SNOW_LOOK_RELIEF, percent), faded to none between the view
 * depths XBOX_SNOW_LOOK_FADE=near,far; ps2 has none. Brightness: the lit
 * snow is left as it was below XBOX_SNOW_LOOK_PIVOT (percent of white; the
 * night tracks), scaled by XBOX_SNOW_LOOK_EXPOSURE (percent) above it, and
 * rolls off toward white from XBOX_SNOW_LOOK_KNEE (percent). Defaults
 * matched by eye and by numbers to a PS2 capture (same mean brightness as
 * the original on the day tracks). original = the shaders as before. */
static int g_relief = -1, g_relief_show;
static int g_snow_look, g_snow_relief, g_snow_expo, g_snow_pivot, g_snow_knee, g_snow_fade[2];

static int env_int(const char *name, int def, int lo, int hi)
{
    const char *e = getenv(name);
    int v = (e && *e) ? atoi(e) : def;
    return v < lo ? lo : v > hi ? hi : v;
}

static void snow_relief_init(void)
{
    const char *e, *m;
    if (g_relief >= 0) return;
    e = getenv("XBOX_SNOW_RELIEF");
    g_relief = (e && *e) ? atoi(e) : 100;
    if (g_relief < 0) g_relief = 0;
    if (g_relief > 100) g_relief = 100;
    e = NULL;                                           /* the game's picture, never a debug view */
    g_relief_show = !e ? 0 : !strcmp(e, "color") ? 1 : !strcmp(e, "unlit") ? 2
                  : !strcmp(e, "normal") ? 3 : !strcmp(e, "lightmap") ? 4
                  : !strcmp(e, "fade") ? 5 : !strcmp(e, "depth") ? 6 : !strcmp(e, "lit") ? 7 : 0;
    m = getenv("XBOX_SNOW_LOOK");
    g_snow_look = !m ? 0 : !strcmp(m, "mixed") ? 1 : !strcmp(m, "ps2") ? 2 : 0;
    if (g_snow_look) {
        const char *f = getenv("XBOX_SNOW_LOOK_FADE");
        g_snow_relief = env_int("XBOX_SNOW_LOOK_RELIEF", 40, 0, 100);
        g_snow_expo = env_int("XBOX_SNOW_LOOK_EXPOSURE", 70, 10, 250);
        g_snow_pivot = env_int("XBOX_SNOW_LOOK_PIVOT", 45, 0, 99);
        g_snow_knee = env_int("XBOX_SNOW_LOOK_KNEE", 85, 0, 99);
        g_snow_fade[0] = 200; g_snow_fade[1] = 1500;
        if (f && *f) {
            int a = 0, b = 0;
            if (sscanf(f, "%d,%d", &a, &b) == 2 && a >= 0 && b > a && b < 65536) {
                g_snow_fade[0] = a; g_snow_fade[1] = b;
            }
        }
        fprintf(stderr, "[NV2A-PSH] snow look %s: relief %d%% faded over w %d..%d, exposure %d%% above %d%%, knee %d%%\n",
                m, g_snow_look == 1 ? g_snow_relief : 0, g_snow_fade[0], g_snow_fade[1], g_snow_expo,
                g_snow_pivot, g_snow_knee);
    }
    if (g_relief != 100 || g_relief_show)
        fprintf(stderr, "[NV2A-PSH] snow relief %d%%%s%s\n", g_relief,
                g_relief_show ? ", show " : "", g_relief_show ? e : "");
}

/* -- Fork: distance veil (d3d8_veil.h) ---------------------------------
 * The sky dome is the run of draws that open the 3D of an image with the
 * depth test on, depth writes off and the compare ALWAYS (drawlogs of
 * Garibaldi / Snowdream: 25 draws, program EBE8F53C). Its constant
 * attributes v11-v14 are its whole transform (dome -> clip), and c58 / c59
 * the title's viewport: together they give every scene pixel back in the
 * dome's coordinates (z up, centred on the camera), its view depth (the
 * clip w) and the projection's planes. The backdrop is copied at the first
 * opaque draw after the dome; the pass runs at the first pass group 6
 * (particles) of the dome's view, or at FRAME_END. One dome per image only:
 * two (split screen) or none (weather, front end) and there is no pass.
 * XBOX_VEIL_PROBE=1: a report every 300 images. Pump thread only. */
static struct {
    int frame_on, sky_run, sky_runs, opaque, done, view, probe_frame, objects;
    unsigned sky_draws, draws;
    float m[4][4], c58[4], c59[4], c98[4], c99[4];
    int have_tm;
    float tm[4][4];                     /* the terrain's transform (world -> clip), first terrain draw */
    float sw, sh, clip_max, zclear;
    unsigned long long passes, skipped_split, skipped_nosky, images;
} g_vl;

static int vl_inv4(const double a[16], double o[16])
{
    double inv[16], det;
    int i;
    inv[0] = a[5]*a[10]*a[15] - a[5]*a[11]*a[14] - a[9]*a[6]*a[15] + a[9]*a[7]*a[14] + a[13]*a[6]*a[11] - a[13]*a[7]*a[10];
    inv[4] = -a[4]*a[10]*a[15] + a[4]*a[11]*a[14] + a[8]*a[6]*a[15] - a[8]*a[7]*a[14] - a[12]*a[6]*a[11] + a[12]*a[7]*a[10];
    inv[8] = a[4]*a[9]*a[15] - a[4]*a[11]*a[13] - a[8]*a[5]*a[15] + a[8]*a[7]*a[13] + a[12]*a[5]*a[11] - a[12]*a[7]*a[9];
    inv[12] = -a[4]*a[9]*a[14] + a[4]*a[10]*a[13] + a[8]*a[5]*a[14] - a[8]*a[6]*a[13] - a[12]*a[5]*a[10] + a[12]*a[6]*a[9];
    inv[1] = -a[1]*a[10]*a[15] + a[1]*a[11]*a[14] + a[9]*a[2]*a[15] - a[9]*a[3]*a[14] - a[13]*a[2]*a[11] + a[13]*a[3]*a[10];
    inv[5] = a[0]*a[10]*a[15] - a[0]*a[11]*a[14] - a[8]*a[2]*a[15] + a[8]*a[3]*a[14] + a[12]*a[2]*a[11] - a[12]*a[3]*a[10];
    inv[9] = -a[0]*a[9]*a[15] + a[0]*a[11]*a[13] + a[8]*a[1]*a[15] - a[8]*a[3]*a[13] - a[12]*a[1]*a[11] + a[12]*a[3]*a[9];
    inv[13] = a[0]*a[9]*a[14] - a[0]*a[10]*a[13] - a[8]*a[1]*a[14] + a[8]*a[2]*a[13] + a[12]*a[1]*a[10] - a[12]*a[2]*a[9];
    inv[2] = a[1]*a[6]*a[15] - a[1]*a[7]*a[14] - a[5]*a[2]*a[15] + a[5]*a[3]*a[14] + a[13]*a[2]*a[7] - a[13]*a[3]*a[6];
    inv[6] = -a[0]*a[6]*a[15] + a[0]*a[7]*a[14] + a[4]*a[2]*a[15] - a[4]*a[3]*a[14] - a[12]*a[2]*a[7] + a[12]*a[3]*a[6];
    inv[10] = a[0]*a[5]*a[15] - a[0]*a[7]*a[13] - a[4]*a[1]*a[15] + a[4]*a[3]*a[13] + a[12]*a[1]*a[7] - a[12]*a[3]*a[5];
    inv[14] = -a[0]*a[5]*a[14] + a[0]*a[6]*a[13] + a[4]*a[1]*a[14] - a[4]*a[2]*a[13] - a[12]*a[1]*a[6] + a[12]*a[2]*a[5];
    inv[3] = -a[1]*a[6]*a[11] + a[1]*a[7]*a[10] + a[5]*a[2]*a[11] - a[5]*a[3]*a[10] - a[9]*a[2]*a[7] + a[9]*a[3]*a[6];
    inv[7] = a[0]*a[6]*a[11] - a[0]*a[7]*a[10] - a[4]*a[2]*a[11] + a[4]*a[3]*a[10] + a[8]*a[2]*a[7] - a[8]*a[3]*a[6];
    inv[11] = -a[0]*a[5]*a[11] + a[0]*a[7]*a[9] + a[4]*a[1]*a[11] - a[4]*a[3]*a[9] - a[8]*a[1]*a[7] + a[8]*a[3]*a[5];
    inv[15] = a[0]*a[5]*a[10] - a[0]*a[6]*a[9] - a[4]*a[1]*a[10] + a[4]*a[2]*a[9] + a[8]*a[1]*a[6] - a[8]*a[2]*a[5];
    det = a[0]*inv[0] + a[1]*inv[4] + a[2]*inv[8] + a[3]*inv[12];
    if (det == 0.0 || det != det) return 0;
    for (i = 0; i < 16; i++) o[i] = inv[i] / det;
    return 1;
}

static void vl_frame_begin(void)
{
    static int prepared;
    if (!prepared) { prepared = 1; d3d8_VeilPrepare(); }   /* no compile at a race's first pass */
    g_vl.frame_on = 1;
    g_vl.sky_run = g_vl.sky_runs = g_vl.opaque = g_vl.done = g_vl.have_tm = g_vl.objects = 0;
    g_vl.view = -1;
    g_vl.sky_draws = g_vl.draws = 0;
    g_vl.images++;
    g_vl.probe_frame = d3d8_VeilProbe() && (g_vl.images % 300u) == 150u;
}

/* Every draw (before it is issued). */
static void vl_draw_seen(const uint32_t *indices, uint32_t start, int cur_view)
{
    int sky;
    if (!g_vl.frame_on) return;
    g_vl.draws++;
    sky = g_vl_cur_grp == 0 && g_pg.depth_test && !g_pg.depth_mask && g_pg.depth_func == 0x207 &&
          !g_vl.opaque && (g_pg.prog_inputs & 0x7800u) == 0x7800u;
    if (sky) {
        if (!g_vl.sky_run) {
            int a, c;
            uint32_t i0 = indices ? indices[0] : start;
            g_vl.sky_run = 1;
            g_vl.sky_runs++;
            g_vl.view = cur_view;
            for (a = 0; a < 4; a++) va_fetch4(11 + a, i0, g_vl.m[a]);
            for (c = 0; c < 4; c++) {
                g_vl.c58[c] = g_pg.vconst[58][c]; g_vl.c59[c] = g_pg.vconst[59][c];
                g_vl.c98[c] = g_pg.vconst[98][c]; g_vl.c99[c] = g_pg.vconst[99][c];
            }
            g_vl.sw = (float)d3d8_GetBackbufferWidth();
            g_vl.sh = (float)d3d8_GetBackbufferHeight();
            if (g_vl.sw <= 0.0f) g_vl.sw = 640.0f;
            if (g_vl.sh <= 0.0f) g_vl.sh = 480.0f;
            g_vl.clip_max = g_pg.clip_max;
            g_vl.zclear = (float)(g_pg.zstencil_clear >> 8) / 16777215.0f;
        }
        g_vl.sky_draws++;
        return;
    }
    if (g_vl.sky_runs && g_pg.depth_mask && !g_vl.opaque) {
        g_vl.opaque = 1;                /* the backdrop is complete: keep a copy */
        d3d8_VeilSnapshot();            /* if the veil or the haze wants it */
    }
    /* The first object (pass group 2 on) of the dome's view: the depth of
     * the terrain alone is kept (d3d8_veil_terrain_depth). */
    if (g_vl.sky_runs == 1 && !g_vl.objects && !g_vl.done && g_vl_cur_grp >= 2 && cur_view == g_vl.view) {
        g_vl.objects = 1;
        d3d8_VeilTerrainDepth();
    }
    /* The terrain (final combiner 1B080B00, positions in world space):
     * its constant attributes v11-v14 are world -> clip, for the haze. */
    if (g_vl.sky_runs && !g_vl.have_tm && g_pg.depth_mask && g_pg.spec_fog_cw0 == 0x1B080B00u &&
        (g_pg.prog_inputs & 0x7800u) == 0x7800u) {
        int a;
        uint32_t i0 = indices ? indices[0] : start;
        for (a = 0; a < 4; a++) va_fetch4(11 + a, i0, g_vl.tm[a]);
        g_vl.have_tm = 1;
    }
    g_vl.sky_run = 0;
}

/* K = M^-1 S: scene pixel (x + 0.5, y + 0.5, depth, 1) -> the space M maps
 * to clip; and that space's eye (clip (0, 0, 1, 0)). 0 if M is singular. */
static int vl_unproject(const float m[4][4], const double S[16], double K[16], float eye[3])
{
    double M[16], Mi[16];
    int i, j, l;
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) M[i * 4 + j] = m[i][j];
    if (!vl_inv4(M, Mi) || Mi[14] == 0.0) return 0;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            double s = 0.0;
            for (l = 0; l < 4; l++) s += Mi[i * 4 + l] * S[l * 4 + j];
            K[i * 4 + j] = s;
        }
    for (i = 0; i < 3; i++) eye[i] = (float)(Mi[i * 4 + 2] / Mi[14]);
    return 1;
}

/* Pass group 6 of a view (end = 0) or FRAME_END (end = 1). */
static void vl_point(int view, int end)
{
    double S[16], K[16], KW[16];
    float k[16], kw[16], eye[3], eye_w[3] = { 0.0f, 0.0f, 0.0f }, r = 0.0f, cell = 0.0f, nz, fz;
    unsigned W = 0, H = 0;
    int i, have_w = 0;
    if (!g_vl.frame_on || g_vl.done) return;
    if (!end && view != g_vl.view) return;
    g_vl.done = 1;
    if (end) g_vl.frame_on = 0;
    if (g_vl.sky_runs != 1 || !d3d8_SceneSize(&W, &H) || !W || !H) {
        if (!g_vl.sky_runs) g_vl.skipped_nosky++;
        else if (g_vl.sky_runs > 1) g_vl.skipped_split++;
        if (g_vl.probe_frame)
            fprintf(stderr, "[VEIL-PROBE] img %llu skipped: %d dome run(s)\n", g_vl.images, g_vl.sky_runs);
        return;
    }
    if (g_vl.c58[0] == 0.0f || g_vl.c58[1] == 0.0f || g_vl.c58[2] == 0.0f) return;
    memset(S, 0, sizeof S);
    S[0] = (double)g_vl.sw / W / g_vl.c58[0];  S[3] = -(double)g_vl.c59[0] / g_vl.c58[0];
    S[5] = (double)g_vl.sh / H / g_vl.c58[1];  S[7] = -(double)g_vl.c59[1] / g_vl.c58[1];
    S[10] = (double)(g_vl.clip_max > 0.0f ? g_vl.clip_max : 1.0f) / g_vl.c58[2];
    S[11] = -(double)g_vl.c59[2] / g_vl.c58[2];
    S[15] = 1.0;
    if (!vl_unproject(g_vl.m, S, K, eye)) return;
    for (i = 0; i < 16; i++) k[i] = (float)K[i];
    if (g_vl.have_tm && vl_unproject(g_vl.tm, S, KW, eye_w)) {
        for (i = 0; i < 16; i++) kw[i] = (float)KW[i];
        have_w = 1;
    } else {
        memset(kw, 0, sizeof kw);
    }
    {
        /* the planes: the view depth (clip w = 1 / h.w) at depth 0 and 1, screen centre */
        double cx = W * 0.5, cy = H * 0.5;
        double h0 = K[12] * cx + K[13] * cy + K[15], h1 = h0 + K[14];
        nz = h0 != 0.0 ? (float)(1.0 / h0) : 0.0f;
        fz = h1 != 0.0 ? (float)(1.0 / h1) : 0.0f;
    }
    if ((d3d8_VeilOn() || d3d8_VeilAmbOn()) &&
        d3d8_VeilDraw(k, eye, g_vl.zclear - 0.5f / 16777215.0f, nz, fz, g_vl.c98, g_vl.c99[3],
                      have_w ? kw : NULL, eye_w))
        g_vl.passes++;
    if (g_vl.probe_frame) {
        d3d8_VeilLimit(&r, &cell);
        if (have_w) {
            /* the dome's axes against the world's: one pixel at three
             * depths, relative to each eye, by both transforms */
            double worst = 0.0, z3[3] = { 0.9, 0.999, 0.99995 };
            int t, c;
            for (t = 0; t < 3; t++) {
                double q[4] = { W * 0.3, H * 0.6, z3[t], 1.0 }, a[4], b[4];
                for (c = 0; c < 4; c++) {
                    a[c] = K[c * 4] * q[0] + K[c * 4 + 1] * q[1] + K[c * 4 + 2] * q[2] + K[c * 4 + 3];
                    b[c] = KW[c * 4] * q[0] + KW[c * 4 + 1] * q[1] + KW[c * 4 + 2] * q[2] + KW[c * 4 + 3];
                }
                for (c = 0; c < 3; c++) {
                    double e = fabs((a[c] / a[3] - eye[c]) - (b[c] / b[3] - eye_w[c]));
                    if (e > worst) worst = e;
                }
            }
            fprintf(stderr, "[VEIL-PROBE] img %llu world: eye %.1f %.1f %.1f; dome vs world axes, worst gap %.2f units\n",
                    g_vl.images, eye_w[0], eye_w[1], eye_w[2], worst);
        } else {
            fprintf(stderr, "[VEIL-PROBE] img %llu world: no terrain draw seen before the pass\n", g_vl.images);
        }
        fprintf(stderr, "[VEIL-PROBE] img %llu %s view %d: planes %.2f / %.1f, z mode %s, cell window limit %.0f "
                "cell %.0f; fog c98 %.3f %.3f %.3f density c99.w %g; sky %u draws of %u; eye %.1f %.1f %.1f; "
                "scene %ux%u; passes %llu, skipped no dome %llu, split %llu\n",
                g_vl.images, end ? "FRAME_END" : "group 6", g_vl.view, nz, fz,
                ((g_pg.zmin_max_control >> 4) & 0xFu) ? "clamp" : "cull", r, cell,
                g_vl.c98[0], g_vl.c98[1], g_vl.c98[2], g_vl.c99[3], g_vl.sky_draws, g_vl.draws,
                eye[0], eye[1], eye[2], W, H, g_vl.passes, g_vl.skipped_nosky, g_vl.skipped_split);
        fflush(stderr);
    }
}

/* Fork: the temporal inputs (d3d8_temporal.h, XBOX_TEMPORAL=1). Is the
 * program draw about to be issued, in the 3D groups 0-6,
 *   2, a rider draw: its program is one of XBOX_TEMPORAL_RIDER_PROGS (hex,
 *     comma separated; default A09F1173, the riders' body, limbs and board,
 *     CPU-skinned in world space). The centroid of its world positions
 *     (32 vertices spread over its indices, the same ones every image) is
 *     matched with the nearest draw of the previous image with the same
 *     program, textures and vertex count, within 300 units:
 *     g_d3d8_temporal_delta = { centroid - previous centroid, 1 }, or
 *     { 0, 0, 0, 0.5 } without a match (a first image, a respawn);
 *   1, an additive draw (dfactor ONE, sfactor ONE or SRC_ALPHA, as the
 *     lights) of a group of XBOX_TEMPORAL_REACTIVE_GROUPS (hex, bit g = group
 *     g; default 0x44: group 2, the board's spray and trail, and group 6,
 *     sparks and pick-ups -- CPU-written vertices with no motion of their
 *     own): the reactive mask. Alpha-blended draws are not taken: those
 *     groups also hold blended scenery (banners, foliage) that has the
 *     camera's motion like the rest;
 *   0 otherwise. The group comes from the markers: none, nothing. */
#define TMP_MAXD     192
#define TMP_MATCH    300.0f
#define TMP_SAMPLES  32u
typedef struct { uint32_t prog, t0, t1, n; float c[3]; } TmpDraw;
static struct {
    int      on, nriders, ncur, nprev;
    uint32_t groups, riders[8], last_h32;
    uint64_t last_hash;
    unsigned seq;
    TmpDraw  cur[TMP_MAXD], prev[TMP_MAXD];
} g_tmp = { .on = -1 };

static int temporal_draw(const uint32_t *indices, uint32_t start, uint32_t count)
{
    unsigned seq;
    if (g_tmp.on < 0) {
        const char *e = getenv("XBOX_TEMPORAL_REACTIVE_GROUPS");
        g_tmp.groups = e && *e ? (uint32_t)strtoul(e, NULL, 16) : 0x44u;
        e = getenv("XBOX_TEMPORAL_RIDER_PROGS");
        if (e && *e) {
            const char *p = e;
            while (*p && g_tmp.nriders < 8) {
                char *q;
                uint32_t v = (uint32_t)strtoul(p, &q, 16);
                if (q == p) break;
                g_tmp.riders[g_tmp.nriders++] = v;
                p = *q == ',' ? q + 1 : q;
            }
        } else g_tmp.riders[g_tmp.nriders++] = 0xA09F1173u;
        g_tmp.on = d3d8_temporal_wanted();
    }
    if (!g_tmp.on || !d3d8_temporal_active() || !count) return 0;
    if (g_ph.phase != PGRAPH_PHASE_3D || g_ph.group < 0 || g_ph.group > 6) return 0;
    if (!(g_pg.color_mask & 0x00010101u)) return 0;
    seq = d3d8_PresentSeq();
    if (seq != g_tmp.seq) {             /* a new image: this one's draws become the previous */
        if (seq == g_tmp.seq + 1u) {
            memcpy(g_tmp.prev, g_tmp.cur, (size_t)g_tmp.ncur * sizeof g_tmp.cur[0]);
            g_tmp.nprev = g_tmp.ncur;
        } else g_tmp.nprev = 0;
        g_tmp.ncur = 0;
        g_tmp.seq = seq;
    }
    if (g_pg.prog_hash != g_tmp.last_hash) {    /* the program's hash (FNV-1a of its slots) */
        uint32_t h = 2166136261u;
        int k;
        for (k = 0; k < g_pg.prog_len; k++) {
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][1]) * 16777619u;
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][2]) * 16777619u;
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][3]) * 16777619u;
        }
        g_tmp.last_hash = g_pg.prog_hash;
        g_tmp.last_h32 = h;
    }
    {
        int r;
        for (r = 0; r < g_tmp.nriders && g_tmp.riders[r] != g_tmp.last_h32; r++) ;
        if (r < g_tmp.nriders) {
            TmpDraw d;
            double m[3] = { 0.0, 0.0, 0.0 };
            uint32_t k, ns = count < TMP_SAMPLES ? count : TMP_SAMPLES;
            float p[4], best = TMP_MATCH * TMP_MATCH;
            int i, bi = -1;
            for (k = 0; k < ns; k++) {
                uint32_t j = ns > 1u ? (uint32_t)((uint64_t)k * (count - 1u) / (ns - 1u)) : 0u;
                va_fetch4(0, indices ? indices[j] : start + j, p);
                m[0] += p[0]; m[1] += p[1]; m[2] += p[2];
            }
            d.prog = g_tmp.last_h32;
            d.t0 = g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0u;
            d.t1 = g_pg.tex[1].enabled ? g_pg.tex[1].offset : 0u;
            d.n = count;
            for (k = 0; k < 3u; k++) d.c[k] = (float)(m[k] / (double)ns);
            if (!(d.c[0] == d.c[0] && d.c[1] == d.c[1] && d.c[2] == d.c[2])) return 0;
            for (i = 0; i < g_tmp.nprev; i++) {
                const TmpDraw *q = &g_tmp.prev[i];
                float dx, dy, dz, d2;
                if (q->prog != d.prog || q->t0 != d.t0 || q->t1 != d.t1 || q->n != d.n) continue;
                dx = d.c[0] - q->c[0]; dy = d.c[1] - q->c[1]; dz = d.c[2] - q->c[2];
                d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < best) { best = d2; bi = i; }
            }
            if (bi >= 0) {
                g_d3d8_temporal_delta[0] = d.c[0] - g_tmp.prev[bi].c[0];
                g_d3d8_temporal_delta[1] = d.c[1] - g_tmp.prev[bi].c[1];
                g_d3d8_temporal_delta[2] = d.c[2] - g_tmp.prev[bi].c[2];
                g_d3d8_temporal_delta[3] = 1.0f;
            } else {
                g_d3d8_temporal_delta[0] = g_d3d8_temporal_delta[1] = g_d3d8_temporal_delta[2] = 0.0f;
                g_d3d8_temporal_delta[3] = 0.5f;
            }
            if (g_tmp.ncur < TMP_MAXD) g_tmp.cur[g_tmp.ncur++] = d;
            return 2;
        }
    }
    if (g_pg.blend_enable && g_pg.blend_dfactor == 1 && (g_pg.blend_sfactor == 1 || g_pg.blend_sfactor == 0x302) &&
        ((g_tmp.groups >> g_ph.group) & 1u))
        return 1;
    {
        /* XBOX_TEMPORAL_LOG: a draw of another program within 60 units of a
         * rider draw of this image (a board, a part the riders' program does
         * not draw), once per kind, up to 32 */
        static int log = -1, nseen;
        static uint32_t seen[32][3];
        int i;
        if (log < 0) { const char *e = getenv("XBOX_TEMPORAL_LOG"); log = e && e[0] == '1'; }
        if (log && nseen < 32 && (g_tmp.ncur || g_tmp.nprev) && count < 4000u &&
            !(g_pg.blend_enable && g_pg.blend_sfactor == 0 && g_pg.blend_dfactor == 1)) {    /* not the colourless ones */
            double m[3] = { 0.0, 0.0, 0.0 };
            float p[4];
            uint32_t k, ns = count < 8u ? count : 8u;
            for (k = 0; k < ns; k++) {
                uint32_t j = ns > 1u ? (uint32_t)((uint64_t)k * (count - 1u) / (ns - 1u)) : 0u;
                va_fetch4(0, indices ? indices[j] : start + j, p);
                m[0] += p[0]; m[1] += p[1]; m[2] += p[2];
            }
            for (k = 0; k < 3u; k++) m[k] /= (double)ns;
            for (i = 0; i < g_tmp.ncur + g_tmp.nprev; i++) {
                const TmpDraw *q = i < g_tmp.ncur ? &g_tmp.cur[i] : &g_tmp.prev[i - g_tmp.ncur];
                double dx = m[0] - q->c[0], dy = m[1] - q->c[1], dz = m[2] - q->c[2];
                if (dx * dx + dy * dy + dz * dz < 3600.0) break;
            }
            if (i < g_tmp.ncur + g_tmp.nprev) {
                uint32_t key[3] = { g_tmp.last_h32, g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0u, count };
                for (i = 0; i < nseen && memcmp(seen[i], key, 2 * sizeof key[0]); i++) ;
                if (i == nseen) {
                    memcpy(seen[nseen++], key, sizeof key);
                    fprintf(stderr, "[TEMPORAL] near a rider: program %08X, group %d, %u vertices, tex0 %08X, blend %d %X/%X\n",
                            key[0], g_ph.group, (unsigned)count, key[1], g_pg.blend_enable, g_pg.blend_sfactor,
                            g_pg.blend_dfactor);
                }
            }
        }
    }
    return 0;
}

/* Fork, temporal (XBOX_TEMPORAL_LOG=1): the fixed-function draws (RwIm2D,
 * pre-transformed, drawn by d3d8_shaders.c) of the 3D groups 0-6 are not
 * jittered; each distinct kind (path, group, vertex count, texture, blend)
 * is printed once, up to 64 of them, so they can be listed. */
static void temporal_ffp_note(const char *path, uint32_t n)
{
    static int log = -1, nseen;
    static uint32_t seen[64][5];
    uint32_t key[5];
    int i;
    if (log < 0) { const char *e = getenv("XBOX_TEMPORAL_LOG"); log = e && e[0] == '1'; }
    if (!log || g_tmp.on <= 0 || g_ph.phase != PGRAPH_PHASE_3D || g_ph.group < 0 || g_ph.group > 6) return;
    key[0] = path[0]; key[1] = (uint32_t)g_ph.group; key[2] = n;
    key[3] = g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0u;
    key[4] = g_pg.blend_enable ? (g_pg.blend_sfactor << 16 | g_pg.blend_dfactor) : 0u;
    for (i = 0; i < nseen; i++) if (!memcmp(seen[i], key, sizeof key)) return;
    if (nseen >= 64) return;
    memcpy(seen[nseen++], key, sizeof key);
    fprintf(stderr, "[TEMPORAL] not jittered: %s draw, group %d, %u vertices, tex0 %08X, blend %X/%X, image %u\n",
            path, g_ph.group, (unsigned)n, key[3], g_pg.blend_enable ? g_pg.blend_sfactor : 0u,
            g_pg.blend_enable ? g_pg.blend_dfactor : 0u, d3d8_PresentSeq());
}

/* XBOX_LIGHTMAP_FILTER=off|catmull|bspline|bspline-ref (hidden, default off): see
 * pgraph_d3d11_set_lightmap_filter. -1 = not read yet. */
static volatile int g_lm_filter = -1;

static int lightmap_filter_mode(void)
{
    if (g_lm_filter < 0) {
        const char *e = getenv("XBOX_LIGHTMAP_FILTER");
        int m = !e ? 0 : !strcmp(e, "catmull") ? 1 : !strcmp(e, "bspline") ? 2
                : !strcmp(e, "bspline-ref") ? 5 : 0;
        if (m)
            fprintf(stderr, "[NV2A-PSH] lightmap filter %s\n", e);
        g_lm_filter = m;
    }
    return g_lm_filter;
}

int pgraph_d3d11_set_lightmap_filter(int mode)
{
    g_lm_filter = mode == 1 || mode == 2 || mode == 5 ? mode : 0;   /* 5: diagnostic (nv2a_psh.c) */
    return g_lm_filter;
}

int pgraph_d3d11_lightmap_filter(void)
{
    return lightmap_filter_mode();
}

extern int d3d8_pump_memo2_on(void);            /* XBOX_FIX_PUMP_MEMO2 (d3d8_nv2a.c) */
static unsigned long long g_psh_memo2_hits;     /* pixel shader keys found in the older memo entry (XBOX_SUBST_TIME) */

/* -- Fork: recipes of the combiner pixel shaders (d3d8_shprewarm.h) --
 * A recipe is the state of a pixel shader without what the session's
 * settings put in it, plus whether the lightmap filter applies; the
 * prewarm thread puts this session's settings back. psh_settings() is the
 * one place where the draws set those fields too, so both give the same
 * state, the same key and the same HLSL. */
static int g_psh_on = -1, g_psh_show = -1;

static void psh_env_init(void)
{
    if (g_psh_on < 0) { const char *e = getenv("XBOX_NV2A_PSH"); g_psh_on = !(e && e[0] == '0'); }
    if (g_psh_show < 0) {
        static const char *const names[] = { "t0", "t1", "t2", "t3", "v0", "v1", "fog", "r0", "r1" };
        const char *e = getenv("XBOX_NV2A_PSH_SHOW");
        int k, show = 0;
        for (k = 0; e && k < 9; k++)
            if (!strcmp(e, names[k])) show = k + 1;
        g_psh_show = show;
    }
    snow_relief_init();
    lightmap_filter_mode();
}

/* Whether the lightmap filter (XBOX_LIGHTMAP_FILTER) is offered to this
 * draw's stage 1, whatever the setting: a 2D 128 x 128 swizzled or DXT
 * texture read bilinear when magnified (the terrain's lightmap atlas);
 * t: the texture bound to stage 1. */
static int lm_eligible(IDirect3DTexture8 *t)
{
    uint32_t f = g_pg.tex[1].format, color = TEXFMT_COLOR(f), xf, bb;
    uint32_t mag = (g_pg.tex[1].filter >> 24) & 0xF;
    return g_pg.tex[1].enabled && mag != 1 && !btnicons_point(t) && TEXFMT_SIZE_U(f) == 7
           && TEXFMT_SIZE_V(f) == 7 && ((f >> 4) & 0xF) == 2 && !((f >> 2) & 1)
           && (tex_is_swizzled(color) || tex_dxt_format(color, &xf, &bb));
}

/* The fields of a pixel-shader state that come from the settings, but the
 * lightmap filter (set where the texture is known). */
static void psh_settings(Nv2aPshState *ps)
{
    ps->simple = (uint8_t)!g_psh_on;
    ps->show = (uint8_t)g_psh_show;
    ps->relief_off = (uint8_t)(100 - g_relief);
    ps->relief_show = (uint8_t)g_relief_show;
    ps->snow_look = ps->snow_relief = ps->snow_expo = ps->snow_pivot = ps->snow_knee = 0;
    ps->snow_fade[0] = ps->snow_fade[1] = 0;
    if (g_snow_look) {
        ps->snow_look = (uint8_t)g_snow_look;
        ps->snow_relief = (uint8_t)g_snow_relief;
        ps->snow_expo = (uint8_t)g_snow_expo;
        ps->snow_pivot = (uint8_t)g_snow_pivot;
        ps->snow_knee = (uint8_t)g_snow_knee;
        ps->snow_fade[0] = (uint16_t)g_snow_fade[0];
        ps->snow_fade[1] = (uint16_t)g_snow_fade[1];
    }
}

/* A shader the pump built itself: its recipe to the learned list. */
static void psh_note(const Nv2aPshState *ps, IDirect3DTexture8 *t1)
{
    uint8_t rec[sizeof(Nv2aPshState) + 1];
    Nv2aPshState n;
    memcpy(&n, ps, sizeof n);
    n.simple = n.show = n.relief_off = n.relief_show = 0;
    n.snow_look = n.snow_relief = n.snow_expo = n.snow_pivot = n.snow_knee = 0;
    n.snow_fade[0] = n.snow_fade[1] = 0;
    n.lm_filter = 0;
    memcpy(rec, &n, sizeof n);
    rec[sizeof n] = (uint8_t)lm_eligible(t1);
    shpw_note(SHPW_PS, rec, (int)sizeof rec);
}

/* The prewarm thread: a recipe with this session's settings -> key, HLSL.
 * The settings are read before the thread starts and never change after. */
static int psh_recipe_hlsl(const void *rec, int size, uint64_t *key, char *buf, int cap)
{
    Nv2aPshState ps;
    if (size != (int)sizeof ps + 1) return -1;
    memcpy(&ps, rec, sizeof ps);
    psh_settings(&ps);
    ps.lm_filter = ((const uint8_t *)rec)[sizeof ps] ? (uint8_t)lightmap_filter_mode() : 0;
    *key = nv2a_psh_key(&ps);
    return nv2a_psh_generate(&ps, buf, cap);
}

/* XBOX_PERF_DETAIL: counts for two ways of not deriving a program draw's
 * state again. Nothing is skipped here; this only counts.
 *  - Against the previous draw: how often each group of the state it derives
 *    is exactly as the previous program draw left it -- the render states
 *    (depth, blend, stencil, colour mask, alpha test, culling), each enabled
 *    texture stage's registers, the combiners (their factors apart: those are
 *    pixel shader constants), the vertex program, the vertex arrays' formats.
 *  - Against the previous presented frame: whether a draw with the same state
 *    key (all of the above plus fog, specular, points, draw mode) was drawn
 *    there, at the same position in the frame or anywhere, without and with
 *    the vertex arrays' addresses and the vertex count in the key; and what
 *    building and looking up such a key costs per draw (TSC, converted with
 *    QPC over the same second).
 * The key does not hold everything the translator reads (constants, guest
 * memory contents, the fork's settings): its hit rates are upper bounds. One
 * [GROUPS] line a second (QPC ms, the clock of the perf CSV). */
#define GK_MAX 8192u                    /* draws per frame kept by position */
#define GK_SET 16384u                   /* keys of one frame, open addressing */
static uint64_t gk_mix(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    while (n >= 8) {
        uint64_t w;
        memcpy(&w, b, 8);
        h = (h ^ w) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
        b += 8;
        n -= 8;
    }
    while (n--) h = (h ^ *b++) * 0x100000001B3ull;
    return h;
}
static int gk_has(const uint64_t *set, uint64_t k)
{
    unsigned i = (unsigned)(k ^ (k >> 31)) & (GK_SET - 1u);
    while (set[i]) {
        if (set[i] == k) return 1;
        i = (i + 1u) & (GK_SET - 1u);
    }
    return 0;
}
static void gk_put(uint64_t *set, uint64_t k)
{
    unsigned i = (unsigned)(k ^ (k >> 31)) & (GK_SET - 1u);
    while (set[i]) {
        if (set[i] == k) return;
        i = (i + 1u) & (GK_SET - 1u);
    }
    set[i] = k;
}

static void groups_count(uint32_t count)
{
    struct rs_g {
        int depth_test, depth_mask, blend_enable, stencil_test, alpha_test, cull_enable;
        uint32_t depth_func, blend_sfactor, blend_dfactor, stencil_func, stencil_ref;
        uint32_t stencil_mask_read, stencil_mask_write, stencil_op[3], color_mask;
        uint32_t alpha_func, alpha_ref, cull_face, front_face;
    };
    struct tex_g { uint32_t offset, format, control0, filter, address, control1, image_rect; int enabled; };
    struct comb_g {
        uint32_t a_icw[8], a_ocw[8], c_icw[8], c_ocw[8];
        uint32_t control, stage_program, other_input, dot_map, cw0, cw1, spec_fog[2];
    };
    struct ex_g {
        uint64_t prog;
        uint32_t fmt[16];
        int fog_enable, specular_enable, point_params_enable, point_smooth;
        uint32_t fog_mode, fog_gen, light_control, point_size, draw_mode, zmin_max, control0, pad;
    };
    struct addr_g { uint32_t off[16], count; };
    typedef struct { uint64_t s, f; } PosKey;
    static struct rs_g prs;
    static struct tex_g ptex[4];
    static struct comb_g pcomb;
    static uint32_t pfac[16];
    static struct ex_g pex;
    static int have;
    static double t0;
    static unsigned long long tsc0, cyc;
    static unsigned n, rs, comb, fac, prog, fmt, all, st_on, st_same;
    static unsigned pos_s, any_s, pos_f, any_f, early;
    static uint64_t *sets;              /* [2 frames][2 keys][GK_SET] */
    static PosKey *pos;                 /* [2 frames][GK_MAX] */
    static unsigned seq_cur, n_cur, n_prev;
    static int cur, seq_have;
    struct rs_g r;
    struct tex_g t[4];
    struct comb_g c;
    struct ex_g x;
    struct addr_g y;
    uint32_t fc[16];
    uint64_t ks, kf, *set_cur, *set_prev;
    PosKey *pos_cur, *pos_prev;
    unsigned long long c0;
    unsigned seq = d3d8_PresentSeq();
    int s, same_rs, same_comb, same_prog, same_fmt, same_tex = 1, hit_s;
    double now = perf_now();

    if (!sets) {
        sets = (uint64_t *)calloc(4u * GK_SET, sizeof *sets);
        pos = (PosKey *)calloc(2u * GK_MAX, sizeof *pos);
        if (!sets || !pos) { free(sets); free(pos); sets = NULL; pos = NULL; return; }
    }
    if (!seq_have || seq != seq_cur) {  /* a new frame: the current one becomes the previous */
        cur ^= 1;
        memset(sets + (size_t)cur * 2u * GK_SET, 0, 2u * GK_SET * sizeof *sets);
        n_prev = seq_have ? n_cur : 0;
        n_cur = 0;
        seq_cur = seq;
        seq_have = 1;
    }
    set_cur = sets + (size_t)cur * 2u * GK_SET;
    set_prev = sets + (size_t)(cur ^ 1) * 2u * GK_SET;
    pos_cur = pos + (size_t)cur * GK_MAX;
    pos_prev = pos + (size_t)(cur ^ 1) * GK_MAX;

    c0 = __rdtsc();                     /* the key's cost: from here to its first lookup */
    memset(&r, 0, sizeof r);
    r.depth_test = g_pg.depth_test; r.depth_mask = g_pg.depth_mask; r.blend_enable = g_pg.blend_enable;
    r.stencil_test = g_pg.stencil_test; r.alpha_test = g_pg.alpha_test; r.cull_enable = g_pg.cull_enable;
    r.depth_func = g_pg.depth_func; r.blend_sfactor = g_pg.blend_sfactor; r.blend_dfactor = g_pg.blend_dfactor;
    r.stencil_func = g_pg.stencil_func; r.stencil_ref = g_pg.stencil_ref;
    r.stencil_mask_read = g_pg.stencil_mask_read; r.stencil_mask_write = g_pg.stencil_mask_write;
    memcpy(r.stencil_op, g_pg.stencil_op, sizeof r.stencil_op);
    r.color_mask = g_pg.color_mask; r.alpha_func = g_pg.alpha_func; r.alpha_ref = g_pg.alpha_ref;
    r.cull_face = g_pg.cull_face; r.front_face = g_pg.front_face;
    for (s = 0; s < 4; s++) {
        memset(&t[s], 0, sizeof t[s]);
        t[s].offset = g_pg.tex[s].offset; t[s].format = g_pg.tex[s].format;
        t[s].control0 = g_pg.tex[s].control0; t[s].filter = g_pg.tex[s].filter;
        t[s].address = g_pg.tex[s].address; t[s].control1 = g_pg.tex[s].control1;
        t[s].image_rect = g_pg.tex[s].image_rect; t[s].enabled = g_pg.tex[s].enabled;
    }
    memset(&c, 0, sizeof c);
    memcpy(c.a_icw, g_pg.comb_alpha_icw, sizeof c.a_icw); memcpy(c.a_ocw, g_pg.comb_alpha_ocw, sizeof c.a_ocw);
    memcpy(c.c_icw, g_pg.comb_color_icw, sizeof c.c_icw); memcpy(c.c_ocw, g_pg.comb_color_ocw, sizeof c.c_ocw);
    c.control = g_pg.comb_control; c.stage_program = g_pg.shader_stage_program;
    c.other_input = g_pg.shader_other_stage_input; c.dot_map = g_pg.dot_rgbmapping;
    c.cw0 = g_pg.spec_fog_cw0; c.cw1 = g_pg.spec_fog_cw1;
    memcpy(c.spec_fog, g_pg.specular_fog_factor, sizeof c.spec_fog);
    memset(&x, 0, sizeof x);
    x.prog = g_pg.prog_hash;
    for (s = 0; s < 16; s++) x.fmt[s] = g_pg.vattr[s].format;
    x.fog_enable = g_pg.fog_enable; x.specular_enable = g_pg.specular_enable;
    x.point_params_enable = g_pg.point_params_enable; x.point_smooth = g_pg.point_smooth;
    x.fog_mode = g_pg.fog_mode; x.fog_gen = g_pg.fog_gen; x.light_control = g_pg.light_control;
    x.point_size = g_pg.point_size; x.draw_mode = g_pg.draw_mode;
    x.zmin_max = g_pg.zmin_max_control; x.control0 = g_pg.control0;
    ks = gk_mix(gk_mix(gk_mix(gk_mix(0x243F6A8885A308D3ull, &r, sizeof r), t, sizeof t), &c, sizeof c), &x, sizeof x) | 1u;
    hit_s = gk_has(set_prev, ks);
    cyc += __rdtsc() - c0;

    memset(&y, 0, sizeof y);
    for (s = 0; s < 16; s++) y.off[s] = g_pg.vattr[s].offset;
    y.count = count;
    kf = gk_mix(ks, &y, sizeof y) | 1u;
    any_s += (unsigned)hit_s;
    any_f += (unsigned)gk_has(set_prev + GK_SET, kf);
    early += (unsigned)gk_has(set_cur, ks);
    if (n_cur < n_prev && n_cur < GK_MAX) {
        pos_s += (unsigned)(pos_prev[n_cur].s == ks);
        pos_f += (unsigned)(pos_prev[n_cur].f == kf);
    }
    gk_put(set_cur, ks);
    gk_put(set_cur + GK_SET, kf);
    if (n_cur < GK_MAX) { pos_cur[n_cur].s = ks; pos_cur[n_cur].f = kf; }
    n_cur++;

    memcpy(fc, g_pg.comb_factor0, sizeof g_pg.comb_factor0);
    memcpy(fc + 8, g_pg.comb_factor1, sizeof g_pg.comb_factor1);
    same_rs = have && !memcmp(&r, &prs, sizeof r);
    same_comb = have && !memcmp(&c, &pcomb, sizeof c);
    same_prog = have && x.prog == pex.prog;
    same_fmt = have && !memcmp(x.fmt, pex.fmt, sizeof x.fmt);
    for (s = 0; s < 4; s++) {
        int same = have && !memcmp(&t[s], &ptex[s], sizeof t[s]);
        if (t[s].enabled) { st_on++; st_same += (unsigned)same; }
        if (!same) same_tex = 0;
    }
    n++;
    rs += (unsigned)same_rs; comb += (unsigned)same_comb; prog += (unsigned)same_prog; fmt += (unsigned)same_fmt;
    fac += (unsigned)(have && !memcmp(fc, pfac, sizeof fc));
    all += (unsigned)(same_rs && same_comb && same_prog && same_fmt && same_tex);
    prs = r; pcomb = c; pex = x;
    memcpy(ptex, t, sizeof ptex); memcpy(pfac, fc, sizeof pfac);
    have = 1;
    if (!t0) { t0 = now; tsc0 = __rdtsc(); }
    if (now - t0 >= 1000.0) {
        double tsc_per_ms = (double)(__rdtsc() - tsc0) / (now - t0);
        fprintf(stderr, "[GROUPS] t=%.3f draws %u | previous draw same: rs %u comb %u factors %u prog %u vfmt %u all %u;"
                " stages on %u same %u | previous frame same key: here %u anywhere %u; with addresses: here %u anywhere %u;"
                " earlier this frame %u | key %.0f ns/draw\n",
                now, n, rs, comb, fac, prog, fmt, all, st_on, st_same, pos_s, any_s, pos_f, any_f, early,
                tsc_per_ms > 0.0 && n ? (double)cyc / n / tsc_per_ms * 1e6 : 0.0);
        t0 = now;
        tsc0 = __rdtsc();
        cyc = 0;
        n = rs = comb = fac = prog = fmt = all = st_on = st_same = 0;
        pos_s = any_s = pos_f = any_f = early = 0;
    }
}

static void draw_program(const uint32_t *indices, uint32_t start, uint32_t count)
{
    static ProgVertex *vb = NULL, *tb = NULL;
    static uint8_t *okb = NULL;
    static float *psb = NULL;               /* point sizes, for mode 1 */
    static uint32_t cap = 0;
    IDirect3DDevice8 *dev;
    uint32_t i, n;
    int prim = D3DPT_TRIANGLELIST;
    int points = g_pg.draw_mode == 1;
    int wide = 0;                           /* lines drawn as quads (lines_wide) */
    Nv2aVshDraw gd;
    int gpu = 0;
    double pt0 = g_perf_on ? perf_now() : 0.0;
    double pq = 0.0;                            /* XBOX_PERF_DETAIL sub-zones */

    if (count == 0)
        return;
    g_mg_cur_plain = 0;
    if (g_vl_on > 0) vl_draw_seen(indices, start, g_vl_cur_view);     /* fork: distance veil */
    wide = g_pg.draw_mode >= 2 && g_pg.draw_mode <= 4 && lines_wide();
    if (count > cap) {
        uint32_t c = count < 4096 ? 4096 : count;
        ProgVertex *a = (ProgVertex *)realloc(vb, c * sizeof *a);
        ProgVertex *b;
        uint8_t *k;
        if (!a) return;
        vb = a;
        b = (ProgVertex *)realloc(tb, 6u * c * sizeof *b);
        if (!b) return;
        tb = b;
        k = (uint8_t *)realloc(okb, c);
        if (!k) return;
        okb = k;
        {
            float *f = (float *)realloc(psb, c * sizeof *f);
            if (!f) return;
            psb = f;
        }
        cap = c;
    }
    {
        /* XBOX_NV2A_PICK needs the CPU-transformed vertices: take the CPU
         * path, but only in the frames XBOX_NV2A_DRAWLOG selects, so the
         * run keeps GPU timing up to the frame being examined. */
        /* The window is g_drawlog_lo/n, so the diag `drawlog` command arms
         * it live as well. */
        static int pick_cpu = -1;
        int f = (int)d3d8_PresentSeq();
        if (g_perf_detail) pq = perf_now();
        if (pick_cpu < 0) pick_cpu = getenv("XBOX_NV2A_PICK") != NULL;
        gpu = !(pick_cpu && g_drawlog_lo >= 0 && f >= g_drawlog_lo && f < g_drawlog_lo + g_drawlog_n)
              && !(g_panel.on && !g_panel.scale_only && g_ph.phase == PGRAPH_PHASE_HUD)  /* panel ends: CPU */
              && !wide                                  /* quads built on the CPU (few draws) */
              && gpu_prepare(&gd, indices, start, count);
        if (g_perf_detail) perf_add(PZ_PREP, perf_now() - pq);
    }
    if (gpu) {
        n = gd.nindices;
        prim = gd.topology;
    } else if (indices && points) {
        /* Indexed points: no reuse to exploit, and each needs its size. */
        for (i = 0; i < count; i++)
            okb[i] = (uint8_t)vsh_vertex(indices[i], &vb[i], &psb[i]);
    } else if (indices) {
        /* An indexed list references each vertex several times; run the
         * program once per distinct index. Stamped slots avoid clearing the
         * cache between draws. Ranges wider than the cache fall back to one
         * run per reference. */
        #define VCACHE 65536u
        static uint32_t *stamp = NULL, now = 0;
        static ProgVertex *cv = NULL;
        static uint8_t *cok = NULL;
        uint32_t lo = indices[0], hi = indices[0];
        for (i = 1; i < count; i++) {
            if (indices[i] < lo) lo = indices[i];
            if (indices[i] > hi) hi = indices[i];
        }
        if (!stamp) {
            stamp = (uint32_t *)calloc(VCACHE, sizeof *stamp);
            cv = (ProgVertex *)malloc(VCACHE * sizeof *cv);
            cok = (uint8_t *)malloc(VCACHE);
        }
        if (stamp && cv && cok && hi - lo < VCACHE) {
            if (++now == 0) { memset(stamp, 0, VCACHE * sizeof *stamp); now = 1; }
            for (i = 0; i < count; i++) {
                uint32_t k = indices[i] - lo;
                if (stamp[k] != now) {
                    cok[k] = (uint8_t)vsh_vertex(indices[i], &cv[k], NULL);
                    stamp[k] = now;
                }
                vb[i] = cv[k];
                okb[i] = cok[k];
            }
        } else {
            for (i = 0; i < count; i++)
                okb[i] = (uint8_t)vsh_vertex(indices[i], &vb[i], NULL);
        }
        #undef VCACHE
    } else {
        for (i = 0; i < count; i++)
            okb[i] = (uint8_t)vsh_vertex(start + i, &vb[i], points ? &psb[i] : NULL);
    }
    /* XBOX_VSH_DUMPDRAW=N (diagnostic): for up to N large draws (>= 64
     * vertices, sampled every 2000th program draw), print the attribute
     * formats, the first vertex's inputs and the program's outputs. */
    {
        static int dumps = -1;
        if (dumps < 0) { const char *e = getenv("XBOX_VSH_DUMPDRAW"); dumps = e ? atoi(e) : 0; }
        if (dumps > 0 && count >= 64 && (g_vs.prog_draws % 2000) == 0) {
            float in[16][4], out[VSHCPU_OUT_REGS][4];
            uint32_t v0 = indices ? indices[0] : start;
            int a;
            dumps--;
            for (a = 0; a < 16; a++) va_fetch4(a, v0, in[a]);
            vshcpu_run(g_pg.prog_dec, g_pg.prog_len, (const float (*)[4])in, g_pg.vconst, out);
            fprintf(stderr, "[VSHDUMP] draw %u mode %u count %u idx0 %u prog@%u len %d inputs %04X\n",
                    g_vs.prog_draws, g_pg.draw_mode, count, v0, g_pg.prog_start, g_pg.prog_len,
                    g_pg.prog_inputs);
            for (a = 0; a < 16; a++)
                if (g_pg.vattr[a].format & 0xF0u)
                    fprintf(stderr, "[VSHDUMP]   v%-2d fmt %08X off %08X = %g %g %g %g\n", a,
                            g_pg.vattr[a].format, g_pg.vattr[a].offset,
                            in[a][0], in[a][1], in[a][2], in[a][3]);
            fprintf(stderr, "[VSHDUMP]   oPos %g %g %g %g  oD0 %g %g %g %g  oT0 %g %g\n",
                    out[0][0], out[0][1], out[0][2], out[0][3], out[3][0], out[3][1], out[3][2],
                    out[3][3], out[9][0], out[9][1]);
            for (a = 0; a < g_pg.prog_len && a < 40; a++) {
                char b[200];
                vshcpu_format(&g_pg.prog_dec[a], b, sizeof b);
                fprintf(stderr, "[VSHDUMP]   %2d %s\n", a, b);
            }
            fflush(stderr);
        }
    }
    /* XBOX_NV2A_DRAWLOG=F[:N] (diagnostic): describe every program draw of
     * frames F..F+N-1 (numbered like the XBOX_D3D_DUMP frames) -- texture stages, combiners,
     * blend, and the first vertex's program outputs. */
    {
        int lo, n_frames;
        if (g_drawlog_lo == -2) {
            const char *e = getenv("XBOX_NV2A_DRAWLOG");
            g_drawlog_lo = e ? atoi(e) : -1;
            if (e && strchr(e, ':')) g_drawlog_n = atoi(strchr(e, ':') + 1);
        }
        lo = g_drawlog_lo; n_frames = g_drawlog_n;
        static int only_mode = -2;
        if (only_mode == -2) {   /* XBOX_NV2A_DRAWLOG_MODE=N: only draws of that primitive mode */
            const char *e = getenv("XBOX_NV2A_DRAWLOG_MODE");
            only_mode = e ? atoi(e) : -1;
        }
        if (lo >= 0 && (int)d3d8_PresentSeq() >= lo && (int)d3d8_PresentSeq() < lo + n_frames &&
            (only_mode < 0 || (int)g_pg.draw_mode == only_mode))
            drawlog_program_draw(indices, indices ? indices[0] : start, count);
    }
    {
        /* XBOX_NV2A_SKIPTEX=<hex offset> (diagnostic): drop program draws
         * whose stage 0 samples that texture offset -- "what is under it". */
        static int init = 0;
        static uint32_t skip_off = 0;
        if (!init) { const char *e = getenv("XBOX_NV2A_SKIPTEX"); init = 1; if (e) skip_off = (uint32_t)strtoul(e, NULL, 16); }
        if (skip_off && g_pg.tex[0].enabled && g_pg.tex[0].offset == skip_off)
            return;
    }
    if (g_skip_prog) {
        uint32_t h = 2166136261u;
        int k;
        for (k = 0; k < g_pg.prog_len; k++) {
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][1]) * 16777619u;
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][2]) * 16777619u;
            h = (h ^ g_pg.prog[(g_pg.prog_start + k) % VSHCPU_SLOTS][3]) * 16777619u;
        }
        if (h == g_skip_prog) return;
    }
    if (gpu) {
        /* n and prim come from gpu_prepare; the vertices never touch the CPU. */
    } else if (points) {
        /* Points become screen-aligned squares of the program's point size
         *. D3D11 rasterises points as single pixels, so the
         * title's additive glow sprites -- the light pool under the rider in
         * character select, the haze in the cave -- had vanished. With
         * SET_POINT_SMOOTH_ENABLE stage 3 samples the sprite coordinate,
         * 0..1 from the top-left corner (xemu: gl_PointCoord). */
        n = points_squares(vb, okb, psb, count, tb);
        prim = D3DPT_TRIANGLELIST;
    } else if (wide) {
        n = lines_quads(g_pg.draw_mode, vb, okb, count, tb);
        prim = D3DPT_TRIANGLELIST;
    } else {
        n = assemble(g_pg.draw_mode, vb, okb, count, tb, &prim);
    }
    {
        /* XBOX_NV2A_PRIMLOG=1 (diagnostic): every 5 s, the non-triangle
         * program draws -- mode, texture, blend, point size -- grouped. */
        static int on = -1;
        static struct { uint32_t key[4]; unsigned n, verts; float smin, smax, ssum; float pp[8]; } g[64];
        static int ng;
        static DWORD last;
        if (on < 0) { const char *e = getenv("XBOX_NV2A_PRIMLOG"); on = e && e[0] == '1'; }
        if (on && g_pg.draw_mode >= 1 && g_pg.draw_mode <= 4) {
            uint32_t key[4];
            g_primlog_wide += wide ? 1u : 0u;
            int k;
            key[0] = g_pg.draw_mode | (g_pg.point_params_enable << 8) | (g_pg.point_smooth << 9);
            key[1] = g_pg.tex[3].enabled ? g_pg.tex[3].offset : g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0;
            key[2] = g_pg.tex[3].enabled ? g_pg.tex[3].format : g_pg.tex[0].enabled ? g_pg.tex[0].format : 0;
            key[3] = (g_pg.blend_enable ? 0x80000000u : 0) | (g_pg.blend_sfactor << 16) | g_pg.blend_dfactor;
            for (k = 0; k < ng; k++)
                if (!memcmp(g[k].key, key, sizeof key)) break;
            if (k == ng && ng < 64) {
                memset(&g[ng], 0, sizeof g[ng]);
                memcpy(g[ng].key, key, sizeof key); g[ng].smin = 1e30f; g[ng].smax = -1e30f;
                memcpy(g[ng].pp, g_pg.point_params, sizeof g[ng].pp);
                ng++;
            }
            if (k < ng) {
                uint32_t v;
                g[k].n++; g[k].verts += count;
                for (v = 0; points && !gpu && v < count; v++) {
                    float s = psb[v];
                    if (s < g[k].smin) g[k].smin = s;
                    if (s > g[k].smax) g[k].smax = s;
                    g[k].ssum += s;
                }
            }
        }
        if (on && GetTickCount() - last > 5000) {
            int k;
            last = GetTickCount();
            fprintf(stderr, "[PRIMLOG] present %u, %d groups, line width %u/8, lines widened %u, "
                    "fixed-mode points %u lines %u\n", d3d8_PresentSeq(), ng, g_pg.line_width,
                    g_primlog_wide, g_primlog_ff[0], g_primlog_ff[1]);
            g_primlog_wide = g_primlog_ff[0] = g_primlog_ff[1] = 0;
            for (k = 0; k < ng; k++)
                fprintf(stderr, "[PRIMLOG]   mode %u params %u smooth %u tex %08X fmt %08X blend %08X: %u draws %u verts size %.2f..%.2f\n",
                        g[k].key[0] & 0xFF, (g[k].key[0] >> 8) & 1, (g[k].key[0] >> 9) & 1, g[k].key[1], g[k].key[2],
                        g[k].key[3], g[k].n, g[k].verts, g[k].smin, g[k].smax);
            for (k = 0; k < ng; k++)
                fprintf(stderr, "[PRIMLOG]   group %d: mean size %.2f, point params %g %g %g %g %g %g %g %g, POINT_SIZE %u\n",
                        k, g[k].verts ? g[k].ssum / g[k].verts : 0.0f, g[k].pp[0], g[k].pp[1], g[k].pp[2],
                        g[k].pp[3], g[k].pp[4], g[k].pp[5], g[k].pp[6], g[k].pp[7], g_pg.point_size);
            ng = 0;
        }
    }
    {
        /* XBOX_NV2A_PICK=x,y (diagnostic): name every program draw whose
         * assembled triangles cover pixel (x,y), in the frames XBOX_NV2A_DRAWLOG
         * selects (all frames if it is unset) -- "which draw made this
         * pixel", with its interpolated oT0..oT3 and colours there. */
        static int pick = -1;
        static float px, py;
        if (pick < 0) {
            const char *e = getenv("XBOX_NV2A_PICK");
            pick = e && sscanf(e, "%f,%f", &px, &py) == 2;
        }
        if (pick && !gpu && prim == D3DPT_TRIANGLELIST) {
            const char *dl = getenv("XBOX_NV2A_DRAWLOG");
            int lo = dl ? atoi(dl) : 0, nf = (dl && strchr(dl, ':')) ? atoi(strchr(dl, ':') + 1) : 1;
            int f = (int)d3d8_PresentSeq();
            if (!dl || (f >= lo && f < lo + nf)) {
                uint32_t t;
                for (t = 0; t + 2 < n; t += 3) {
                    const ProgVertex *a = &tb[t], *b = &tb[t + 1], *c = &tb[t + 2];
                    float d = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
                    float l1, l2, l0;
                    if (d == 0.0f) continue;
                    l1 = ((px - a->x) * (c->y - a->y) - (c->x - a->x) * (py - a->y)) / d;
                    l2 = ((b->x - a->x) * (py - a->y) - (px - a->x) * (b->y - a->y)) / d;
                    l0 = 1.0f - l1 - l2;
                    if (l0 < 0.0f || l1 < 0.0f || l2 < 0.0f) continue;
                    fprintf(stderr, "[PICK] f%d draw %u mode %u n %u z %.5f blend %d %X/%X ztest %d/%d stages %d prog %08X "
                            "t0 %08X t1 %08X t2 %08X t3 %08X | oT0 %.3f %.3f oT1 %.3f %.3f oT2 %.3f %.3f oT3 %.3f %.3f %.3f %.3f "
                            "d0 %.2f %.2f %.2f %.2f d1 %.2f %.2f %.2f %.2f\n",
                            f, g_vs.prog_draws, g_pg.draw_mode, count, l0 * a->z + l1 * b->z + l2 * c->z,
                            g_pg.blend_enable, g_pg.blend_sfactor, g_pg.blend_dfactor, g_pg.depth_test, g_pg.depth_mask,
                            (int)(g_pg.comb_control & 0xFF), g_pg.shader_stage_program,
                            g_pg.tex[0].enabled ? g_pg.tex[0].offset : 0, g_pg.tex[1].enabled ? g_pg.tex[1].offset : 0,
                            g_pg.tex[2].enabled ? g_pg.tex[2].offset : 0, g_pg.tex[3].enabled ? g_pg.tex[3].offset : 0,
                            l0 * a->t[0][0] + l1 * b->t[0][0] + l2 * c->t[0][0], l0 * a->t[0][1] + l1 * b->t[0][1] + l2 * c->t[0][1],
                            l0 * a->t[1][0] + l1 * b->t[1][0] + l2 * c->t[1][0], l0 * a->t[1][1] + l1 * b->t[1][1] + l2 * c->t[1][1],
                            l0 * a->t[2][0] + l1 * b->t[2][0] + l2 * c->t[2][0], l0 * a->t[2][1] + l1 * b->t[2][1] + l2 * c->t[2][1],
                            l0 * a->t[3][0] + l1 * b->t[3][0] + l2 * c->t[3][0], l0 * a->t[3][1] + l1 * b->t[3][1] + l2 * c->t[3][1],
                            l0 * a->t[3][2] + l1 * b->t[3][2] + l2 * c->t[3][2], l0 * a->t[3][3] + l1 * b->t[3][3] + l2 * c->t[3][3],
                            a->d0[0], a->d0[1], a->d0[2], a->d0[3], a->d1[0], a->d1[1], a->d1[2], a->d1[3]);
                    fprintf(stderr, "[PICK]    stencil %d func %X ref %02X rmask %02X wmask %02X ops %X/%X/%X  cmask %08X  cull %d face %X front %X  zfunc %X  atest %d func %X ref %02X\n",
                            g_pg.stencil_test, g_pg.stencil_func, g_pg.stencil_ref, g_pg.stencil_mask_read,
                            g_pg.stencil_mask_write, g_pg.stencil_op[0], g_pg.stencil_op[1], g_pg.stencil_op[2],
                            g_pg.color_mask, g_pg.cull_enable, g_pg.cull_face, g_pg.front_face, g_pg.depth_func,
                            g_pg.alpha_test, g_pg.alpha_func, g_pg.alpha_ref & 0xFF);
                    break;
                }
            }
        }
    }
    g_vs.prog_draws++;
    g_vs.prog_verts += count;
    if (n == 0)
        return;

    dev = xbox_GetD3DDevice();
    if (!dev)
        return;
    if (g_perf_detail) { groups_count(count); pq = perf_now(); }
    apply_draw_state_ex(dev, 1);
    {
        /* apply_draw_state forces the 2D path's settings -- no depth, blend
         * always on. 3D geometry needs the title's own: opaque meshes whose
         * program leaves diffuse alpha at 0 vanish under forced blending, and
         * without depth the scene draws in submission order. GL compare and
         * blend enums map onto D3D's by offset / table. Alpha test runs in
         * the generated pixel shader. */
        uint32_t zf = g_pg.depth_func >= 0x200 && g_pg.depth_func <= 0x207
                    ? g_pg.depth_func - 0x200 + 1 : D3DCMP_LESSEQUAL;
        {
            /* XBOX_VSH_NODEPTH=1 (diagnostic) turns the depth test off. */
            static int nodepth = -1;
            if (nodepth < 0) { const char *e = getenv("XBOX_VSH_NODEPTH"); nodepth = e && e[0] == '1'; }
            rs_set(dev, D3DRS_ZENABLE, (g_pg.depth_test && !nodepth) ? TRUE : FALSE);
        }
        rs_set(dev, D3DRS_ZFUNC, zf);
        rs_set(dev, D3DRS_ZWRITEENABLE, g_pg.depth_mask ? TRUE : FALSE);
        rs_set(dev, D3DRS_ALPHABLENDENABLE, g_pg.blend_enable ? TRUE : FALSE);
        rs_set(dev, D3DRS_SRCBLEND, nv2a_blend_to_d3d(g_pg.blend_sfactor));
        rs_set(dev, D3DRS_DESTBLEND, nv2a_blend_to_d3d(g_pg.blend_dfactor));
        rs_set(dev, D3DRS_ALPHATESTENABLE, FALSE);
        rs_set(dev, D3DRS_FOGENABLE, FALSE);
        rs_set(dev, D3DRS_SPECULARENABLE, FALSE);
        {
            /* Stencil and colour mask. Character select marks
             * the spotlight's volume in the stencil buffer (quads drawn with
             * blend ZERO/ONE, depth test on, depth write off) and then darkens
             * everything outside it with a full-screen ZERO/SRC_ALPHA quad;
             * without the stencil test the light pool was darkened too.
             * GL compare enums map onto D3D's by offset, ops by table. */
            /* D3D8 stencil ops: KEEP 1 ZERO 2 REPLACE 3 INCRSAT 4 DECRSAT 5 INVERT 6
             * INCR 7 DECR 8; colour write bits R 1 G 2 B 4 A 8. */
            static const struct { uint32_t nv; DWORD d3d; } ops[] = {
                { 0x1E00, 1 }, { 0x0000, 2 },
                { 0x1E01, 3 }, { 0x1E02, 4 },
                { 0x1E03, 5 }, { 0x150A, 6 },
                { 0x8507, 7 }, { 0x8508, 8 },
            };
            static const D3DRENDERSTATETYPE op_rs[3] = { D3DRS_STENCILFAIL, D3DRS_STENCILZFAIL, D3DRS_STENCILPASS };
            uint32_t m = g_pg.color_mask;
            int k, j;
            rs_set(dev, D3DRS_STENCILENABLE, g_pg.stencil_test ? TRUE : FALSE);
            if (g_pg.stencil_test) {
                rs_set(dev, D3DRS_STENCILFUNC,
                    g_pg.stencil_func >= 0x200 && g_pg.stencil_func <= 0x207
                        ? g_pg.stencil_func - 0x200 + 1 : D3DCMP_ALWAYS);
                rs_set(dev, D3DRS_STENCILREF, g_pg.stencil_ref);
                rs_set(dev, D3DRS_STENCILMASK, g_pg.stencil_mask_read);
                rs_set(dev, D3DRS_STENCILWRITEMASK, g_pg.stencil_mask_write);
                for (k = 0; k < 3; k++) {
                    DWORD v = 1;
                    for (j = 0; j < (int)(sizeof ops / sizeof ops[0]); j++)
                        if (ops[j].nv == g_pg.stencil_op[k]) v = ops[j].d3d;
                    rs_set(dev, op_rs[k], v);
                }
            }
            rs_set(dev, D3DRS_COLORWRITEENABLE,
                ((m >> 16) & 1 ? 1u : 0) | ((m >> 8) & 1 ? 2u : 0) |
                (m & 1 ? 4u : 0) | ((m >> 24) & 1 ? 8u : 0));
            /* The shadow quad -- a full-surface quad, stencil
             * tested, blend ZERO / SRC_ALPHA. With XBOX_SOFT_SHADOWS=1 the
             * device applies a soft version of it first; the quad then only
             * zeroes the stencil. Its darkness is the alpha of its diffuse
             * colour (the program run on the CPU for its four vertices, which
             * also give its extent: the soft passes stay inside it). */
            if (g_pg.stencil_test && g_pg.blend_enable && g_pg.blend_sfactor == 0 &&
                g_pg.blend_dfactor == 0x302 && count == 4 && d3d8_SoftShadowOn()) {
                static unsigned long long seen;
                ProgVertex q;
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, shade = 0.0f;
                uint32_t sw = g_pg.surface_clip_h >> 16, sh = g_pg.surface_clip_v >> 16, v;
                int ok = 1;
                for (v = 0; v < 4 && ok; v++) {
                    ok = vsh_vertex(indices ? indices[v] : start + v, &q, NULL);
                    if (q.x < x0) x0 = q.x;
                    if (q.x > x1) x1 = q.x;
                    if (q.y < y0) y0 = q.y;
                    if (q.y > y1) y1 = q.y;
                    if (v == 0) shade = q.d0[3];
                }
                if (ok && sw && sh && x1 > x0 && y1 > y0) {
                    if (shade < 0.0f) shade = 0.0f;
                    if (shade > 1.0f) shade = 1.0f;
                    if (seen++ < 4)
                        fprintf(stderr, "[SOFTSHADOW] quad %.0f,%.0f..%.0f,%.0f of %ux%u, shade %.3f\n",
                                x0, y0, x1, y1, sw, sh, shade);
                    if (d3d8_SoftShadowDraw(shade, g_pg.stencil_func >= 0x200 && g_pg.stencil_func <= 0x207
                                                       ? g_pg.stencil_func - 0x200 + 1 : D3DCMP_ALWAYS,
                                            g_pg.stencil_ref, g_pg.stencil_mask_read,
                                            x0 / (float)sw, y0 / (float)sh, x1 / (float)sw, y1 / (float)sh))
                        rs_set(dev, D3DRS_COLORWRITEENABLE, 0);
                }
            }
        }
    }
    if (g_perf_detail) { double t = perf_now(); perf_add(PZ_STATEW, t - pq); pq = t; }

    /* The NV2A pixel pipeline itself -- all four texture stages
     * and the register combiners, as HLSL from nv2a_psh.c. XBOX_NV2A_PSH=0
     * falls back to t0 * oD0 (the look before this part). */
    {
        static char hlsl[98304];
        static unsigned failures;
        Nv2aPshState ps;
        Nv2aPshConsts pc;
        uint64_t key;
        int st, nst = (int)(g_pg.comb_control & 0xFF);
        IDirect3DTexture8 *t1 = NULL;                   /* stage 1's, for the recipe */

        if (g_psh_on < 0) {                             /* once, before the prewarm thread */
            psh_env_init();
            shpw_start(psh_recipe_hlsl);
        }
        memset(&ps, 0, sizeof ps);
        memset(&pc, 0, sizeof pc);
        if (nst > 8) nst = 8;
        ps.combiner_control = g_pg.comb_control;
        ps.shader_stage_program = g_pg.shader_stage_program;
        ps.other_stage_input = g_pg.shader_other_stage_input;
        ps.final0 = g_pg.spec_fog_cw0;
        ps.final1 = g_pg.spec_fog_cw1;
        for (st = 0; st < nst; st++) {
            ps.rgb_in[st] = g_pg.comb_color_icw[st];
            ps.rgb_out[st] = g_pg.comb_color_ocw[st];
            ps.alpha_in[st] = g_pg.comb_alpha_icw[st];
            ps.alpha_out[st] = g_pg.comb_alpha_ocw[st];
        }
        snow_relief_init();
        if (g_perf_detail) { double t = perf_now(); perf_add(PZ_PSB, t - pq); pq = t; }
        for (st = 0; st < 4; st++) {
            uint32_t f = g_pg.tex[st].format, color = TEXFMT_COLOR(f), xf, bb;
            IDirect3DTexture8 *t = g_pg.tex[st].enabled ? tex_upload(dev, st) : NULL;
            set_texture(dev, st, t);
            if (st == 1) t1 = t;
            if (!g_pg.tex[st].enabled)
                continue;
            {
                uint32_t au = g_pg.tex[st].address & 0xF, av = (g_pg.tex[st].address >> 8) & 0xF;
                uint32_t mag = (g_pg.tex[st].filter >> 24) & 0xF, min = (g_pg.tex[st].filter >> 16) & 0xFF;
                tss_set(dev, st, D3DTSS_ADDRESSU, au >= 1 && au <= 4 ? au : 3);
                tss_set(dev, st, D3DTSS_ADDRESSV, av >= 1 && av <= 4 ? av : 3);
                /* NV2A min filters (xemu's table): 1 nearest, 2 linear,
                 * 3 nearest/mip nearest, 4 linear/mip nearest, 5 nearest/
                 * mip linear, 6 linear/mip linear. The mip half is
                 * honoured now that the chain is uploaded, with the LOD bias
                 * (TEXTURE_FILTER 12:0, signed 1/256ths), the most-detailed
                 * level clamp (CONTROL0 29:18, 1/256ths) and the texture's
                 * own anisotropy (CONTROL0 5:4 = 1, 2, 4, 8). */
                uint32_t c0 = g_pg.tex[st].control0;
                int32_t bias = (int32_t)(g_pg.tex[st].filter & 0x1FFFu);
                union { float f; DWORD u; } fb;
                if (bias & 0x1000) bias -= 0x2000;
                fb.f = (float)bias / 256.0f;
                /* The PS2 button style (XBOX_BUTTON_ICONS=ps2): its atlas
                 * is sampled nearest neighbour, mip levels included, so that
                 * its pixels show as they are (nv2a_btnicons.h). */
                int pt = btnicons_point(t);
                tss_set(dev, st, D3DTSS_MAGFILTER, (pt || mag == 1) ? 1 : 2);
                tss_set(dev, st, D3DTSS_MINFILTER,
                                 (pt || min == 1 || min == 3 || min == 5) ? 1 : 2);
                tss_set(dev, st, D3DTSS_MIPFILTER,
                                 (min == 3 || min == 4) ? 1 : (min == 5 || min == 6) ? (pt ? 1 : 2) : 0);
                tss_set(dev, st, D3DTSS_MIPMAPLODBIAS, fb.u);
                tss_set(dev, st, D3DTSS_MAXMIPLEVEL, ((c0 >> 18) & 0xFFFu) >> 8);
                tss_set(dev, st, D3DTSS_MAXANISOTROPY, 1u << ((c0 >> 4) & 3u));
            }
            ps.tex_enabled[st] = 1;
            ps.tex_dim[st] = (uint8_t)((f >> 4) & 0xF);
            ps.tex_cube[st] = (uint8_t)((f >> 2) & 1);
            ps.tex_rect[st] = (uint8_t)(!tex_is_swizzled(color) && !tex_dxt_format(color, &xf, &bb));
            ps.alphakill[st] = (uint8_t)((g_pg.tex[st].control0 >> 2) & 1);
            pc.tex_size[st][0] = (float)(1u << TEXFMT_SIZE_U(f));
            pc.tex_size[st][1] = (float)(1u << TEXFMT_SIZE_V(f));
            if (ps.tex_rect[st] && g_pg.tex[st].image_rect) {
                /* Linear images: IMAGE_RECT width 31:16, height 15:0. */
                pc.tex_size[st][0] = (float)(g_pg.tex[st].image_rect >> 16);
                pc.tex_size[st][1] = (float)(g_pg.tex[st].image_rect & 0xFFFF);
            }
            if (st == 1 && lightmap_filter_mode()) {
                /* XBOX_LIGHTMAP_FILTER: offered to a 2D 128 x 128 texture
                 * read bilinear when magnified (the terrain's lightmap
                 * atlas); nv2a_psh.c then keeps it for the terrain program
                 * only. */
                static int logged;
                if (lm_eligible(t)) {                   /* one test for draws and recipes */
                    ps.lm_filter = (uint8_t)lightmap_filter_mode();
                    if (!logged) {
                        logged = 1;
                        fprintf(stderr, "[NV2A-PSH] lightmap filter: first t1 format 0x%08X filter 0x%08X address 0x%08X\n",
                                f, g_pg.tex[1].filter, g_pg.tex[1].address);
                    }
                }
            }
        }
        if (g_perf_detail) { double t = perf_now(); perf_add(PZ_STATEW, t - pq); pq = t; }
        {
            /* XBOX_NV2A_TEXSTATS=1 (diagnostic): every 5 s, how many draws
             * used each texture-shader mode, per stage, with the bound
             * texture's cube flag and dimensionality. */
            static int on = -1;
            static unsigned cnt[4][32][2][4], fmtcnt[64][2];
            static DWORD last;
            if (on < 0) { const char *e = getenv("XBOX_NV2A_TEXSTATS"); on = e && e[0] == '1'; }
            if (on) {
                DWORD now = GetTickCount();
                for (st = 0; st < 4; st++) {
                    uint32_t m = (g_pg.shader_stage_program >> (st * 5)) & 0x1F;
                    if (m && g_pg.tex[st].enabled) {
                        cnt[st][m][(g_pg.tex[st].format >> 2) & 1][((g_pg.tex[st].format >> 4) & 0xF) & 3]++;
                        fmtcnt[TEXFMT_COLOR(g_pg.tex[st].format) & 63][TEXFMT_MIPS(g_pg.tex[st].format) > 1]++;
                    }
                }
                if (now - last > 5000) {
                    int m, c, dm;
                    last = now;
                    fprintf(stderr, "[TEXSTATS] present %u:", d3d8_PresentSeq());
                    for (st = 0; st < 4; st++)
                        for (m = 0; m < 32; m++)
                            for (c = 0; c < 2; c++)
                                for (dm = 0; dm < 4; dm++)
                                    if (cnt[st][m][c][dm])
                                        fprintf(stderr, " s%d:m%02X%s/d%d=%u", st, m, c ? "cube" : "",
                                                dm, cnt[st][m][c][dm]);
                    fprintf(stderr, " | color:");
                    for (m = 0; m < 64; m++)
                        for (c = 0; c < 2; c++)
                            if (fmtcnt[m][c]) fprintf(stderr, " %02X%s=%u", m, c ? "+mips" : "", fmtcnt[m][c]);
                    memset(fmtcnt, 0, sizeof fmtcnt);
                    fprintf(stderr, "\n");
                    memset(cnt, 0, sizeof cnt);
                }
            }
        }
        {
            /* XBOX_NV2A_PSHINV=<file> (diagnostic): inventory of the
             * pixel pipeline per window of XBOX_NV2A_PSHINV_EVERY presents
             * (default 120). One line per distinct (stage program, other
             * stage input, final combiner, combiner count, per-stage
             * enabled/colour format/signed bits/cube) with draws, vertices,
             * the first draw's texture offsets and, for stages in
             * BUMPENVMAP(_LUM), the bump registers. */
            typedef struct {
                uint32_t prog, osi, f0, f1, cc, tf[4], off[4], bump[4][6];
                unsigned draws, verts, used;
            } InvE;
            static int on = -1;
            static FILE *out;
            static unsigned every = 120, win_lo;
            static InvE tab[1024];
            if (on < 0) {
                const char *e = getenv("XBOX_NV2A_PSHINV"), *n = getenv("XBOX_NV2A_PSHINV_EVERY");
                on = 0;
                if (e && e[0] && (out = fopen(e, "w")) != NULL) on = 1;
                if (n && atoi(n) > 0) every = (unsigned)atoi(n);
                win_lo = d3d8_PresentSeq();
            }
            if (on) {
                unsigned seq = d3d8_PresentSeq(), h, k, j;
                uint32_t tf[4];
                if (seq >= win_lo + every) {
                    int any = 0;
                    for (k = 0; k < 1024; k++) {
                        InvE *x = &tab[k];
                        if (!x->used) continue;
                        if (!any) { fprintf(out, "W %u %u\n", win_lo, seq); any = 1; }
                        fprintf(out, "E prog=%08X osi=%08X f0=%08X f1=%08X cc=%08X", x->prog, x->osi, x->f0, x->f1, x->cc);
                        for (j = 0; j < 4; j++)
                            fprintf(out, " s%u=%X:%08X", j, x->tf[j], x->off[j]);
                        fprintf(out, " draws=%u verts=%u", x->draws, x->verts);
                        for (j = 1; j < 4; j++) {
                            uint32_t m = (x->prog >> (j * 5)) & 0x1F;
                            if (m == 6 || m == 7) {
                                float b[6];
                                memcpy(b, x->bump[j], sizeof b);
                                fprintf(out, " bump%u=[%g %g %g %g] s=%g o=%g", j, b[0], b[1], b[2], b[3], b[4], b[5]);
                            }
                        }
                        fprintf(out, "\n");
                    }
                    fflush(out);
                    memset(tab, 0, sizeof tab);
                    win_lo = seq;
                }
                /* tf: bit 31 enabled, 30 cube, 29:28 dim&3, 27:24 signed bits (FILTER 31:28), 5:0 colour format */
                for (j = 0; j < 4; j++) {
                    uint32_t f = g_pg.tex[j].format;
                    tf[j] = g_pg.tex[j].enabled
                        ? (0x80000000u | (((f >> 2) & 1) << 30) | ((((f >> 4) & 0xF) & 3) << 28)
                           | (((g_pg.tex[j].filter >> 28) & 0xF) << 24) | (TEXFMT_COLOR(f) & 0x3F))
                        : 0;
                }
                h = (g_pg.shader_stage_program * 2654435761u) ^ (g_pg.spec_fog_cw0 * 40503u) ^ g_pg.spec_fog_cw1
                    ^ g_pg.shader_other_stage_input ^ (g_pg.comb_control << 7) ^ (tf[0] * 31u) ^ (tf[1] * 131u)
                    ^ (tf[2] * 1031u) ^ (tf[3] * 8191u);
                for (k = 0; k < 1024; k++) {
                    InvE *x = &tab[(h + k) & 1023];
                    if (!x->used) {
                        x->used = 1;
                        x->prog = g_pg.shader_stage_program; x->osi = g_pg.shader_other_stage_input;
                        x->f0 = g_pg.spec_fog_cw0; x->f1 = g_pg.spec_fog_cw1; x->cc = g_pg.comb_control;
                        for (j = 0; j < 4; j++) {
                            x->tf[j] = tf[j];
                            x->off[j] = tf[j] ? g_pg.tex[j].offset : 0;
                            memcpy(x->bump[j], g_pg.tex[j].bump, sizeof x->bump[j]);
                        }
                    }
                    if (x->prog == g_pg.shader_stage_program && x->osi == g_pg.shader_other_stage_input
                        && x->f0 == g_pg.spec_fog_cw0 && x->f1 == g_pg.spec_fog_cw1 && x->cc == g_pg.comb_control
                        && !memcmp(x->tf, tf, sizeof tf)) {
                        x->draws++;
                        x->verts += count;
                        break;
                    }
                }
            }
        }
        ps.alpha_test = (uint8_t)g_pg.alpha_test;
        ps.alpha_func = (uint8_t)(g_pg.alpha_func >= 0x200 && g_pg.alpha_func <= 0x207
                                  ? g_pg.alpha_func - 0x200 : 7);
        psh_settings(&ps);          /* simple, show, relief, snow look (as the recipes) */
        ps.flat = (uint8_t)(g_flat_on != 0);
        ps.alpha_t0z = (uint8_t)(g_alpha_t0z != 0);
        {
            /* XBOX_NV2A_WCLIP=0 (diagnostic) ignores the window clip. */
            static int wclip_on = -1;
            int k;
            if (wclip_on < 0) { const char *e = getenv("XBOX_NV2A_WCLIP"); wclip_on = !(e && e[0] == '0'); }
            if (wclip_on && g_pg.wclip_seen && wclip_in_shader) {
                /* The test compares SV_Position, which is in scene-target
                 * pixels; the regions are in the title's. */
                float sx, sy;
                d3d8_GetGuestScale(&sx, &sy);
                ps.window_clip = (uint8_t)(g_pg.wclip_type ? 2 : 1);
                for (k = 0; k < 8; k++) {
                    pc.clip_region[k][0] = (float)(g_pg.wclip_x[k] & 0xFFF) * sx;
                    pc.clip_region[k][1] = (float)(g_pg.wclip_y[k] & 0xFFF) * sy;
                    pc.clip_region[k][2] = (float)(((g_pg.wclip_x[k] >> 16) & 0xFFF) + 1) * sx;
                    pc.clip_region[k][3] = (float)(((g_pg.wclip_y[k] >> 16) & 0xFFF) + 1) * sy;
                }
            }
        }

        if (u8f_on()) {                 /* the same quotients, from the table */
            #define ARGB4(dst, v) do { (dst)[0] = g_u8f[((v) >> 16) & 0xFF]; \
                (dst)[1] = g_u8f[((v) >> 8) & 0xFF]; (dst)[2] = g_u8f[(v) & 0xFF]; \
                (dst)[3] = g_u8f[((v) >> 24) & 0xFF]; } while (0)
            for (st = 0; st < 8; st++) {
                ARGB4(pc.c0[st], g_pg.comb_factor0[st]);
                ARGB4(pc.c1[st], g_pg.comb_factor1[st]);
            }
            ARGB4(pc.c0[8], g_pg.specular_fog_factor[0]);
            ARGB4(pc.c1[8], g_pg.specular_fog_factor[1]);
            #undef ARGB4
            if (g_flat_on) memcpy(pc.c0[8], g_flat_rgba, sizeof g_flat_rgba);
            pc.fog_color[0] = g_u8f[g_pg.fog_color & 0xFF];           /* ABGR */
            pc.fog_color[1] = g_u8f[(g_pg.fog_color >> 8) & 0xFF];
            pc.fog_color[2] = g_u8f[(g_pg.fog_color >> 16) & 0xFF];
            pc.fog_color[3] = g_u8f[(g_pg.fog_color >> 24) & 0xFF];
        } else {
        #define ARGB4(dst, v) do { (dst)[0] = (((v) >> 16) & 0xFF) / 255.0f; \
            (dst)[1] = (((v) >> 8) & 0xFF) / 255.0f; (dst)[2] = ((v) & 0xFF) / 255.0f; \
            (dst)[3] = (((v) >> 24) & 0xFF) / 255.0f; } while (0)
        for (st = 0; st < 8; st++) {
            ARGB4(pc.c0[st], g_pg.comb_factor0[st]);
            ARGB4(pc.c1[st], g_pg.comb_factor1[st]);
        }
        ARGB4(pc.c0[8], g_pg.specular_fog_factor[0]);
        ARGB4(pc.c1[8], g_pg.specular_fog_factor[1]);
        #undef ARGB4
        if (g_flat_on) memcpy(pc.c0[8], g_flat_rgba, sizeof g_flat_rgba);
        pc.fog_color[0] = (g_pg.fog_color & 0xFF) / 255.0f;          /* ABGR */
        pc.fog_color[1] = ((g_pg.fog_color >> 8) & 0xFF) / 255.0f;
        pc.fog_color[2] = ((g_pg.fog_color >> 16) & 0xFF) / 255.0f;
        pc.fog_color[3] = ((g_pg.fog_color >> 24) & 0xFF) / 255.0f;
        }
        pc.alpha_ref[0] = (float)(g_pg.alpha_ref & 0xFF);

        double ptk = g_perf_on ? perf_now() : 0.0;
        if (g_perf_detail) perf_add(PZ_PSB, ptk - pq);
        if (d3d8_pump_cache_on()) {
            /* Same state byte for byte as the previous draw =
             * same key (the key is a hash of these bytes). XBOX_FIX_PUMP_MEMO2:
             * as one of the last two (a terrain patch and its seam blend,
             * alpha_t0z, take turns); the older one is replaced. */
            static Nv2aPshState last[2];
            static uint64_t last_key[2];
            static int have[2], mru;
            int two = d3d8_pump_memo2_on(), w = two ? mru : 0;
            if (have[w] && !memcmp(&ps, &last[w], sizeof ps))
                key = last_key[w];
            else if (two && have[w ^ 1] && !memcmp(&ps, &last[w ^ 1], sizeof ps)) {
                key = last_key[w ^ 1];
                mru = w ^ 1;
                g_psh_memo2_hits++;
            } else {
                w = two ? mru ^ 1 : 0;
                key = nv2a_psh_key(&ps);
                last[w] = ps; last_key[w] = key; have[w] = 1;
                mru = w;
            }
        } else
            key = nv2a_psh_key(&ps);
        if (g_perf_on) perf_add(PZ_PSH, perf_now() - ptk);
        int ps_state = d3d8_nv2a_has_ps(key);
        if (ps_state < 0)               /* failed on its one try; */
            return;                     /* its draws are skipped, as then */
        if (!ps_state) {
            int len = nv2a_psh_generate(&ps, hlsl, (int)sizeof hlsl);
            {
                /* XBOX_NV2A_PSH_DUMP=<dir> (diagnostic): write each new pixel
                 * shader's HLSL as <dir>/psh_<key>.hlsl. */
                const char *dir = getenv("XBOX_NV2A_PSH_DUMP");
                if (dir && len > 0) {
                    char path[600];
                    FILE *f;
                    snprintf(path, sizeof path, "%s/psh_%016llX.hlsl", dir, (unsigned long long)key);
                    f = fopen(path, "wb");
                    if (f) { fwrite(hlsl, 1, (size_t)len, f); fclose(f); }
                }
            }
            if (!d3d8_nv2a_add_ps(key, hlsl, len)) {            /* len <= 0 included */
                if (failures++ < 8)
                    fprintf(stderr, "[NV2A-PSH] no shader for combiners %08X stages %d prog %08X "
                            "(generate %d); draw skipped\n", g_pg.comb_control, nst,
                            g_pg.shader_stage_program, len);
                return;
            }
            psh_note(&ps, t1);
        }

        dev->lpVtbl->BeginScene(dev);
        {
            /* Bounded batches; a whole course section can be one strip. */
            uint32_t per = (prim == D3DPT_TRIANGLELIST) ? 3u : 1u;
            /* Rasteriser flags for d3d8_nv2a_draw: depth clip from
             * SET_ZMIN_MAX_CONTROL; face culling from SET_CULL_FACE_ENABLE /
             * _FACE / SET_FRONT_FACE, done by the rasteriser after near-plane
             * clipping. xemu hands NV2A screen coordinates to GL as window
             * coordinates, so NV2A's CCW front face is a triangle that is
             * clockwise on the render target: D3D11's FrontCounterClockwise
             * FALSE. Point sprites are never culled. XBOX_NV2A_CULL=0
             * (diagnostic) turns culling off. */
            static int cull_on = -1;
            int raster = ((g_pg.zmin_max_control >> 4) & 0xF) == 0 ? 1 : 0;
            if (cull_on < 0) { const char *e = getenv("XBOX_NV2A_CULL"); cull_on = !(e && e[0] == '0'); }
            if (cull_on && g_pg.cull_enable && !points && !wide && prim == D3DPT_TRIANGLELIST) {
                if (g_pg.cull_face == 0x408) {                    /* FRONT_AND_BACK */
                    dev->lpVtbl->EndScene(dev);
                    return;
                }
                raster |= (g_pg.cull_face == 0x404 ? 1 : 2) << 1;
                {
                    /* NV2A's screen space is y-down like the D3D11
                     * render target, so a CW front face is CW there too:
                     * FrontCounterClockwise only for CCW (0x901). The old
                     * mapping (CCW for 0x900) culled the wrong side; the title
                     * enables culling almost only for the FogVolume spheres
                     * (front 0x900, cull FRONT), whose far side carries the
                     * alpha, so the menu fog curtains and the course mist
                     * vanished. XBOX_FIX_CULLWIND=0 restores the old mapping. */
                    static int fix = -1;
                    if (fix < 0) { const char *e = getenv("XBOX_FIX_CULLWIND"); fix = !(e && e[0] == '0'); }
                    if (fix ? g_pg.front_face == 0x901 : g_pg.front_face == 0x900) raster |= 8;
                }
            }
            if (g_perf_detail) pq = perf_now();
            {
                /* Race HUD element in its own proportions. */
                float kx, ax, ky, ay;
                if (hud_element(&kx, &ax, &ky, &ay) &&
                    !(fix_hud3d() && draw_is_perspective(indices, start, count))) {
                    if (gpu) { gd.hud_kx = kx; gd.hud_ax = ax; gd.hud_ky = ky; gd.hud_ay = ay; }
                    else if (kx < 0.0f && prim == D3DPT_TRIANGLELIST && !points && !wide)
                        g_panel.moved += (unsigned long long)panel_snap_list(tb, n, -kx, ax, ky, ay);
                    else for (i = 0; i < n; i++)
                        hud_vertex(&tb[i].x, &tb[i].y, kx, ax, ky, ay);
                }
            }
            if (gpu && !points) cullstat_draw(indices, start, count, gd.screen_w, gd.screen_h);
            if (gpu && g_plag.bad && !points) plag_draw(indices, start, count, gd.screen_w, gd.screen_h);
            g_d3d8_light_mark = light_draw();       /* fork: the lights (d3d8_lights.h) */
            g_d3d8_temporal_mark = temporal_draw(indices, start, count);   /* fork: temporal */
            if (g_perf_detail) { double t = perf_now(); perf_add(PZ_HOOK, t - pq); pq = t; }
            if (gpu) {
                gd.ps_key = key;
                gd.ps_consts = &pc;
                gd.ps_consts_size = sizeof pc;
                gd.raster = raster;
                ztie_init();
                zdecal_init();
                gd.ztie_nsub = 0;
                LARGE_INTEGER zq0 = {{0}}, zq1;
                static LARGE_INTEGER zqf;
                static unsigned long long zq_sum, zq_tie, zq_draws, zq_elig, zq_tdraws, zq_ddraws, zc0[4], zp0, zk0, zq_tkey, zq_tk, zi0, zs0, zq_mk, zq_ord, zcam0, zx[3];
                static unsigned zq_frame0;
                static int zcost = -1;
                if (zcost < 0) { const char *e = getenv("XBOX_ZDECAL_COST"); zcost = e && e[0] == '1'; g_d3d8_zcost = zcost; }
                if (zcost) {
                    /* XBOX_ZDECAL_COST=1 (diagnostics): the time the ZTIE and ZDECAL blocks take, per image, every 2400 images,
                     * and the time of the final DrawIndexed calls (d3d8_nv2a.c), split draws apart. */
                    if (!zqf.QuadPart) { QueryPerformanceFrequency(&zqf); zq_frame0 = g_pg.frame_no; }
                    if (g_pg.frame_no - zq_frame0 >= 2400u) {
                        unsigned nf = g_pg.frame_no - zq_frame0;
                        double us = 1e6 / (double)zqf.QuadPart / nf;
                        unsigned long long dz[4];
                        int k;
                        for (k = 0; k < 4; k++) { dz[k] = g_d3d8_zc[k] - zc0[k]; zc0[k] = g_d3d8_zc[k]; }
                        fprintf(stderr, "[ZDECAL] cost: %.1f us per image (%.0f draws, %.0f looked at per image); %u pairs looked at, %u marked; decal triangles winning %.1f, kept %.1f per image\n",
                                us * (double)zq_sum, (double)zq_draws / nf, (double)zq_elig / nf,
                                g_zd_seen, g_zd_marked, (double)g_zd_won / nf, (double)g_zd_kept / nf);
                        fprintf(stderr, "[ZCOST] per image: ZTIE block %.1f us (keys %.1f us for %.1f, new keys %.1f, looked at %.2f), ZDECAL block %.1f us (pair lookups %.1f us, orders %.1f us, %.1f cameras); mesh keys %.1f, pair lookups %.1f; draws with ties %.1f, with decals %.1f; "
                                        "slots looked at: ZTIE %.1f, pairs %.1f; new pairs %.1f; DrawIndexed: %.1f whole draws %.1f us (%.3f us each), %.1f split draws %.1f us (%.3f us each)\n",
                                us * (double)zq_tie, us * (double)zq_tkey, (double)zq_tk / nf, (double)(g_ztie_inserts - zi0) / nf, (double)(g_ztie_seen - zs0) / nf, us * (double)zq_sum, us * (double)zq_mk, us * (double)zq_ord, (double)(g_zd_cams - zcam0) / nf, (double)(g_zd_nkeys - zk0) / nf, (double)(g_zd_probes - zp0) / nf, (double)zq_tdraws / nf, (double)zq_ddraws / nf, (double)(g_ztie_slots_seen - zx[0]) / nf, (double)(g_zd_slots_seen - zx[1]) / nf, (double)(g_zd_inserts - zx[2]) / nf,
                                (double)dz[1] / nf, us * (double)dz[0], dz[1] ? us * nf * (double)dz[0] / (double)dz[1] : 0.0,
                                (double)dz[3] / nf, us * (double)dz[2], dz[3] ? us * nf * (double)dz[2] / (double)dz[3] : 0.0);
                        g_zd_won = g_zd_kept = 0; zp0 = g_zd_probes; zk0 = g_zd_nkeys; zi0 = g_ztie_inserts; zs0 = g_ztie_seen; zcam0 = g_zd_cams; zx[0] = g_ztie_slots_seen; zx[1] = g_zd_slots_seen; zx[2] = g_zd_inserts;
                        zq_sum = zq_tie = zq_tkey = zq_tk = zq_mk = zq_ord = zq_draws = zq_elig = zq_tdraws = zq_ddraws = 0; zq_frame0 = g_pg.frame_no;
                    }
                    QueryPerformanceCounter(&zq0);
                }
                uint64_t kshare = 0;        /* the draw's mesh key, computed once (ZTIE and ZDECAL) */
                static int ztie_sel = -1;   /* cut-out meshes only (alpha test: the stand trusses); XBOX_ZTIE_SEL=0 (diagnostics): all meshes */
                if (ztie_sel < 0) { const char *e = getenv("XBOX_ZTIE_SEL"); ztie_sel = e && *e ? atoi(e) : 1; }
                static int ztie_mintri = -1;   /* not a single card (two triangles side by side: no overlap); XBOX_ZTIE_MINTRI=2 (diagnostics): cards too */
                if (ztie_mintri < 0) { const char *e = getenv("XBOX_ZTIE_MINTRI"); ztie_mintri = e && *e ? atoi(e) : 3; }
                if (g_ztie && !points && prim == D3DPT_TRIANGLELIST && g_pg.depth_test && g_pg.depth_mask &&
                    !g_pg.stencil_test && (!ztie_sel || g_pg.alpha_test) && gd.nindices >= 3u * (uint32_t)ztie_mintri) {
                    const uint32_t *zo = NULL;
                    kshare = zd_key(&gd);
                    if (zcost) { QueryPerformanceCounter(&zq1); zq_tkey += (unsigned long long)(zq1.QuadPart - zq0.QuadPart); zq_tk++; }
                    gd.ztie_nsub = ztie_marked(&gd, &zo, kshare);
                    if (gd.ztie_nsub) gd.indices = zo;       /* the overlapping triangles first */
                }
                if (gd.ztie_nsub) {
                    gd.raster |= 0x40;                  /* stable ties (d3d8_nv2a.c) */
                    g_ztie_draws++;
                    if (zcost) zq_tdraws++;
                    if (g_ztie_draws % 20000u == 1u && (g_ztie_draws == 1u || xbox_log_stats()))
                        fprintf(stderr, "[ZTIE] %u draws with stable ties; %u meshes looked at, %u marked, %u slots reused\n",
                                g_ztie_draws, g_ztie_seen, g_ztie_marked, g_ztie_evicted);
                }
                if (zcost) { QueryPerformanceCounter(&zq1); zq_tie += (unsigned long long)(zq1.QuadPart - zq0.QuadPart); }
                {   /* stable decals over the previous draw (XBOX_ZDECAL) */
                    int el = !points && prim == D3DPT_TRIANGLELIST && g_pg.depth_test && g_pg.depth_mask &&
                             !g_pg.stencil_test && !g_pg.prog_writes_c &&
                             (g_pg.depth_func == 0x201 || g_pg.depth_func == 0x203);
                    uint64_t kb = 0;
                    if (g_zdecal && zcost) {
                        QueryPerformanceCounter(&zq0);
                        zq_draws++; zq_elig += el;
                    }
                    gd.zdecal_nsub = 0;
                    {
                        int remembered = 0;
                        if (g_zdecal && el) {
                            /* The key only for a draw that can pair with the previous one (else
                             * worked out later, if the next draw pairs with this one). */
                            int pair = !gd.ztie_nsub && g_pg.depth_func == 0x201 && zd_pairable(&gd);   /* LESS: a LESS_EQUAL decal already wins its ties */
                            kb = kshare;
                            if (pair && !kb) kb = zd_key(&gd);
                            if (pair && kb) {
                                ZdEntry *ze;
                                if (zcost) QueryPerformanceCounter(&zq1);
                                ze = zd_marked(&gd, kb);
                                if (zcost) { LARGE_INTEGER q; QueryPerformanceCounter(&q); zq_mk += (unsigned long long)(q.QuadPart - zq1.QuadPart); }
                                if (ze) {
                                    const uint32_t *zo = NULL;
                                    uint32_t nw;
                                    zd_remember(&gd, kb, el);   /* the title's triangles, any order */
                                    remembered = 1;
                                    if (zcost) QueryPerformanceCounter(&zq1);
                                    nw = zd_order(&gd, ze, &zo);
                                    if (zcost) { LARGE_INTEGER q; QueryPerformanceCounter(&q); zq_ord += (unsigned long long)(q.QuadPart - zq1.QuadPart); }
                                    if (nw && zo) {
                                        gd.indices = zo;        /* the triangles winning their ties first */
                                        gd.zdecal_nsub = nw;
                                        gd.raster |= 0x80;
                                        if (zcost) zq_ddraws++;
                                        if (++g_zd_draws % 20000u == 1u && (g_zd_draws == 1u || xbox_log_stats()))
                                            fprintf(stderr, "[ZDECAL] %u draws with stable decals; %u pairs looked at, %u marked\n",
                                                    g_zd_draws, g_zd_seen, g_zd_marked);
                                    }
                                }
                            }
                        }
                        if (!remembered) zd_remember(&gd, kb, g_zdecal && el);
                    }
                    if (g_zdecal && zcost) { QueryPerformanceCounter(&zq1); zq_sum += (unsigned long long)(zq1.QuadPart - zq0.QuadPart); }
                }
                if (points && d3d8_points_check_on()) {
                    /* XBOX_POINTS_CHECK: the CPU squares, as reference. */
                    for (i = 0; i < count; i++)
                        okb[i] = (uint8_t)vsh_vertex(indices ? indices[i] : start + i, &vb[i], &psb[i]);
                    d3d8_nv2a_points_expect(tb, points_squares(vb, okb, psb, count, tb), sizeof(ProgVertex));
                }
                softcut_init();
                {
                int sc = g_softcut && !points && prim == D3DPT_TRIANGLELIST && softcut_class();
                if (g_perf_detail) { double t = perf_now(); perf_add(PZ_ZT, t - pq); pq = t; }
                if (g_perf_detail)  /* a draw that a merge with its neighbour could take as is */
                    g_mg_cur_plain =!sc && !gd.ztie_nsub && !gd.zdecal_nsub && !g_d3d8_light_mark &&
                                     !g_d3d8_temporal_mark && !points && prim == D3DPT_TRIANGLELIST && !g_subst_host;
                if (sc) {
                    /* Soft-edged cut-out, two passes (see softcut_class) */
                    float ref0 = pc.alpha_ref[0];
                    int lm = g_d3d8_light_mark, tm = g_d3d8_temporal_mark;
                    g_sc_draws++;
                    {   /* census: each texture once (at most 256) */
                        static uint32_t seen[256];
                        uint32_t k, t0 = g_pg.tex[0].offset;
                        for (k = 0; k < g_sc_logged && seen[k] != t0; k++) {}
                        if (k == g_sc_logged && g_sc_logged < 256u) seen[g_sc_logged++] = t0;
                        else k = 0xFFFFFFFFu;
                        if (k != 0xFFFFFFFFu)
                        fprintf(stderr, "[SOFTCUT] draw: t0 %08X colour %02X, ref %u, %u indices, program %016llX\n",
                                g_pg.tex[0].offset, (unsigned)TEXFMT_COLOR(g_pg.tex[0].format), (unsigned)(g_pg.alpha_ref & 0xFF),
                                gd.nindices, (unsigned long long)gd.prog_hash);
                    }
                    if (g_pg.frame_no - (unsigned)g_sc_frames0 >= 2400u && xbox_log_stats()) {
                        fprintf(stderr, "[SOFTCUT] %.1f soft-edged draws per image\n",
                                (double)g_sc_draws / (double)(g_pg.frame_no - (unsigned)g_sc_frames0));
                        g_sc_draws = 0; g_sc_frames0 = g_pg.frame_no;
                    }
                    pc.alpha_ref[0] = 127.0f;               /* alpha >= 128 (GREATER) / >= 127 (GEQUAL): as the title, depth written */
                    if (d3d8_nv2a_draw_program_gpu(&gd)) {
                        pc.alpha_ref[0] = ref0;              /* the softer edges, blended, depth not written */
                        g_d3d8_light_mark = 0; g_d3d8_temporal_mark = 0;
                        dev->lpVtbl->SetRenderState(dev, D3DRS_ZWRITEENABLE, FALSE);
                        d3d8_nv2a_draw_program_gpu(&gd);
                        dev->lpVtbl->SetRenderState(dev, D3DRS_ZWRITEENABLE, TRUE);
                        g_d3d8_light_mark = lm; g_d3d8_temporal_mark = tm;
                        g_vs.prog_tris += n / 3;
                    }
                    pc.alpha_ref[0] = ref0;
                } else
                if (d3d8_nv2a_draw_program_gpu(&gd) && prim == D3DPT_TRIANGLELIST)
                    g_vs.prog_tris += n / 3;
                }
            } else {
            uint32_t chunk = 18000u - (18000u % per), off;
            for (off = 0; off < n; off += chunk) {
                uint32_t m = (n - off < chunk) ? n - off : chunk;
                uint32_t pcount = 0;
                switch (prim) {
                case D3DPT_TRIANGLELIST: pcount = m / 3; g_vs.prog_tris += pcount; break;
                case D3DPT_LINELIST:     pcount = m / 2; break;
                case D3DPT_LINESTRIP:    pcount = m >= 2 ? m - 1 : 0; break;
                default:                 pcount = m; break;
                }
                if (pcount)
                    d3d8_nv2a_draw((D3DPRIMITIVETYPE)prim, pcount, tb + off, sizeof(ProgVertex),
                                   key, &pc, sizeof pc,
                                   raster);
            }
            }
        }
    }
    g_d3d8_light_mark = 0;
    g_d3d8_temporal_mark = 0;
    peek_after("program draw");
    if (g_perf_on) {
        perf_add(gpu ? PZ_PROGGPU : PZ_PROGCPU, perf_now() - pt0);
        if (!gpu) { perf_count(PC_CPUVTX, count); perf_count(PC_CPUDRAW, 1); }
        if (g_perf_detail) {    /* consecutive program draws with no state method between them */
            int plain = gpu && g_mg_cur_plain;
            if (gpu && g_mg_prev_gpu && !g_mg_brk) {
                perf_count(PC_MERGE, 1);
                if (plain && g_mg_prev_plain) perf_count(PC_MERGEP, 1);
            }
            g_mg_prev_gpu = gpu;
            g_mg_prev_plain = plain;
            g_mg_brk = 0;
        }
    }
    g_pg.stats.draw_calls++;
    g_pg.stats.vertices_submitted += count;
    g_pg.draws_since_present++;

    if ((g_vs.prog_draws % 5000) == 1 && (g_vs.prog_draws == 1 || xbox_log_stats())) {
        fprintf(stderr, "[VSH] %u program draws, %u verts, %u tris, %u tris behind the eye, "
                "%u programs decoded, %u fixed-mode indexed draws; last v0=(%.1f, %.1f, %.4f, rhw %.4g)\n",
                g_vs.prog_draws, g_vs.prog_verts, g_vs.prog_tris, g_vs.culled_w,
                g_vs.decoded, g_vs.raw_indexed, vb[0].x, vb[0].y, vb[0].z, vb[0].rhw);
        fprintf(stderr, "[VSH]   window: z<0 %u, z>1 %u, xy off-screen %u, w<=0 %u; clip %g..%g, "
                "vpscl %g %g %g %g, vpoff %g %g %g %g\n",
                g_vs.z_neg, g_vs.z_over, g_vs.xy_off, g_vs.w_neg, g_pg.clip_min, g_pg.clip_max,
                g_pg.vconst[0x3A][0], g_pg.vconst[0x3A][1], g_pg.vconst[0x3A][2], g_pg.vconst[0x3A][3],
                g_pg.vconst[0x3B][0], g_pg.vconst[0x3B][1], g_pg.vconst[0x3B][2], g_pg.vconst[0x3B][3]);
        fprintf(stderr, "[VSH]   gpu %u, cpu: off %u points %u cwrite %u mode %u format %u (repacked %u) range %u shader %u\n",
                g_gpu_ok, g_gpu_fb[0], g_gpu_fb[1], g_gpu_fb[2], g_gpu_fb[3], g_gpu_fb[4],
                g_gpu_fb[5], g_gpu_fb[6], g_gpu_fb[7]);
        g_vs.z_neg = g_vs.z_over = g_vs.xy_off = g_vs.w_neg = 0;
        fflush(stderr);
    }
}

/* The same for the title's pre-transformed vertices (screen pixels). */
static void hud_scale_out(OutputVertex *out, uint32_t n)
{
    float kx, ax, ky, ay;
    uint32_t i;
    if (!hud_element(&kx, &ax, &ky, &ay)) return;
    for (i = 0; i < n; i++)
        hud_vertex(&out[i].x, &out[i].y, kx, ax, ky, ay);
}

/* Gather `count` vertices starting at `start` from the bound streams and hand
 * them to the same DrawPrimitiveUP path the inline route uses. */
static void draw_arrays(uint32_t start, uint32_t count)
{
    IDirect3DDevice8 *dev;
    OutputVertex *out;
    uint32_t i, prim_count = 0;
    int prim = g_pg.d3d_prim_type;

    if (count == 0 || g_pg.vattr[NV2A_ATTR_POSITION].format == 0) {
        static int told = 0;
        if (!told) {
            told = 1;
            fprintf(stderr, "[PGRAPH-D3D11] DRAW_ARRAYS skipped: position attribute has "
                    "no format (offset=0x%08X). The title binds stream addresses but "
                    "never writes SET_VERTEX_DATA_ARRAY_FORMAT.\n",
                    g_pg.vattr[NV2A_ATTR_POSITION].offset);
            fflush(stderr);
        }
        return;
    }
    if (count > MAX_INLINE_VERTS)
        count = MAX_INLINE_VERTS;

    switch (prim) {
    case D3DPT_TRIANGLELIST:  prim_count = count / 3; break;
    case D3DPT_TRIANGLESTRIP: prim_count = (count >= 3) ? count - 2 : 0; break;
    case D3DPT_TRIANGLEFAN:   prim_count = (count >= 3) ? count - 2 : 0; break;
    case D3DPT_LINELIST:      prim_count = count / 2; break;
    case D3DPT_LINESTRIP:     prim_count = (count >= 2) ? count - 1 : 0; break;
    case D3DPT_POINTLIST:     prim_count = count; break;
    default:                  prim_count = 0; break;
    }
    if (prim_count == 0)
        return;
    {
        static int primlog = -1;        /* XBOX_NV2A_PRIMLOG: fixed-mode points / lines */
        if (primlog < 0) { const char *e = getenv("XBOX_NV2A_PRIMLOG"); primlog = e && e[0] == '1'; }
        if (primlog && prim == D3DPT_POINTLIST) g_primlog_ff[0]++;
        if (primlog && (prim == D3DPT_LINELIST || prim == D3DPT_LINESTRIP)) g_primlog_ff[1]++;
    }

    dev = xbox_GetD3DDevice();
    if (!dev)
        return;

    out = (OutputVertex *)_alloca(count * sizeof(OutputVertex));
    {
    int tc = va_slot_texcoord0();
    for (i = 0; i < count; i++) {
        uint32_t v = start + i;
        out[i].x     = va_read(NV2A_ATTR_POSITION,  v, 0, 0.0f);
        out[i].y     = va_read(NV2A_ATTR_POSITION,  v, 1, 0.0f);
        out[i].z     = va_read(NV2A_ATTR_POSITION,  v, 2, 0.0f);
        out[i].rhw   = va_read(NV2A_ATTR_POSITION,  v, 3, 1.0f);
        out[i].color = va_read_color(v);
        out[i].u     = va_read(tc, v, 0, 0.0f);
        out[i].v     = va_read(tc, v, 1, 0.0f);
        if (out[i].rhw == 0.0f)
            out[i].rhw = 1.0f;
    }
    }

    apply_draw_state(dev);
    /* XBOX_D3D_VTXLOG=1 dumps the geometry actually handed to the rasteriser.
     * The title settles into exactly one 4-vertex draw per frame, and the
     * screen changes from white to black while that draw keeps being issued --
     * so the change is in the quad's own data, which a draw count cannot show. */
    {
        static int vlog = -1;
        if (vlog < 0) {
            const char *e = getenv("XBOX_D3D_VTXLOG");
            vlog = (e && e[0] == '1') ? 1 : 0;
        }
        if (vlog && count <= 8) {
            IDirect3DBaseTexture8 *dbg_tex = NULL;
            uint32_t vi;
            dev->lpVtbl->GetTexture(dev, 0, &dbg_tex);
            fprintf(stderr, "[draw %5u] prim=%d nv=%u tex=%p\n",
                    g_pg.stats.draw_calls, prim, count,
                    (void *)dbg_tex);
            fprintf(stderr, "    tex0 en=%d off=%08X fmt=%08X d3d=%p"
                    " (%ux%u)\n",
                    g_pg.tex[0].enabled, g_pg.tex[0].offset, g_pg.tex[0].format,
                    (void *)g_pg.tex[0].d3d,
                    1u << TEXFMT_SIZE_U(g_pg.tex[0].format),
                    1u << TEXFMT_SIZE_V(g_pg.tex[0].format));
            for (vi = 0; vi < 16; vi++)
                if (g_pg.vattr[vi].format)
                    fprintf(stderr, "    attr%-2u fmt=%08X off=%08X"
                            " (type=%u size=%u stride=%u)\n", vi,
                            g_pg.vattr[vi].format, g_pg.vattr[vi].offset,
                            g_pg.vattr[vi].format & 0xF,
                            (g_pg.vattr[vi].format >> 4) & 0xF,
                            (g_pg.vattr[vi].format >> 8) & 0xFFFFFF);
            /* The whole 64-byte vertex, not just the 16 bytes the position
             * array claims.  Every attribute reports stride=64 while only
             * position reports a non-zero size, so if colour and texcoords
             * really are in the buffer they are sitting in the other 48
             * bytes and only the format writes were lost. */
            {
                uint32_t st = (g_pg.vattr[0].format >> 8) & 0xFFFFFFu;
                uint32_t vj, k;
                for (vj = 0; vj < count && vj < 4; vj++) {
                    const uint8_t *raw = va_ptr(g_pg.vattr[0].offset + (start + vj) * st, st);
                    if (!raw) break;
                    fprintf(stderr, "    raw%u:", vj);
                    for (k = 0; k < st && k < 64; k++)
                        fprintf(stderr, "%s%02X", (k % 4) ? "" : " ", raw[k]);
                    fprintf(stderr, "\n");
                }
            }
            for (vi = 0; vi < count; vi++)
                fprintf(stderr, "    v%u xyzw=%.1f,%.1f,%.3f,%.3f c=%08X uv=%.3f,%.3f\n",
                        vi, out[vi].x, out[vi].y, out[vi].z, out[vi].rhw,
                        out[vi].color, out[vi].u, out[vi].v);
            fflush(stderr);
        }
    }

    /* XBOX_SKIP_BLACK_QUAD: diagnostic only. The frontend ends each frame with
     * an opaque black full-screen quad over SRC_ALPHA/INV_SRC_ALPHA blending,
     * which hides everything drawn before it. Dropping it answers whether the
     * menu underneath is actually being rasterised. Not a fix -- the fade is
     * supposed to ramp, and this just proves what is behind it. */
    {
        static int skip_black = -1;
        if (skip_black < 0) skip_black = getenv("XBOX_SKIP_BLACK_QUAD") ? 1 : 0;
        if (skip_black && count == 4 && out[0].color == 0xFF000000u
            && out[0].x == 0.0f && out[0].y == 0.0f
            && out[3].x >= 639.0f && out[3].y >= 479.0f) {
            g_pg.stats.draw_calls++;
            return;
        }
    }

    hud_scale_out(out, count);
    dev->lpVtbl->BeginScene(dev);
    temporal_ffp_note("arrays", count);         /* fork: temporal diagnostic */
    g_d3d8_light_mark = light_draw();           /* fork: the lights (d3d8_lights.h) */
    dev->lpVtbl->DrawPrimitiveUP(dev, (D3DPRIMITIVETYPE)prim, prim_count,
                                 out, sizeof(OutputVertex));
    g_d3d8_light_mark = 0;

    g_pg.stats.draw_calls++;
    g_pg.stats.vertices_submitted += count;
    g_pg.draws_since_present++;

    /* Draws-per-second, so "the menu is drawn every frame" can be checked
     * against the clock rather than against a total. */
    {
        static clock_t t0 = 0, last = 0;
        static unsigned mark = 0;
        static int on = -1;
        clock_t now;
        if (on < 0) on = getenv("XBOX_DRAWRATE_LOG") ? 1 : 0;
        now = on ? clock() : 0;
        if (on && !t0) { t0 = now; last = now; }
        if (on && now - last >= CLOCKS_PER_SEC) {
            fprintf(stderr, "[DRAWRATE] t=%.1fs draws=%u (+%u this second)\n",
                    (double)(now - t0) / (double)CLOCKS_PER_SEC,
                    g_pg.stats.draw_calls, g_pg.stats.draw_calls - mark);
            fflush(stderr);
            mark = g_pg.stats.draw_calls;
            last = now;
        }
    }

    /* Pre-transformed vertices are clipped on z outside [0,1] whatever the
     * depth test says, so a bad z silently removes the draw. Count them. */
    {
        static unsigned bad_z = 0, tot_z = 0;
        static int on = -1;
        unsigned vi2;
        int bad = 0;
        if (on < 0) on = getenv("XBOX_ZCLIP_LOG") ? 1 : 0;
        for (vi2 = 0; on && vi2 < count; vi2++)
            if (!(out[vi2].z >= 0.0f && out[vi2].z <= 1.0f)) bad = 1;
        if (on) tot_z++;
        if (bad) bad_z++;
        if (on && (tot_z % 2000) == 0)
            fprintf(stderr, "[ZCLIP] %u of %u draws have z outside [0,1]\n",
                    bad_z, tot_z), fflush(stderr);
    }

    if (g_pg.stats.draw_calls <= 8 || (g_pg.stats.draw_calls % 2000) == 0) {
        fprintf(stderr,
                "[PGRAPH-D3D11] DrawArrays #%u: start=%u count=%u prim=%d prims=%u "
                "posfmt=0x%08X posoff=0x%08X v0=(%.2f, %.2f, %.2f, %.2f) c0=0x%08X\n",
                g_pg.stats.draw_calls, start, count, prim, prim_count,
                g_pg.vattr[NV2A_ATTR_POSITION].format,
                g_pg.vattr[NV2A_ATTR_POSITION].offset,
                out[0].x, out[0].y, out[0].z, out[0].rhw, out[0].color);
        fflush(stderr);
        {
            /* Dump the stream bytes as they are at this instant. The decode is
             * confirmed correct against the raw command stream, so whatever is
             * wrong is in the memory the offset points at, not in the parse. */
            uint32_t st = (g_pg.vattr[NV2A_ATTR_POSITION].format >> 8) & 0xFFFFFFu;
            uint32_t vi;
            /* All four vertices, not just the first: the decode is confirmed
             * correct against the raw command stream, so if the quad is
             * degenerate the numbers themselves have to show it. */
            for (vi = 0; vi < count && vi < 4; vi++) {
                const uint8_t *raw = va_ptr(g_pg.vattr[NV2A_ATTR_POSITION].offset
                                            + vi * st, 16);
                float f[4];
                if (!raw) break;
                memcpy(f, raw, sizeof f);
                fprintf(stderr, "[PGRAPH-D3D11]   v%u = (%.3f, %.3f, %.3f, %.3f)\n",
                        vi, f[0], f[1], f[2], f[3]);
            }
            fflush(stderr);
        }
    }
}

/* XBOX_SUBST_TIME=1 with XBOX_PERF=1 (measurement only, nothing else changes):
 * every 2 s, the pump's time per second in the substitution filter (every
 * program draw goes through it while the filter is set), in the substituted
 * main passes and in their overlays, with their counts; and the lookups that
 * the older entry of the shader / input layout / pixel shader key memos
 * answered (XBOX_FIX_PUMP_MEMO2: each spared a lookup). Each timed point is
 * one QueryPerformanceCounter: its own cost is in the totals; the report's
 * own reading and its print every 2 s are not (taken before the spans). */
static int g_st_on = -1;
static double g_st_t0, g_st_filter, g_st_main, g_st_ovl;
static unsigned long long g_st_ncall, g_st_nsub, g_st_novl, g_st_m2[3];
extern void d3d8_nv2a_memo2_hits(unsigned long long *vsh, unsigned long long *il);
static void subst_time_report(void)
{
    double t = perf_now();
    unsigned long long m2[3];
    if (g_st_t0 && t - g_st_t0 < 2000.0) return;
    d3d8_nv2a_memo2_hits(&m2[0], &m2[1]);
    m2[2] = g_psh_memo2_hits;
    if (!g_st_t0) { g_st_t0 = t; memcpy(g_st_m2, m2, sizeof m2); return; }
    fprintf(stderr, "[SUBST-TIME] over %.0f ms: filter %llu calls, %.3f ms/s; main passes %llu, %.3f ms/s; overlays %llu, %.3f ms/s"
            " | older memo entry: vs %llu layout %llu ps key %llu\n",
            t - g_st_t0, g_st_ncall, g_st_filter * 1000.0 / (t - g_st_t0), g_st_nsub, g_st_main * 1000.0 / (t - g_st_t0),
            g_st_novl, g_st_ovl * 1000.0 / (t - g_st_t0), m2[0] - g_st_m2[0], m2[1] - g_st_m2[1], m2[2] - g_st_m2[2]);
    fflush(stderr);
    g_st_t0 = t; g_st_filter = g_st_main = g_st_ovl = 0.0; g_st_ncall = g_st_nsub = g_st_novl = 0;
    memcpy(g_st_m2, m2, sizeof m2);
}

/* A program draw handed to the substitution filter first: when it takes it,
 * the arrays that start in the replaced span read the filter's host vertices
 * (same layout and stride) and its index list is drawn instead, then the
 * overlays it asked for (triangle lists over the same vertices, flat colour,
 * alpha blended, depth tested as the draw, no depth write). */
static int subst_draw(void)
{
    PgraphDrawSubst sub;
    uint32_t saved[16], saved_addr[4], a, k;
    double st1 = 0.0;
    if (!g_subst_fn && !g_observe_fn) return 0;
    if (g_st_on < 0) { const char *e = getenv("XBOX_SUBST_TIME"); g_st_on = e && e[0] == '1' && g_perf_on; }   /* perf_now: XBOX_PERF=1 */
    {
        uint32_t offs[16], fmts[16];
        int taken;
        for (a = 0; a < 16; a++) { offs[a] = g_pg.vattr[a].offset; fmts[a] = g_pg.vattr[a].format; }
        if (g_observe_fn) g_observe_fn(g_pg.draw_mode, g_pg.idx, g_pg.idx_count, offs, fmts);   /* fork */
        if (!g_subst_fn) return 0;
        memset(&sub, 0, sizeof sub);
        if (g_st_on) { subst_time_report(); st1 = perf_now(); }     /* the report: before the timed spans */
        taken = g_subst_fn(g_pg.draw_mode, g_pg.idx, g_pg.idx_count, offs, fmts, &sub);
        if (g_st_on) { double t = perf_now(); g_st_filter += t - st1; st1 = t; g_st_ncall++; }
        if (!taken) return 0;
    }
    if (!sub.host || !sub.size || !sub.indices || !sub.count || sub.span == 0) return 0;
    for (a = 0; a < 16; a++) {
        uint32_t off = g_pg.vattr[a].offset & 0x0FFFFFFFu;
        saved[a] = g_pg.vattr[a].offset;
        if (((g_pg.vattr[a].format >> 8) & 0xFFFFFFu) && off - sub.base < sub.span)
            g_pg.vattr[a].offset = PG_SUBST_TAG + (off - sub.base);
    }
    g_subst_host = sub.host;
    g_subst_size = sub.size;
    {
        uint32_t st;
        for (st = 0; st < 4; st++) {
            saved_addr[st] = g_pg.tex[st].address;
            if (sub.address[st]) g_pg.tex[st].address = sub.address[st];
        }
    }
    draw_program(sub.indices, 0, sub.count);
    if (g_st_on) { double t = perf_now(); g_st_main += t - st1; st1 = t; g_st_nsub++; }
    for (a = 0; a < 4; a++) g_pg.tex[a].address = saved_addr[a];   /* the main pass only */
    if (sub.n_overlay) {
        g_mg_brk = 1;                   /* the overlays change state between draws */
        uint32_t mode = g_pg.draw_mode, sf = g_pg.blend_sfactor, df = g_pg.blend_dfactor;
        int be = g_pg.blend_enable, dm = g_pg.depth_mask, cu = g_pg.cull_enable;
        g_pg.draw_mode = 5;
        g_pg.blend_enable = 1; g_pg.blend_sfactor = 0x302; g_pg.blend_dfactor = 0x303;
        g_pg.depth_mask = 0; g_pg.cull_enable = 0;
        for (k = 0; k < sub.n_overlay && k < PGRAPH_SUBST_OVERLAYS; k++) {
            const PgraphDrawOverlay *ov = &sub.overlay[k];
            if (!ov->indices || ov->count < 3) continue;
            if (ov->blend) {
                /* the title's program plus "mov oT0.z, v15.x", v15 = the weights */
                uint32_t so[4], sfm[4], va_o = g_pg.vattr[15].offset, va_f = g_pg.vattr[15].format, st;
                int len = g_pg.prog_len, fin;
                uint16_t inp = g_pg.prog_inputs;
                uint64_t hash = g_pg.prog_hash;
                vshcpu_insn *ins;
                if (len <= 0 || len >= VSHCPU_SLOTS || (inp & 0x8000u) ||
                    ov->weights + 4u * 64u > sub.size) continue;
                fin = g_pg.prog_dec[len - 1].final;
                ins = &g_pg.prog_dec[len];
                /* MOV at prog_dec[len], FINAL moved, inputs | v15, the overlay's hash
                 * (one definition with the shader prewarm thread) */
                vshcpu_t0z_append(g_pg.prog_dec, len, &g_pg.prog_inputs, &g_pg.prog_hash);
                g_pg.prog_len = len + 1;
                g_pg.vattr[15].offset = PG_SUBST_TAG + ov->weights;
                g_pg.vattr[15].format = (4u << 8) | (1u << 4) | 2u;     /* float1, stride 4 */
                for (st = 0; st < 4; st++) {
                    so[st] = g_pg.tex[st].offset; sfm[st] = g_pg.tex[st].format;
                    if (ov->tex_offset[st]) { g_pg.tex[st].offset = ov->tex_offset[st]; g_pg.tex[st].format = ov->tex_format[st]; }
                    if (ov->address[st]) g_pg.tex[st].address = ov->address[st];
                }
                g_alpha_t0z = 1;
                if (ov->rgba[3] > 0.0f) {           /* debug line: flat colour, alpha from the weights */
                    memcpy(g_flat_rgba, ov->rgba, sizeof g_flat_rgba);
                    g_flat_on = 1;
                }
                draw_program(ov->indices, 0, ov->count);
                g_alpha_t0z = 0;
                g_flat_on = 0;
                for (st = 0; st < 4; st++) { g_pg.tex[st].offset = so[st]; g_pg.tex[st].format = sfm[st]; g_pg.tex[st].address = saved_addr[st]; }
                g_pg.vattr[15].offset = va_o; g_pg.vattr[15].format = va_f;
                g_pg.prog_dec[len - 1].final = (uint8_t)fin;
                memset(ins, 0, sizeof *ins);
                g_pg.prog_len = len; g_pg.prog_inputs = inp; g_pg.prog_hash = hash;
                continue;
            }
            memcpy(g_flat_rgba, ov->rgba, sizeof g_flat_rgba);
            g_flat_on = 1;
            draw_program(ov->indices, 0, ov->count);
            g_flat_on = 0;
        }
        g_pg.draw_mode = mode;
        g_pg.blend_enable = be; g_pg.blend_sfactor = sf; g_pg.blend_dfactor = df;
        g_pg.depth_mask = dm; g_pg.cull_enable = cu;
        if (g_st_on) { g_st_ovl += perf_now() - st1; g_st_novl += sub.n_overlay; }
    }
    g_subst_host = NULL;
    g_subst_size = 0;
    for (a = 0; a < 16; a++) g_pg.vattr[a].offset = saved[a];
    for (a = 0; a < 4; a++) g_pg.tex[a].address = saved_addr[a];
    return 1;
}

static void submit_draw(void)
{
    if (g_pg.inline_count == 0 || g_pg.vert_stride == 0)
        return;

    uint32_t num_verts = g_pg.inline_count / g_pg.vert_stride;
    if (num_verts < 3)
        return;
    {   /* In the XBOX_NV2A_DRAWLOG / diag `drawlog` frames: inline-array draws
         * too, which the program draw log never saw. */
        int f = (int)d3d8_PresentSeq();
        if (g_drawlog_lo >= 0 && f >= g_drawlog_lo && f < g_drawlog_lo + g_drawlog_n) {
            const uint32_t *v = g_pg.inline_data;
            fprintf(stderr, "[DRAW] f%d INLINE mode %u n %u stride %u xf %u vsh %d blend %d %X/%X z %d | v0 %08X %08X %08X %08X %08X %08X\n",
                    f, g_pg.draw_mode, num_verts, g_pg.vert_stride, g_pg.xf_mode, vsh_active(),
                    g_pg.blend_enable, g_pg.blend_sfactor, g_pg.blend_dfactor, g_pg.depth_test,
                    v[0], v[1], v[2], v[3], v[4], g_pg.vert_stride > 5 ? v[5] : 0);
        }
    }

    const uint32_t *src = g_pg.inline_data;
    int actual_prim_type = g_pg.d3d_prim_type;
    uint32_t out_vert_count = num_verts;

    /* Handle QUADS (mode 8): convert to triangle list (6 verts per quad) */
    int is_quads = (g_pg.draw_mode == 8);
    uint32_t num_quads = is_quads ? (num_verts / 4) : 0;
    if (is_quads) {
        out_vert_count = num_quads * 6;  /* 2 triangles per quad */
        actual_prim_type = D3DPT_TRIANGLELIST;
    }

    /* Calculate primitive count */
    uint32_t prim_count = 0;
    switch (actual_prim_type) {
        case D3DPT_TRIANGLELIST:  prim_count = out_vert_count / 3; break;
        case D3DPT_TRIANGLESTRIP: prim_count = out_vert_count - 2; break;
        case D3DPT_TRIANGLEFAN:   prim_count = out_vert_count - 2; break;
        case D3DPT_LINELIST:      prim_count = out_vert_count / 2; break;
        case D3DPT_LINESTRIP:     prim_count = out_vert_count - 1; break;
        default: prim_count = out_vert_count / 3; break;
    }
    if (prim_count == 0)
        return;
    {
        static int primlog = -1;        /* XBOX_NV2A_PRIMLOG: fixed-mode points / lines */
        if (primlog < 0) { const char *e = getenv("XBOX_NV2A_PRIMLOG"); primlog = e && e[0] == '1'; }
        if (primlog && actual_prim_type == D3DPT_POINTLIST) g_primlog_ff[0]++;
        if (primlog && (actual_prim_type == D3DPT_LINELIST || actual_prim_type == D3DPT_LINESTRIP))
            g_primlog_ff[1]++;
    }

    /* Convert inline vertices to OutputVertex (28 bytes) */
    OutputVertex *out = (OutputVertex *)_alloca(out_vert_count * sizeof(OutputVertex));

    /* Helper to convert one inline vertex */
    #define CONVERT_VERT(dst_idx, src_idx) do { \
        uint32_t _b = (src_idx) * g_pg.vert_stride; \
        out[dst_idx].x     = u2f(src[_b + 0]); \
        out[dst_idx].y     = u2f(src[_b + 1]); \
        out[dst_idx].z     = 0.0f; \
        out[dst_idx].rhw   = 1.0f; \
        out[dst_idx].u     = u2f(src[_b + 2]); \
        out[dst_idx].v     = u2f(src[_b + 3]); \
        out[dst_idx].color = src[_b + 4]; \
    } while(0)

    if (is_quads) {
        /* Convert quads (v0,v1,v2,v3) → two triangles (v0,v1,v2), (v0,v2,v3) */
        uint32_t out_idx = 0;
        for (uint32_t q = 0; q < num_quads; q++) {
            uint32_t qi = q * 4;
            CONVERT_VERT(out_idx + 0, qi + 0);  /* tri 1: v0 */
            CONVERT_VERT(out_idx + 1, qi + 1);  /* tri 1: v1 */
            CONVERT_VERT(out_idx + 2, qi + 2);  /* tri 1: v2 */
            CONVERT_VERT(out_idx + 3, qi + 0);  /* tri 2: v0 */
            CONVERT_VERT(out_idx + 4, qi + 2);  /* tri 2: v2 */
            CONVERT_VERT(out_idx + 5, qi + 3);  /* tri 2: v3 */
            out_idx += 6;
        }
    } else {
        for (uint32_t i = 0; i < num_verts; i++) {
            CONVERT_VERT(i, i);
        }
    }
    #undef CONVERT_VERT

    /* Chyron scroll: shift X for vertices in the chyron Y band (366-382).
     * Simple continuous scroll — no per-vertex wrapping to avoid artifacts
     * from split triangle-strip quads spanning the screen. */
    if (g_pg.chyron_scroll_offset != 0.0f && out_vert_count >= 6) {
        /* Check if this draw is in the chyron band */
        int is_chyron = 1;
        for (uint32_t i = 0; i < (out_vert_count < 8 ? out_vert_count : 8); i++) {
            if (out[i].y < 360.0f || out[i].y > 390.0f) {
                is_chyron = 0;
                break;
            }
        }
        if (is_chyron) {
            /* Find the total text width */
            float min_x = 9999.0f, max_x = -9999.0f;
            for (uint32_t i = 0; i < out_vert_count; i++) {
                if (out[i].x < min_x) min_x = out[i].x;
                if (out[i].x > max_x) max_x = out[i].x;
            }
            float text_width = max_x - min_x;

            /* Scroll loops: text slides left, then resets to start position.
             * Total cycle = text scrolls fully off-left + re-enters from right. */
            float cycle = text_width + 640.0f;
            float scroll = fmodf(g_pg.chyron_scroll_offset, cycle);

            /* Apply uniform shift to ALL vertices (no per-vertex wrap) */
            for (uint32_t i = 0; i < out_vert_count; i++) {
                out[i].x -= scroll;
            }
        }
    }

    /* Log first few draws' vertex positions (once) */
    if (g_pg.stats.draw_calls < 3 && num_verts >= 3) {
        fprintf(stderr, "[PGRAPH-D3D11] Draw verts (mode=%u, %u in → %u out):\n",
                g_pg.draw_mode, num_verts, out_vert_count);
        uint32_t show = num_verts < 8 ? num_verts : 8;
        for (uint32_t i = 0; i < show; i++) {
            uint32_t b = i * g_pg.vert_stride;
            fprintf(stderr, "  [%u] pos=(%.1f, %.1f) uv=(%.3f, %.3f) color=0x%08X\n",
                    i, u2f(src[b+0]), u2f(src[b+1]), u2f(src[b+2]), u2f(src[b+3]), src[b+4]);
        }
    }

    /* Get D3D8 device */
    IDirect3DDevice8 *dev = xbox_GetD3DDevice();
    if (!dev) return;

    /* Set up 2D render state — always enable alpha for menu transparency */
    dev->lpVtbl->SetRenderState(dev, D3DRS_ZENABLE, FALSE);
    dev->lpVtbl->SetRenderState(dev, D3DRS_LIGHTING, FALSE);
    dev->lpVtbl->SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE);
    dev->lpVtbl->SetRenderState(dev, D3DRS_FOGENABLE, FALSE);
    dev->lpVtbl->SetRenderState(dev, D3DRS_SPECULARENABLE, FALSE);
    dev->lpVtbl->SetRenderState(dev, D3DRS_STENCILENABLE, FALSE);
    dev->lpVtbl->SetRenderState(dev, D3DRS_COLORWRITEENABLE, 0xF);
    /* XBOX_TEST_NOBLEND=1 forces blending off. Every draw here uses
     * SRCALPHA/INVSRCALPHA, so a source alpha of zero makes the draw a no-op
     * and is indistinguishable from "the draw never happened" when all you can
     * see is the frame buffer. This separates the two. Diagnostic; default on
     * (i.e. blending enabled) so behaviour is unchanged unless asked for. */
    {
        static int noblend = -1;
        if (noblend < 0) {
            const char *e = getenv("XBOX_TEST_NOBLEND");
            noblend = (e && e[0] == '1') ? 1 : 0;
        }
        dev->lpVtbl->SetRenderState(dev, D3DRS_ALPHABLENDENABLE,
                                    noblend ? FALSE : TRUE);
    }
    dev->lpVtbl->SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    dev->lpVtbl->SetRenderState(dev, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);

    /* Set FVF for pre-transformed 2D with texture */
    dev->lpVtbl->SetVertexShader(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);

    /* Bind texture based on NV2A VRAM offset.
     * Game-specific texture mapping is handled via GAME_HAS_FONT_ATLAS
     * compile flag. Generic path uses vertex color only. */
#ifdef GAME_HAS_FONT_ATLAS
    if (g_textures_loaded) {
        if (!g_pg.texture_lookup_done) {
            g_pg.texture_lookup_done = 1;
            fprintf(stderr, "[PGRAPH-D3D11] Texture lookup init (global_txd has %d textures)\n",
                    g_global_txd.count);
            for (int ti = 0; ti < g_global_txd.count; ti++) {
                fprintf(stderr, "    [%3d] %-24s %3ux%-3u fmt=0x%X\n",
                        ti, g_global_txd.entries[ti].name,
                        g_global_txd.entries[ti].width,
                        g_global_txd.entries[ti].height,
                        g_global_txd.entries[ti].format);
            }
        }

        IDirect3DTexture8 *tex = NULL;
        uint32_t vram_off = g_pg.tex[0].offset;
        switch (vram_off) {
            case 0x03C1ED00: tex = txd_find(&g_global_txd, "B3Logo"); break;
            case 0x03C24700: tex = txd_find(&g_global_txd, "bg"); break;
            case 0x03C24B80: tex = txd_find(&g_global_txd, "big_curve"); break;
            case 0x03C7BE00: tex = txd_find(&g_global_txd, "Buttons"); break;
            case 0x03C95700: tex = txd_find(&g_global_txd, "dpad"); break;
            case 0x03C95980: tex = txd_find(&g_global_txd, "FE"); break;
            case 0x03CA1A80: tex = txd_find(&g_global_txd, "small_curve"); break;
            case 0x03D57000: tex = txd_find(&g_global_txd, "box_curve"); break;
            case 0x03CB9200: tex = txd_find(&g_global_txd, "grid"); break;
            case 0x02EC0400:
                dev->lpVtbl->EndScene(dev);
                g_pg.inline_count = 0;
                return;
            case 0x021C4100:
                if (!g_pg.font_atlas) {
                    g_pg.font_atlas = create_dxt5_texture(dev,
                        FONT_ATLAS_WIDTH, FONT_ATLAS_HEIGHT,
                        font_atlas_dxt5, FONT_ATLAS_SIZE);
                }
                tex = g_pg.font_atlas;
                break;
            case 0: tex = NULL; break;
            default: tex = NULL; break;
        }

        if (tex) {
            dev->lpVtbl->SetTexture(dev, 0, (IDirect3DBaseTexture8 *)tex);
            dev->lpVtbl->SetTextureStageState(dev, 0, 1 /*COLOROP*/, 4 /*MODULATE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 2 /*COLORARG1*/, 2 /*TEXTURE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 3 /*COLORARG2*/, 0 /*DIFFUSE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 4 /*ALPHAOP*/, 4 /*MODULATE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 5 /*ALPHAARG1*/, 2 /*TEXTURE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 6 /*ALPHAARG2*/, 0 /*DIFFUSE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 13 /*ADDRESSU*/, 3 /*CLAMP*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 14 /*ADDRESSV*/, 3 /*CLAMP*/);
        } else {
            /* No texture — use vertex color only */
            dev->lpVtbl->SetTexture(dev, 0, NULL);
            dev->lpVtbl->SetTextureStageState(dev, 0, 1 /*COLOROP*/, 2 /*SELECTARG1*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 2 /*COLORARG1*/, 0 /*DIFFUSE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 4 /*ALPHAOP*/, 2 /*SELECTARG1*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 5 /*ALPHAARG1*/, 0 /*DIFFUSE*/);
        }
    } else {
        /* No texture for this draw -- take the vertex colour, exactly as the
         * sibling branches above do.
         *
         * These four calls are not optional. dev_SetTexture(stage, NULL) sets
         * COLOROP to D3DTOP_DISABLE, and the pixel shader's stage loop bails on
         * the first stage whose COLOROP is <= D3DTOP_DISABLE -- so leaving them
         * out made every draw on this path return input.diffuse untouched.
         * Measured before the fix: the frame was pure white with blending
         * forced off, and invisible with it on. */
        dev->lpVtbl->SetTexture(dev, 0, NULL);
        dev->lpVtbl->SetTextureStageState(dev, 0, 1 /*COLOROP*/,   2 /*SELECTARG1*/);
        dev->lpVtbl->SetTextureStageState(dev, 0, 2 /*COLORARG1*/, 0 /*DIFFUSE*/);
        dev->lpVtbl->SetTextureStageState(dev, 0, 4 /*ALPHAOP*/,   2 /*SELECTARG1*/);
        dev->lpVtbl->SetTextureStageState(dev, 0, 5 /*ALPHAARG1*/, 0 /*DIFFUSE*/);
    }
#else
    /* Bind the texture the title actually set, exactly as apply_draw_state
     * does.  This used to be an unconditional SetTexture(0, NULL) with a
     * "use vertex color only" comment, which meant the translator never bound
     * a texture at all: every draw came out as flat vertex colour, so nothing
     * textured -- no UI art, no glyphs, no video -- could ever appear no matter
     * what the rest of the pipeline did.  The real texture lookup was sitting
     * in the branch above, behind GAME_HAS_FONT_ATLAS, which is defined
     * nowhere. */
    {
        IDirect3DTexture8 *t = g_pg.tex[0].enabled ? tex_upload(dev, 0) : NULL;
        if (t) {
            dev->lpVtbl->SetTexture(dev, 0, (IDirect3DBaseTexture8 *)t);
            dev->lpVtbl->SetTextureStageState(dev, 0, 1 /*COLOROP*/,   4 /*MODULATE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 2 /*COLORARG1*/, 2 /*TEXTURE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 3 /*COLORARG2*/, 0 /*DIFFUSE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 4 /*ALPHAOP*/,   4 /*MODULATE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 5 /*ALPHAARG1*/, 2 /*TEXTURE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 6 /*ALPHAARG2*/, 0 /*DIFFUSE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 13 /*ADDRESSU*/, 3 /*CLAMP*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 14 /*ADDRESSV*/, 3 /*CLAMP*/);
        } else {
            dev->lpVtbl->SetTexture(dev, 0, NULL);
            dev->lpVtbl->SetTextureStageState(dev, 0, 1 /*COLOROP*/,   2 /*SELECTARG1*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 2 /*COLORARG1*/, 0 /*DIFFUSE*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 4 /*ALPHAOP*/,   2 /*SELECTARG1*/);
            dev->lpVtbl->SetTextureStageState(dev, 0, 5 /*ALPHAARG1*/, 0 /*DIFFUSE*/);
        }
    }
#endif

    /* Begin scene if needed */
    dev->lpVtbl->BeginScene(dev);

    /* Draw */
    hud_scale_out(out, out_vert_count);
    temporal_ffp_note("inline", out_vert_count);   /* fork: temporal diagnostic */
    g_d3d8_light_mark = light_draw();           /* fork: the lights (d3d8_lights.h) */
    dev->lpVtbl->DrawPrimitiveUP(dev, (D3DPRIMITIVETYPE)g_pg.d3d_prim_type,
                                  prim_count, out, sizeof(OutputVertex));
    g_d3d8_light_mark = 0;

    g_pg.stats.draw_calls++;
    g_pg.stats.vertices_submitted += num_verts;
    g_pg.draws_since_present++;

    if (g_pg.stats.draw_calls <= 5 || (g_pg.stats.draw_calls % 1000) == 0) {
        fprintf(stderr, "[PGRAPH-D3D11] Draw #%u: %u verts, prim=%d, prims=%u\n",
                g_pg.stats.draw_calls, num_verts, g_pg.d3d_prim_type, prim_count);
    }
}

/* ══════════════════════════════════════════════════════════════════════
 * Method Handler
 * ══════════════════════════════════════════════════════════════════════ */

int pgraph_d3d11_method(int subchannel, uint32_t method, uint32_t param)
{
    if (!g_pg.initialized)
        return 0;
    if (g_perf_detail && method != NV097_SET_BEGIN_END && method != NV097_DRAW_ARRAYS &&
        method != NV097_ARRAY_ELEMENT16 && method != NV097_ARRAY_ELEMENT32 &&
        (method < NV2A_VA_OFFSET_BASE || method >= NV2A_VA_OFFSET_BASE + NV2A_VA_SLOTS * 4))
        g_mg_brk = 1;
    {   /* XBOX_NV2A_SUBCHLOG=N (diagnostic): the first N methods sent to a
         * subchannel other than 0 -- 2D objects (surface copies, blits) that
         * this 3D translator would otherwise read as NV097 methods. */
        static int left = -1;
        if (left < 0) { const char *e = getenv("XBOX_NV2A_SUBCHLOG"); left = e ? atoi(e) : 0; }
        if (left > 0 && subchannel != 0) {
            left--;
            fprintf(stderr, "[SUBCH] %d method %04X param %08X present %u\n",
                    subchannel, method, param, d3d8_PresentSeq());
        }
    }

    /* Vertex stream binding. These are strided ranges rather than single
     * methods, so they are matched ahead of the switch. Both were previously
     * swallowed by the catch-all ignore list at the bottom of this function,
     * which is why no stream ever reached the draw path. */
    if (method >= NV2A_VA_OFFSET_BASE &&
        method <  NV2A_VA_OFFSET_BASE + NV2A_VA_SLOTS * 4) {
        va_offset_set((method - NV2A_VA_OFFSET_BASE) >> 2, param);   /* shared with the runs */
        g_pg.stats.methods_handled++;
        return 1;
    }
    if (method >= NV2A_VA_FORMAT_BASE &&
        method <  NV2A_VA_FORMAT_BASE + NV2A_VA_SLOTS * 4) {
        va_format_set((method - NV2A_VA_FORMAT_BASE) >> 2, param);
        g_pg.stats.methods_handled++;
        return 1;
    }

    g_pg.stats.methods_handled++;

    switch (method) {

    /* ── Draw Begin/End ── */
    case NV097_SET_BEGIN_END:
        if (param == 0) {
            /* END: submit accumulated vertices */
            if (g_pg.idx_count) {
                if (vsh_active()) {
                    if (!subst_draw())
                        draw_program(g_pg.idx, 0, g_pg.idx_count);
                } else
                    g_vs.raw_indexed++;   /* fixed-function indexed: no transform yet */
                idx_reset();
            }
            if (g_pg.in_draw) {
                submit_draw();
                g_pg.in_draw = 0;
            }
            if (g_occ_njob) occ_between_draws();     /* S2b: a report done meanwhile */
            if (g_s3_prev && !g_s3_sent) s3_draw();  /* S3, on */
        } else {
            /* BEGIN: start new draw */
            g_pg.in_draw = 1;
            g_pg.draw_mode = param;
            g_pg.d3d_prim_type = nv2a_draw_mode_to_d3d(param);
            g_pg.inline_count = 0;
            idx_reset();
        }
        return 1;

    /* ── Vertex Array Draw ── */
    case NV097_DRAW_ARRAYS: {
        uint32_t start = param & 0x00FFFFFFu;
        uint32_t count = ((param >> 24) & 0xFFu) + 1u;
        if (vsh_active()) {
            /* Collected and drawn at END, so a strip split over several
             * DRAW_ARRAYS stays one strip. */
            uint32_t k;
            for (k = 0; k < count; k++)
                idx_push(start + k);
        } else {
            draw_arrays(start, count);
        }
        return 1;
    }

    /* ── Indexed vertices: two 16-bit indices per word, low half first ── */
    case NV097_ARRAY_ELEMENT16:
        idx_push(param & 0xFFFFu);
        idx_push(param >> 16);
        return 1;
    case NV097_ARRAY_ELEMENT32:
        idx_push(param);
        return 1;

    /* ── Transform state ── */
    case NV097_SET_TRANSFORM_EXECUTION_MODE:
        g_pg.xf_mode = param & NV097_SET_TRANSFORM_EXECUTION_MODE_MODE;
        return 1;
    case NV097_SET_TRANSFORM_PROGRAM_LOAD:
        g_pg.prog_load = param;
        return 1;
    case NV097_SET_TRANSFORM_PROGRAM_START:
        if (g_pg.prog_start != param) {
            g_pg.prog_start = param;
            g_pg.prog_dirty = 1;
        }
        return 1;
    case NV097_SET_TRANSFORM_CONSTANT_LOAD:
        g_pg.const_load = param;
        return 1;
    case NV097_SET_TRANSFORM_PROGRAM ... NV097_SET_TRANSFORM_PROGRAM + 0x7C: {
        /* One component per method slot; the load pointer advances after
         * the fourth. */
        uint32_t slot = (method - NV097_SET_TRANSFORM_PROGRAM) / 4;
        if (g_pg.prog_load < VSHCPU_SLOTS) {
            g_pg.prog[g_pg.prog_load][slot % 4] = param;
            g_pg.prog_dirty = 1;
            if (slot % 4 == 3)
                g_pg.prog_load++;
        }
        return 1;
    }
    case NV097_SET_TRANSFORM_CONSTANT ... NV097_SET_TRANSFORM_CONSTANT + 0x7C: {
        uint32_t slot = (method - NV097_SET_TRANSFORM_CONSTANT) / 4;
        if (g_pg.const_load < VSHCPU_CONSTANTS) {
            vc_set(&g_pg.vconst[g_pg.const_load][slot % 4], param);
            if (slot % 4 == 3)
                g_pg.const_load++;
        }
        return 1;
    }
    case NV097_SET_CLIP_MIN:
        g_pg.clip_min = u2f(param);
        return 1;
    case NV097_SET_CLIP_MAX:
        g_pg.clip_max = u2f(param);
        return 1;

    /* ── Inline Vertex Data ── */
    case NV097_INLINE_ARRAY:
        if (g_pg.in_draw && g_pg.inline_count < MAX_INLINE_VERTS * INLINE_VERT_DWORDS) {
            g_pg.inline_data[g_pg.inline_count++] = param;
        }
        return 1;

    /* ── Constant ("inline") vertex attributes ──
     *
     * These feed any attribute whose array is disabled.  Dropping them meant
     * every unbound attribute fell back to a hardcoded guess: diffuse became
     * white, so the title's backdrop quad covered the screen in white, and
     * texcoords became 0,0.  Semantics follow the NV2A model in
     * reference/cxbx-reloaded EmuNV2A_PGRAPH.cpp. */
    case NV097_SET_VERTEX_DATA4UB ... NV097_SET_VERTEX_DATA4UB + 0x3C: {
        uint32_t a = (method - NV097_SET_VERTEX_DATA4UB) / 4;
        va_const_init();
        g_pg.vattr_const[a][0] = (float)( param        & 0xFF) / 255.0f;
        g_pg.vattr_const[a][1] = (float)((param >>  8) & 0xFF) / 255.0f;
        g_pg.vattr_const[a][2] = (float)((param >> 16) & 0xFF) / 255.0f;
        g_pg.vattr_const[a][3] = (float)((param >> 24) & 0xFF) / 255.0f;
        return 1;
    }

    case NV097_SET_VERTEX_DATA4F_M ... NV097_SET_VERTEX_DATA4F_M + 0xFC: {
        uint32_t i = (method - NV097_SET_VERTEX_DATA4F_M) / 4;
        va_const_init();
        g_pg.vattr_const[i / 4][i % 4] = u2f(param);
        return 1;
    }

    case NV097_SET_VERTEX_DATA2F_M ... NV097_SET_VERTEX_DATA2F_M + 0x7C: {
        uint32_t i = (method - NV097_SET_VERTEX_DATA2F_M) / 4;
        uint32_t a = i / 2;
        va_const_init();
        g_pg.vattr_const[a][i % 2] = u2f(param);
        g_pg.vattr_const[a][2] = 0.0f;
        g_pg.vattr_const[a][3] = 1.0f;
        return 1;
    }

    case NV097_SET_VERTEX_DATA4S_M ... NV097_SET_VERTEX_DATA4S_M + 0x7C: {
        uint32_t i = (method - NV097_SET_VERTEX_DATA4S_M) / 4;
        uint32_t a = i / 2, part = i % 2;
        va_const_init();
        g_pg.vattr_const[a][part * 2 + 0] =
            ((float)(int16_t)( param        & 0xFFFF) * 2.0f + 1.0f) / 65535.0f;
        g_pg.vattr_const[a][part * 2 + 1] =
            ((float)(int16_t)((param >> 16) & 0xFFFF) * 2.0f + 1.0f) / 65535.0f;
        return 1;
    }

    case NV097_SET_VERTEX_DATA2S ... NV097_SET_VERTEX_DATA2S + 0x3C: {
        uint32_t a = (method - NV097_SET_VERTEX_DATA2S) / 4;
        va_const_init();
        g_pg.vattr_const[a][0] = (float)(int16_t)( param        & 0xFFFF);
        g_pg.vattr_const[a][1] = (float)(int16_t)((param >> 16) & 0xFFFF);
        g_pg.vattr_const[a][2] = 0.0f;
        g_pg.vattr_const[a][3] = 1.0f;
        return 1;
    }

    /* ── Clear ── */
    case NV097_SET_COLOR_CLEAR_VALUE:
        g_pg.clear_color = param;
        return 1;

    case NV097_SET_CLEAR_RECT_HORIZONTAL:
        g_pg.clear_rect_h = param;
        return 1;

    case NV097_SET_CLEAR_RECT_VERTICAL:
        g_pg.clear_rect_v = param;
        return 1;

    case NV097_SET_STENCIL_TEST_ENABLE: g_pg.stencil_test = param != 0; return 1;
    case NV097_SET_STENCIL_MASK:        g_pg.stencil_mask_write = param & 0xFF; return 1;
    case NV097_SET_STENCIL_FUNC:        g_pg.stencil_func = param; return 1;
    case NV097_SET_STENCIL_FUNC_REF:    g_pg.stencil_ref = param & 0xFF; return 1;
    case NV097_SET_STENCIL_FUNC_MASK:   g_pg.stencil_mask_read = param & 0xFF; return 1;
    case NV097_SET_STENCIL_OP_FAIL:     g_pg.stencil_op[0] = param; return 1;
    case NV097_SET_STENCIL_OP_ZFAIL:    g_pg.stencil_op[1] = param; return 1;
    case NV097_SET_STENCIL_OP_ZPASS:    g_pg.stencil_op[2] = param; return 1;
    case NV097_SET_CULL_FACE:           g_pg.cull_face = param; return 1;
    case NV097_SET_FRONT_FACE:          g_pg.front_face = param; return 1;
    case NV097_SET_ZSTENCIL_CLEAR_VALUE: {
        static int left = -1;
        if (left < 0) { const char *e = getenv("XBOX_NV2A_SURFLOG"); left = e ? atoi(e) : 0; }
        if (left > 0 && param != g_pg.zstencil_clear) {
            left--;
            fprintf(stderr, "[SURF] zstencil clear = %08X (present %u)\n", param, d3d8_PresentSeq());
        }
        g_pg.zstencil_clear = param;
        return 1;
    }
    case NV097_SET_SPECULAR_ENABLE:
    case NV097_SET_LIGHT_CONTROL: {
        /* XBOX_NV2A_SURFLOG also logs changes of these two. */
        static int left = -1;
        uint32_t old = method == NV097_SET_SPECULAR_ENABLE ? (uint32_t)g_pg.specular_enable : g_pg.light_control;
        if (method == NV097_SET_SPECULAR_ENABLE) g_pg.specular_enable = param != 0;
        else g_pg.light_control = param;
        if (left < 0) { const char *e = getenv("XBOX_NV2A_SURFLOG"); left = e ? atoi(e) : 0; }
        if (left > 0 && old != (method == NV097_SET_SPECULAR_ENABLE ? (uint32_t)(param != 0) : param)) {
            left--;
            fprintf(stderr, "[SURF] %s = %08X (present %u)\n",
                    method == NV097_SET_SPECULAR_ENABLE ? "specular enable" : "light control", param, d3d8_PresentSeq());
        }
        return 1;
    }
    case NV097_SET_POINT_PARAMS_ENABLE:
        g_pg.point_params_enable = param != 0;
        return 1;
    case NV097_SET_POINT_SMOOTH_ENABLE:
        g_pg.point_smooth = param != 0;
        return 1;
    case NV097_SET_POINT_SIZE:
        if (param <= 0x1FF) g_pg.point_size = param;
        return 1;
    case NV097_SET_LINE_WIDTH:
        g_pg.line_width = param & 0x1FFu;
        return 1;
    case NV097_SET_POINT_PARAMS + 0x00: case NV097_SET_POINT_PARAMS + 0x04:
    case NV097_SET_POINT_PARAMS + 0x08: case NV097_SET_POINT_PARAMS + 0x0C:
    case NV097_SET_POINT_PARAMS + 0x10: case NV097_SET_POINT_PARAMS + 0x14:
    case NV097_SET_POINT_PARAMS + 0x18: case NV097_SET_POINT_PARAMS + 0x1C:
        memcpy(&g_pg.point_params[(method - NV097_SET_POINT_PARAMS) / 4], &param, 4);
        return 1;

    case NV097_SET_WINDOW_CLIP_TYPE:
        g_pg.wclip_type = param & 1;
        wclip_update();
        return 1;

    case NV097_SET_WINDOW_CLIP_HORIZONTAL ... NV097_SET_WINDOW_CLIP_HORIZONTAL + 0x1C:
    case NV097_SET_WINDOW_CLIP_VERTICAL ... NV097_SET_WINDOW_CLIP_VERTICAL + 0x1C: {
        /* As xemu: writing slot k fills slots k..7. */
        int vert = method >= NV097_SET_WINDOW_CLIP_VERTICAL;
        uint32_t k = (method - (vert ? NV097_SET_WINDOW_CLIP_VERTICAL
                                     : NV097_SET_WINDOW_CLIP_HORIZONTAL)) / 4;
        uint32_t old = vert ? g_pg.wclip_y[k] : g_pg.wclip_x[k];
        for (; k < 8; k++) {
            if (vert) g_pg.wclip_y[k] = param;
            else      g_pg.wclip_x[k] = param;
        }
        g_pg.wclip_seen = 1;
        wclip_update();
        {
            static int left = -1;
            if (left < 0) { const char *e = getenv("XBOX_NV2A_SURFLOG"); left = e ? atoi(e) : 0; }
            if (left > 0 && param != old) {
                left--;
                fprintf(stderr, "[SURF] window clip %s[%u] = %u..%u (type %u)\n", vert ? "y" : "x",
                        (method - (vert ? NV097_SET_WINDOW_CLIP_VERTICAL : NV097_SET_WINDOW_CLIP_HORIZONTAL)) / 4,
                        param & 0xFFF, (param >> 16) & 0xFFF, g_pg.wclip_type);
            }
        }
        return 1;
    }

    case NV097_CLEAR_REPORT_VALUE:          /* zpass counter and reports */
        if (!occ_enabled()) return 0;
        if (param == NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT) occ_clear();
        return 1;
    case NV097_SET_ZPASS_PIXEL_COUNT_ENABLE:
        if (!occ_enabled()) return 0;
        occ_enable(param != 0);
        return 1;
    case NV097_GET_REPORT:
        if (!occ_enabled()) return 0;
        occ_get_report(param);
        return 1;

    case NV097_SET_SURFACE_COLOR_OFFSET:
        /* The title double-buffers by pointing the render surface at the other
         * buffer each frame, which is the only frame boundary it gives us: it
         * emits no NV097_FLIP_STALL and writes no CRTC register we can see.
         * A change here means the frame just finished is complete, so it is
         * the moment to present. Presenting on a 16 ms timer instead landed
         * between the frame's clear and its draw, so what reached the screen
         * was a freshly cleared buffer -- black -- every time. */
        {   /* XBOX_FLIP_LOG=1 (diagnostic): every surface change, timestamped */
            static int flog = -1;
            if (flog < 0) { const char *e = getenv("XBOX_FLIP_LOG"); flog = e && e[0] == '1'; }
            if (flog && param != g_pg.surface_color_offset) {
                LARGE_INTEGER q, f;
                QueryPerformanceCounter(&q);
                QueryPerformanceFrequency(&f);
                fprintf(stderr, "[FLIP] t=%.1f %08X -> %08X draws %u\n",
                        (double)q.QuadPart * 1000.0 / (double)f.QuadPart,
                        g_pg.surface_color_offset, param, g_pg.draws_since_present);
            }
        }
        peek_after("frame (flip)");
        if (g_pg.surface_offset_seen && param != g_pg.surface_color_offset) {
            /* The surface it leaves holds a video frame the title
             * has just written (d3d8_device.c): that frame's one present. */
            int video = d3d8_GuestFramebufferFlip(g_pg.surface_color_offset);
            g_pg.frame_complete = 1;
            g_pg.prev_surface_offset = g_pg.surface_color_offset;
            /* A surface flip is the title's real frame boundary --
             * present here, and only here, once flips are seen. Presenting on
             * every clear (and on the pump's 16 ms fallback) showed each
             * render pass as its own frame: the 3D menus clear depth between
             * the background, the set and the UI, so character select
             * alternated between a lone ice cave and a half-drawn platform. */
            g_pg.flip_mode = 1;
            g_pg.last_flip_ms = GetTickCount64();
            if (g_pg.draws_since_present > 0) {
                occ_image_end();
                g_pg.draws_since_present = 0;
                g_pg.frame_no++;
                pass_phase_image_done();
                box_image_done();
                hud_image_done();
                if (g_image_end_cb) g_image_end_cb();
                /* A video frame flipped after draws as well (the first frame
                 * of eabig, at every start) is a video frame all the same: the
                 * GPU check applies to it too (else the pump presents it). */
                if (!video) {
                    d3d8_NoteRenderedFrame();
                    d3d8_PresentFrame();
                } else if (d3d8_VideoPresentReady()) d3d8_PresentFrame();
            } else if (video && d3d8_VideoPresentReady()) {
                /* A video frame has no draws. Never while the GPU
                 * is still on the previous one -- the pump then presents it
                 * on a later tick (nv2a_live_pb.c), without blocking. */
                pgraph_d3d11_flush();
                d3d8_PresentFrame();
            }
        }
        {
            /* XBOX_NV2A_SURFLOG=N (diagnostic): the first N surface changes,
             * with the draws issued to the previous surface. */
            static int left = -1;
            if (left < 0) { const char *e = getenv("XBOX_NV2A_SURFLOG"); left = e ? atoi(e) : 0; }
            if (left > 0 && param != g_pg.surface_color_offset) {
                left--;
                fprintf(stderr, "[SURF] color %08X -> %08X after %u draws (clip h %08X v %08X) present %u\n",
                        g_pg.surface_color_offset, param, g_pg.draws_since_present,
                        g_pg.surface_clip_h, g_pg.surface_clip_v, d3d8_PresentSeq());
            }
        }
        g_pg.surface_color_offset = param;
        g_pg.surface_offset_seen = 1;
        return 1;

    case NV097_CLEAR_SURFACE:
    {
        IDirect3DDevice8 *dev = xbox_GetD3DDevice();

        /* A clear starts a new frame, so whatever was drawn before it is a
         * finished frame -- present it now, before wiping the buffer.
         *
         * This has to happen here rather than in the pump's tick, because the
         * tick presents whatever state the surface is in when the batch runs
         * out, and that landed between a frame's clear and its draw every
         * time: a cleared black buffer was what reached the screen while the
         * title's geometry was being submitted correctly. The surface-offset
         * flip would be the more faithful signal, but this title does not
         * change it. */
        {
            /* Per-frame trace.  The screen is a single flat colour in every
             * captured frame, so the question is whether that colour is the
             * clear value, and whether the draws that are issued reach it.
             * Counting draws alone cannot answer either. */
            static int trace = -1;
            static unsigned fno = 0;
            if (trace < 0) {
                const char *e = getenv("XBOX_D3D_FRAMELOG");
                trace = (e && e[0] == '1') ? 1 : 0;
            }
            if (trace) {
                fprintf(stderr,
                        "[frame %5u] clear=%08X flags=%02X rect %08X %08X draws=%u dc=%u vtx=%u\n",
                        fno++, g_pg.clear_color, param & 0xFF,
                        g_pg.clear_rect_h, g_pg.clear_rect_v,
                        g_pg.draws_since_present, g_pg.stats.draw_calls,
                        g_pg.stats.vertices_submitted);
                fflush(stderr);
            }
        }
        {
            static unsigned rc = 0;
            if (++rc == 400) pgraph_d3d11_report_ignored();
        }
        if (g_pg.draws_since_present > 0 && !pgraph_d3d11_flipping()) {
            occ_image_end();
            g_pg.draws_since_present = 0;
            g_pg.frame_no++;
            pass_phase_image_done();
            box_image_done();
            hud_image_done();
            if (g_image_end_cb) g_image_end_cb();
            d3d8_NoteRenderedFrame();     /* the title's draws, not a video frame */
            d3d8_PresentFrame();
        }
        if (dev) {
            uint32_t flags = 0;
            if (param & 0xF0) flags |= 1;  /* D3DCLEAR_TARGET */
            if (param & 0x01) flags |= 2;  /* D3DCLEAR_ZBUFFER */
            if (param & 0x02) flags |= 4;  /* D3DCLEAR_STENCIL */
            /* Only the clear rectangle (NV_PGRAPH_CLEARRECTX/Y: min in bits
             * 0..11, max in 16..27, inclusive) -- see d3d8_ClearRect. */
            d3d8_ClearRect(flags, g_pg.clear_color, 1.0f, 0,
                           g_pg.clear_rect_h & 0xFFF, g_pg.clear_rect_v & 0xFFF,
                           (g_pg.clear_rect_h >> 16) & 0xFFF, (g_pg.clear_rect_v >> 16) & 0xFFF);
        }
        peek_after("clear");
        g_pg.stats.clears++;
        return 1;
    }

    /* ── Render State ── */
    case NV097_SET_DEPTH_TEST_ENABLE:
        g_pg.depth_test = param ? 1 : 0;
        return 1;

    case NV097_SET_BLEND_ENABLE:
        g_pg.blend_enable = param ? 1 : 0;
        return 1;

    case NV097_SET_BLEND_FUNC_SFACTOR:
        g_pg.blend_sfactor = param;
        return 1;

    case NV097_SET_BLEND_FUNC_DFACTOR:
        g_pg.blend_dfactor = param;
        return 1;

    case NV097_SET_CULL_FACE_ENABLE:
        g_pg.cull_enable = param ? 1 : 0;
        return 1;

    case NV097_SET_ALPHA_TEST_ENABLE:
        g_pg.alpha_test = param ? 1 : 0;
        return 1;

    case NV097_SET_DEPTH_FUNC:
        g_pg.depth_func = param;
        return 1;

    case NV097_SET_DEPTH_MASK:
        g_pg.depth_mask = param ? 1 : 0;
        return 1;

    case NV097_SET_ALPHA_FUNC:
        g_pg.alpha_func = param;
        return 1;

    case NV097_SET_ALPHA_REF:
        g_pg.alpha_ref = param;
        return 1;

    case NV097_SET_FOG_MODE:
        g_pg.fog_mode = param;
        return 1;
    case NV097_SET_FOG_GEN_MODE:
        g_pg.fog_gen = param;
        return 1;
    case NV097_SET_FOG_ENABLE:
        g_pg.fog_enable = param ? 1 : 0;
        return 1;
    case NV097_SET_FOG_COLOR:
        g_pg.fog_color = param;
        return 1;
    case NV097_SET_FOG_PARAMS: case NV097_SET_FOG_PARAMS + 4: case NV097_SET_FOG_PARAMS + 8:
        g_pg.fog_param[(method - NV097_SET_FOG_PARAMS) / 4] = u2f(param);
        return 1;
    case NV097_SET_COMBINER_ALPHA_ICW ... NV097_SET_COMBINER_ALPHA_ICW + 0x1C:
        g_pg.comb_alpha_icw[(method - NV097_SET_COMBINER_ALPHA_ICW) / 4] = param;
        return 1;
    case NV097_SET_COMBINER_ALPHA_OCW ... NV097_SET_COMBINER_ALPHA_OCW + 0x1C:
        g_pg.comb_alpha_ocw[(method - NV097_SET_COMBINER_ALPHA_OCW) / 4] = param;
        return 1;
    case NV097_SET_COMBINER_COLOR_ICW ... NV097_SET_COMBINER_COLOR_ICW + 0x1C:
        g_pg.comb_color_icw[(method - NV097_SET_COMBINER_COLOR_ICW) / 4] = param;
        return 1;
    case NV097_SET_COMBINER_COLOR_OCW ... NV097_SET_COMBINER_COLOR_OCW + 0x1C:
        g_pg.comb_color_ocw[(method - NV097_SET_COMBINER_COLOR_OCW) / 4] = param;
        return 1;
    case NV097_SET_COMBINER_FACTOR0 ... NV097_SET_COMBINER_FACTOR0 + 0x1C:
        g_pg.comb_factor0[(method - NV097_SET_COMBINER_FACTOR0) / 4] = param;
        return 1;
    case NV097_SET_COMBINER_FACTOR1 ... NV097_SET_COMBINER_FACTOR1 + 0x1C:
        g_pg.comb_factor1[(method - NV097_SET_COMBINER_FACTOR1) / 4] = param;
        return 1;
    case NV097_SET_CONTROL0:
        /* Z_FORMAT (bit 12): float depth; Z_PERSPECTIVE_ENABLE (bit 16):
         * the depth test uses w (a w-buffer) instead of z. */
        {
            static int told = 0;
            if ((!g_pg.control0_seen || g_pg.control0 != param) && told < 16) {
                told++;
                fprintf(stderr, "[PGRAPH-D3D11] CONTROL0 %08X (z %s, %s) at present %u%c", param,
                        (param >> 12) & 1 ? "float" : "fixed",
                        (param >> 16) & 1 ? "w-buffer" : "z-buffer", d3d8_PresentSeq(), 10);
            }
        }
        g_pg.control0 = param;
        g_pg.control0_seen = 1;
        return 1;
    case NV097_SET_ZMIN_MAX_CONTROL:
        if (!g_pg.zmin_max_seen || g_pg.zmin_max_control != param)
            fprintf(stderr, "[PGRAPH-D3D11] ZMIN_MAX_CONTROL %08X (z %s)%c", param,
                    ((param >> 4) & 0xF) ? "clamp" : "cull", 10);
        g_pg.zmin_max_control = param;
        g_pg.zmin_max_seen = 1;
        return 1;
    case NV097_SET_COMBINER_CONTROL:
        g_pg.comb_control = param;
        return 1;
    case NV097_SET_SHADER_STAGE_PROGRAM:
        g_pg.shader_stage_program = param;
        return 1;
    case NV097_SET_DOT_RGBMAPPING:
        g_pg.dot_rgbmapping = param;
        return 1;
    case NV097_SET_SHADER_OTHER_STAGE_INPUT:
        g_pg.shader_other_stage_input = param;
        return 1;
    case NV097_SET_SPECULAR_FOG_FACTOR: case NV097_SET_SPECULAR_FOG_FACTOR + 4:
        g_pg.specular_fog_factor[(method - NV097_SET_SPECULAR_FOG_FACTOR) / 4] = param;
        return 1;
    case NV097_SET_COMBINER_SPECULAR_FOG_CW0:
        g_pg.spec_fog_cw0 = param;
        return 1;
    case NV097_SET_COMBINER_SPECULAR_FOG_CW1:
        g_pg.spec_fog_cw1 = param;
        return 1;

    case NV097_SET_COLOR_MASK:
        g_pg.color_mask = param;
        return 1;

    case NV097_SET_SHADE_MODE:
        /* 1=flat, 2=gouraud — we always use gouraud */
        return 1;

    /* ── Viewport ── */
    case NV097_SET_VIEWPORT_OFFSET:
    case NV097_SET_VIEWPORT_OFFSET + 4:
    case NV097_SET_VIEWPORT_OFFSET + 8:
    case NV097_SET_VIEWPORT_OFFSET + 12:
    {
        int idx = (method - NV097_SET_VIEWPORT_OFFSET) / 4;
        g_pg.vp_offset[idx] = u2f(param);
        /* The hardware keeps the viewport in transform-constant memory
         * (XFCTX_VPOFF = c[0x3B], D3D's c[-37]); the screen-space tail the
         * Xbox D3D runtime appends to every vertex program reads it there. */
        vc_set(&g_pg.vconst[0x3B][idx], param);
        return 1;
    }

    case NV097_SET_VIEWPORT_SCALE:
    case NV097_SET_VIEWPORT_SCALE + 4:
    case NV097_SET_VIEWPORT_SCALE + 8:
    case NV097_SET_VIEWPORT_SCALE + 12:
    {
        int idx = (method - NV097_SET_VIEWPORT_SCALE) / 4;
        g_pg.vp_scale[idx] = u2f(param);
        vc_set(&g_pg.vconst[0x3A][idx], param);   /* XFCTX_VPSCL, D3D's c[-38] */
        return 1;
    }

    /* Fixed-function matrices also live in transform-constant memory, at the
     * XFCTX slots xemu's nv2a_regs.h lists: composite c[0..3], projection
     * c[4..7], model-view n at c[8 + 8n], its inverse at c[12 + 8n]. */
    case NV097_SET_COMPOSITE_MATRIX ... NV097_SET_COMPOSITE_MATRIX + 0x3C: {
        uint32_t slot = (method - NV097_SET_COMPOSITE_MATRIX) / 4;
        vc_set(&g_pg.vconst[0x00 + slot / 4][slot % 4], param);
        return 1;
    }
    case NV097_SET_PROJECTION_MATRIX ... NV097_SET_PROJECTION_MATRIX + 0x3C: {
        uint32_t slot = (method - NV097_SET_PROJECTION_MATRIX) / 4;
        vc_set(&g_pg.vconst[0x04 + slot / 4][slot % 4], param);
        return 1;
    }
    case NV097_SET_MODEL_VIEW_MATRIX ... NV097_SET_MODEL_VIEW_MATRIX + 0xFC: {
        uint32_t slot = (method - NV097_SET_MODEL_VIEW_MATRIX) / 4;
        vc_set(&g_pg.vconst[0x08 + (slot / 16) * 8 + (slot % 16) / 4][slot % 4], param);
        return 1;
    }
    case NV097_SET_INVERSE_MODEL_VIEW_MATRIX ... NV097_SET_INVERSE_MODEL_VIEW_MATRIX + 0xFC: {
        uint32_t slot = (method - NV097_SET_INVERSE_MODEL_VIEW_MATRIX) / 4;
        vc_set(&g_pg.vconst[0x0C + (slot / 16) * 8 + (slot % 16) / 4][slot % 4], param);
        return 1;
    }

    case NV097_SET_SURFACE_CLIP_HORIZONTAL:
        g_pg.surface_clip_h = param;
        return 1;

    case NV097_SET_SURFACE_CLIP_VERTICAL:
        g_pg.surface_clip_v = param;
        return 1;

    /* ── Texture state tracking (4 stages, 0x40 stride) ── */
    case NV097_SET_TEXTURE_OFFSET:
    case NV097_SET_TEXTURE_OFFSET + 0x40:
    case NV097_SET_TEXTURE_OFFSET + 0x80:
    case NV097_SET_TEXTURE_OFFSET + 0xC0:
    {
        int stage = (method - NV097_SET_TEXTURE_OFFSET) / 0x40;
        g_pg.tex[stage].offset = param;
        return 1;
    }
    case NV097_SET_TEXTURE_FORMAT:
    case NV097_SET_TEXTURE_FORMAT + 0x40:
    case NV097_SET_TEXTURE_FORMAT + 0x80:
    case NV097_SET_TEXTURE_FORMAT + 0xC0:
    {
        int stage = (method - NV097_SET_TEXTURE_FORMAT) / 0x40;
        g_pg.tex[stage].format = param;
        return 1;
    }
    case NV097_SET_TEXTURE_CONTROL1:
    case NV097_SET_TEXTURE_CONTROL1 + 0x40:
    case NV097_SET_TEXTURE_CONTROL1 + 0x80:
    case NV097_SET_TEXTURE_CONTROL1 + 0xC0:
    {
        int stage = (method - NV097_SET_TEXTURE_CONTROL1) / 0x40;
        g_pg.tex[stage].control1 = param;
        return 1;
    }
    case NV097_SET_TEXTURE_IMAGE_RECT:
    case NV097_SET_TEXTURE_IMAGE_RECT + 0x40:
    case NV097_SET_TEXTURE_IMAGE_RECT + 0x80:
    case NV097_SET_TEXTURE_IMAGE_RECT + 0xC0:
    {
        int stage = (method - NV097_SET_TEXTURE_IMAGE_RECT) / 0x40;
        g_pg.tex[stage].image_rect = param;
        return 1;
    }
    case NV097_SET_TEXTURE_FILTER:
    case NV097_SET_TEXTURE_FILTER + 0x40:
    case NV097_SET_TEXTURE_FILTER + 0x80:
    case NV097_SET_TEXTURE_FILTER + 0xC0:
        g_pg.tex[(method - NV097_SET_TEXTURE_FILTER) / 0x40].filter = param;
        return 1;
    case NV097_SET_TEXTURE_ADDRESS:
    case NV097_SET_TEXTURE_ADDRESS + 0x40:
    case NV097_SET_TEXTURE_ADDRESS + 0x80:
    case NV097_SET_TEXTURE_ADDRESS + 0xC0:
        g_pg.tex[(method - NV097_SET_TEXTURE_ADDRESS) / 0x40].address = param;
        return 1;
    case NV097_SET_TEXTURE_CONTROL0:
    case NV097_SET_TEXTURE_CONTROL0 + 0x40:
    case NV097_SET_TEXTURE_CONTROL0 + 0x80:
    case NV097_SET_TEXTURE_CONTROL0 + 0xC0:
    {
        int stage = (method - NV097_SET_TEXTURE_CONTROL0) / 0x40;
        g_pg.tex[stage].control0 = param;
        g_pg.tex[stage].enabled = (param >> 30) & 1;
        return 1;
    }

    /* SET_TEXTURE_SET_BUMP_ENV_MAT / _SCALE / _OFFSET: kept per
     * stage for BUMPENVMAP(_LUM); stage 0 has none on the hardware. */
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x40:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x44:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x48:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x4C:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x50:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x54:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x80:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x84:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x88:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x8C:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x90:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0x94:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0xC0:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0xC4:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0xC8:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0xCC:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0xD0:
    case NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 0xD4:
    {
        uint32_t r = method - NV097_SET_TEXTURE_SET_BUMP_ENV_MAT;
        g_pg.tex[r / 0x40].bump[(r % 0x40) / 4] = param;
        return 1;
    }

    /* Counted, never acted on (see nop_note). */
    case NV097_NO_OPERATION:
        nop_note(param);
        return 1;

    default:
        /* Check if it's in a known range we can safely ignore */
        if ((method >= 0x0B80 && method < 0x0C00) ||  /* Transform program */
            (method >= 0x0E00 && method < 0x1000) ||  /* Transform constants */
            (method >= 0x1680 && method < 0x1720) ||  /* Vertex attrib misc */
            (method >= 0x17A0 && method < 0x17C0) ||  /* Vertex array reserved */
            (method >= 0x1B00 && method < 0x1C00) ||  /* Texture registers */
            (method >= 0x1D60 && method < 0x1EA0) ||  /* Combiners */
            method == 0x0180 ||                        /* SET_OBJECT */
            method == 0x0394 ||                        /* TRANSFORM_EXECUTION_MODE */
            method == 0x0398 ||                        /* TRANSFORM_PROGRAM_CXT_WRITE_EN */
            method == 0x039C ||                        /* TRANSFORM_PROGRAM_LOAD */
            method == 0x01E0 ||                        /* SHADER_STAGE_PROGRAM */
            method == 0x0108 || method == 0x010C ||    /* FLIP_READ/WRITE */
            method == 0x0110 || method == 0x0114 ||    /* FLIP_MODULO/INCREMENT */
            method == 0x0118)                          /* FLIP_STALL */
        {
            return 1;  /* Silently handled (ignored but acknowledged) */
        }

        /* XBOX_NV2A_IGNLOG=1 histograms which methods are being dropped, so
         * the ones that matter can be picked out of the volume instead of
         * guessed at.  Printed at exit by pgraph_d3d11_report_ignored(). */
        if (method < 0x2000) {
            g_ignored_hist[method >> 2]++;
        }
        g_pg.stats.methods_ignored++;
        return 0;  /* Truly unhandled */
    }
}

void pgraph_d3d11_flush(void)
{
    if (g_pg.in_draw) {
        submit_draw();
        g_pg.in_draw = 0;
    }
    g_pg.stats.frames++;
}

void pgraph_d3d11_set_chyron_scroll(uint32_t pixels)
{
    g_pg.chyron_scroll_offset = (float)pixels;
}

void pgraph_d3d11_get_stats(PgraphD3D11Stats *out)
{
    if (out) *out = g_pg.stats;
}

/* Draws translated so far, read from another thread (the freeze watchdog,
 * port crashreport.c): it only looks for a change. */
uint32_t pgraph_d3d11_draw_count(void)
{
    return *(volatile uint32_t *)&g_pg.stats.draw_calls;
}

/* Present the frame.
 *
 * SSX never emits NV097_FLIP_STALL or NV097_FLIP_INCREMENT_WRITE -- the
 * push-buffer histogram has neither, across 386 distinct methods. It flips the
 * way the hardware does: by moving the CRTC scanout base, i.e. a write to
 * NV_PCRTC_START. pcrtc_write() calls this whenever that base actually changes.
 *
 * Until now nothing called Present at all, so every draw the translator issued
 * accumulated in a back buffer that was never shown.
 */
void pgraph_d3d11_present(uint32_t crtc_start)
{
    IDirect3DDevice8 *dev = xbox_GetD3DDevice();
    static uint32_t frames = 0;

    if (!dev)
        return;

    /* Close the scene the draw paths opened. BeginScene/EndScene are bookkeeping
     * in our shim, but keeping them paired means a stricter backend still works. */
    dev->lpVtbl->EndScene(dev);
    dev->lpVtbl->Present(dev, NULL, NULL, NULL, NULL);

    frames++;
    if (frames <= 4 || (frames % 120) == 0) {
        fprintf(stderr, "[PGRAPH-D3D11] present #%u (CRTC start=0x%08X): "
                "%u draws, %u vertices so far\n",
                frames, crtc_start, g_pg.stats.draw_calls,
                g_pg.stats.vertices_submitted);
        fflush(stderr);
    }
}

/* Draw a known-good quad, for the XBOX_TEST_QUAD diagnostic.
 *
 * Everything about the title's own draws has checked out -- a full-screen
 * 640x480 screen-space quad, opaque white, depth off, cull none, solid fill,
 * a 640x480 viewport, a bound RTV and a compiled VS/PS pair -- and the back
 * buffer still reads 0x000000. This draws geometry that cannot be wrong
 * through the same device, so a black result indicts the device path and a
 * magenta one indicts the data feeding it.
 */
void pgraph_d3d11_test_quad(void)
{
    IDirect3DDevice8 *dev = xbox_GetD3DDevice();
    OutputVertex q[4];
    int i;

    if (!dev)
        return;

    for (i = 0; i < 4; i++) {
        q[i].x     = (i & 1) ? 600.0f : 40.0f;
        q[i].y     = (i & 2) ? 440.0f : 40.0f;
        q[i].z     = 0.0f;
        q[i].rhw   = 1.0f;
        q[i].color = 0xFFFF00FFu;   /* opaque magenta */
        q[i].u     = 0.0f;
        q[i].v     = 0.0f;
    }

    apply_draw_state(dev);
    dev->lpVtbl->BeginScene(dev);
    dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, q, sizeof(OutputVertex));
    dev->lpVtbl->EndScene(dev);
}

/* True while the title is flipping render surfaces (one seen in the last
 * 250 ms): presents then belong to the flips, not to clears or timers --
 * video frames included (each flips the surface it was written
 * into; they needed timed presents before). */
int pgraph_d3d11_flipping(void)
{
    return g_pg.flip_mode && GetTickCount64() - g_pg.last_flip_ms < 250;
}

/* Draws translated since the last present (XBOX_FLIP_LOG timelines). */
unsigned pgraph_d3d11_draws_pending(void)
{
    return g_pg.draws_since_present;
}

int pgraph_d3d11_take_frame_complete(void)
{
    int v = g_pg.frame_complete;
    g_pg.frame_complete = 0;
    return v;
}

/* ---------------------------------------------------------------------------
 * Guest framebuffer presentation.
 *
 * The title's video player does not draw through the push buffer at all: it
 * calls the Xbox D3D8 that is statically linked into the XBE, locks the back
 * buffer, and writes decoded MPEG pixels straight into guest video memory
 * (measured: pBits 0xF3BA0000 / 0xF3CCC000 alternating, pitch 0x0A00, a 576-
 * wide region at x=0x20, y=0x10). On real hardware the GPU scans that memory
 * out. Here the host swap chain is a separate D3D11 surface, so those pixels
 * had nowhere to go and the intro video could never appear no matter how well
 * it decoded.
 *
 * This lifts the guest framebuffer into a texture and draws it as a full-screen
 * quad through the same device the translator uses -- the path proven to work,
 * since the loading-screen text renders through it.
 *
 * XBOX_GUEST_FB=<hex VA> enables it. The address is explicit for now because
 * nothing in the push buffer announces the scanout base: the NV2A PCRTC start
 * register reads back zero, so there is no register to key off yet.
 * ------------------------------------------------------------------------ */
void d3d8_SetGuestFramebuffer(const void *src, unsigned pitch,
                              unsigned w, unsigned h);
void d3d8_SetGuestFramebufferAlt(const void *alt);
uint32_t g_guest_fb_alt_va = 0;

void pgraph_d3d11_present_guest_fb(uint32_t va, uint32_t pitch,
                                   uint32_t w, uint32_t h)
{
    const uint8_t *src;

    if (!w || !h)
        return;
    src = va_ptr(va, pitch * h);
    if (!src) {
        static int told = 0;
        if (!told) {
            told = 1;
            fprintf(stderr, "  [FB] guest framebuffer 0x%08X (%ux%u pitch %u) "
                    "is outside guest RAM -- not presenting\n", va, w, h, pitch);
            fflush(stderr);
        }
        return;
    }
    d3d8_SetGuestFramebuffer(src, pitch, w, h);
    /* Register the other half of the flip too, when one was given. */
    if (g_guest_fb_alt_va) {
        const uint8_t *alt = va_ptr(g_guest_fb_alt_va, pitch * h);
        if (alt) d3d8_SetGuestFramebufferAlt(alt);
    }
}

/* Cumulative counters for XBOX_PERF (read at Present). */
void pgraph_d3d11_perf_counts(unsigned *draws, unsigned *methods, unsigned *verts)
{
    *draws = (unsigned)g_pg.stats.draw_calls;
    *methods = (unsigned)g_pg.stats.methods_handled;
    *verts = (unsigned)g_pg.stats.vertices_submitted;
}

/* Images presented by the translator (XBOX_PERF method profile). */
unsigned pgraph_d3d11_frame_count(void) { return g_pg.frame_no; }
