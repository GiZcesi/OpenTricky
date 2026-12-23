/* nv2a_hudfont.h -- the game's letters, drawn sharp at any resolution (HD HUD, nv2a_hdtex.c).
 *
 * The title writes everything with two fonts, title.ffn (the race's timer, score and points, the menus' titles) and
 * menu.ffn (the tricks' names, the menus' texts): atlases of 256 and 128 texels, whose letters blur on a modern screen. Here are their letters' outlines
 * (nv2a_hudfont_data.h), drawn once into an atlas with the title's own layout, HUDFONT_SCALE times as large: same cells,
 * same letters at the same place in them, so the title writes with it as with its own. Every sign of the two is there.
 *
 * Pure: no Windows, no Direct3D (port/tests/hudfont_test.c). */
#ifndef NV2A_HUDFONT_H
#define NV2A_HUDFONT_H

#include <stddef.h>
#include <stdint.h>

enum { HUDFONT_TITLE = 1, HUDFONT_MENU = 2 };

/* A HUD at 100% draws its largest digit, the place, at 10.8 pixels a texel on a 2160-line image, the rest at 2 to 6. */
#ifndef HUDFONT_SCALE
#define HUDFONT_SCALE 8u
#endif

/* The font's letters into `a`, its atlas (w x h texels) at `s` pixels a texel, one byte of coverage a pixel, all zero
 * before. Returns the letters drawn, 0 when the atlas is too small or the memory short. */
int hudfont_draw(int font, uint8_t *a, uint32_t w, uint32_t h, uint32_t s);
/* The atlas as a texture: `levels` BC3 levels (white, alpha = coverage), each half of the one before, level 0 s times the
 * title's w x h. bits[i] points into the block returned (*total bytes, to free), NULL on failure. */
uint8_t *hudfont_atlas(int font, uint32_t w, uint32_t h, uint32_t s, uint32_t levels,
                       const void **bits, size_t *total);

/* One level, w x h (multiples of 4), in BC3 blocks: 16 bytes each, white, the alpha at most a tenth of the block's range away. */
void hudfont_bc3(const uint8_t *a, uint32_t w, uint32_t h, uint8_t *out);

#endif
