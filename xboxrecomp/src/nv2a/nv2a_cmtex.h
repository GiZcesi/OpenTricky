/* Custom map pictures (port/src/custommaps.c): textures of the game's that
 * the pump replaces with a picture of the host's when it uploads them.
 *
 * The game draws Select Venue's custom maps list and the venue screen's
 * preview with textures it made itself; their pixels never reach the screen
 * as such. Each one is either
 *   - tagged: every texel of a texture custommaps.c makes is one 32-bit
 *     value (CMTEX_TAG(id)), which the game's copy and swizzle keep as it is;
 *     or
 *   - at an address: the venue screen's video texture while a custom map is
 *     chosen there.
 * When such a texture is uploaded, the host texture of its picture (BGRA,
 * any size, resampled to the texture's own size) is used in its place. */
#ifndef NV2A_CMTEX_H
#define NV2A_CMTEX_H

#include <stdint.h>
#include "../d3d/d3d8_xbox.h"

#define CMTEX_TAG(id) (0xC3A50000u | ((uint32_t)(id) & 0xFFFFu))   /* as a little-endian texel: B=id lo, G=id hi, R=A5, A=C3 */

#ifdef __cplusplus
extern "C" {
#endif

/* Game thread: the picture of `id` (w x h BGRA, straight alpha), copied. */
void cmtex_set_picture(uint32_t id, const uint8_t *bgra, int w, int h);
/* Game thread: textures at these guest addresses (level 0) show picture `id`;
 * n = 0 clears. At most 4. */
void cmtex_set_addresses(const uint32_t *addr, int n, uint32_t id);

/* Pump: the host texture for a texture being uploaded (its NV2A offset, its
 * level-0 bytes, size), with a reference for the caller; NULL when it is not
 * one of these. */
IDirect3DTexture8 *cmtex_lookup(uint32_t offset, const uint8_t *level0, uint32_t n0, uint32_t w, uint32_t h);

#ifdef __cplusplus
}
#endif
#endif
