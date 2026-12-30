/*
 * NV2A register combiners -> HLSL.
 *
 * The title's 3D scenes are shaded by the NV2A pixel pipeline: up to four
 * texture-shader stages (SET_SHADER_STAGE_PROGRAM) feeding up to eight
 * general register-combiner stages and the final combiner. The frontend's ice
 * cave is bump mapped -- stage 0 dots a normal map with a light vector packed
 * into oD0 -- so drawing oD0 as a colour painted it green and pink.
 *
 * This is a port of xemu's hw/xbox/nv2a/pgraph/glsl/psh.c (LGPL, espes and
 * the xemu project) from GLSL to HLSL, driven by the push-buffer registers.
 *
 * Modified by OpenTricky, last on 2026-12-26.
 */
#ifndef NV2A_PSH_H
#define NV2A_PSH_H

#include <stdint.h>

typedef struct {
    uint32_t combiner_control;       /* 0x1E60: stages 7:0, flags 15:8 */
    uint32_t shader_stage_program;   /* 0x1E70: 5 bits per texture stage */
    uint32_t other_stage_input;      /* 0x1E78: dot mappings + input textures */
    uint32_t final0, final1;         /* SPECULAR_FOG_CW0 / CW1 */
    uint32_t rgb_in[8], rgb_out[8], alpha_in[8], alpha_out[8];
    uint8_t  tex_enabled[4];
    uint8_t  tex_dim[4];             /* 2 or 3 */
    uint8_t  tex_cube[4];
    uint8_t  tex_rect[4];            /* linear image: texel-unit coordinates */
    uint8_t  alphakill[4];
    uint8_t  alpha_test;
    uint8_t  alpha_func;             /* 0 NEVER .. 7 ALWAYS (GL enum - 0x200) */
    uint8_t  simple;                 /* XBOX_NV2A_PSH=0: t0 * v0, the old look */
    uint8_t  show;                   /* XBOX_NV2A_PSH_SHOW: 1+ index into show_regs (diagnostic) ; NV2A_PSH_DISPLAY, added: the display over a
                                      * picture that leaves without the title's ramp, drawn at the ramp's slope */
    uint8_t  window_clip;            /* 0 off, 1 inclusive, 2 exclusive (SET_WINDOW_CLIP_*) */
    uint8_t  flat;                   /* 1: return c0[8] (overlay of a substituted draw, debug views) */
    uint8_t  alpha_t0z;              /* 1: alpha = oT0.z (blend overlay of a substituted draw) */
    uint8_t  relief_off;             /* 0..100: how much of the dot3 normal-map relief is removed (XBOX_SNOW_RELIEF) */
    uint8_t  relief_show;            /* XBOX_SNOW_RELIEF_SHOW (diagnostic): 1 colour, 2 colour x lightmap, 3 normal map, 4 lightmap,
                                      * 5 relief weight, 6 view depth, 7 lit colour before its clamp (halved) */
    /* XBOX_SNOW_LOOK (the terrain's dot3 program only; all 0 = the original
     * shader, unchanged): 1 mixed, 2 PS2-like. */
    uint8_t  snow_look;
    uint8_t  snow_relief;            /* relief kept near the camera, percent (0 in PS2-like) */
    uint8_t  snow_expo;              /* exposure: slope above the pivot, percent */
    uint8_t  snow_pivot;             /* below it (percent of white) the lit snow is left as it was */
    uint8_t  snow_knee;              /* tone shoulder start, percent of white */
    uint16_t snow_fade[2];           /* view depth (w) where the relief starts to fade / is gone */
    /* XBOX_LIGHTMAP_FILTER (the terrain program only, and only when its t1 is
     * a bilinear 128 x 128 atlas): 0 the title's bilinear read, 1 bounded
     * Catmull-Rom, 2 cubic B-spline, 5 B-spline from texel loads (diagnostic).
     * Placed in the struct's tail padding, so
     * 0 hashes as before (same shader keys). */
    uint8_t  lm_filter;
    /* The Time Challenge ghost (d3d8_ghost_ps; 0 otherwise, in the struct's
     * tail padding: other shaders keep their key). Bits 0-1 the mode, 2-7
     * the opacity o in 63rds: 1 alpha x o, 2 alpha = 1 - o x (1 - alpha),
     * 3 as 1 and what is behind its depth pre-pass (t12) dropped. */
    uint8_t  ghost;
} Nv2aPshState;

/* Pixel-shader constant buffer; matches the cbuffer the generator emits. */
typedef struct {
    float c0[9][4];                  /* COMBINER_FACTOR0[i]; [8] final combiner */
    float c1[9][4];                  /* COMBINER_FACTOR1[i]; [8] final combiner */
    float fog_color[4];
    float tex_size[4][4];            /* texel size of each stage, for rect textures */
    float alpha_ref[4];              /* x: 0..255 */
    float clip_region[8][4];         /* window-clip rectangles: xmin, ymin, xmax, ymax (exclusive) */
} Nv2aPshConsts;

#define NV2A_PSH_DISPLAY 0x80
/* Added to `show` too: the ground (the terrain's program only) lit by its light pages in another way:
 * (picture / 2 - the page's colour) x the page's alpha, 128 = 1. */
#define NV2A_PSH_GROUND1 0x40

uint64_t nv2a_psh_key(const Nv2aPshState *st);
/* Writes HLSL for `st` into buf; returns its length, or -1 if it did not fit. */
int nv2a_psh_generate(const Nv2aPshState *st, char *buf, int size);

#endif
