/* Texture mods (port/src/customtextures.c): textures of the game that the
 * pump replaces with a picture of the host's when it uploads them.
 *
 * A texture is matched by its key: FNV-1a 64 of its level-0 bytes as the
 * game holds them (hdtex_key, nv2a_hdtex.h; the texture tool writes the keys
 * of the pictures a package replaces into its texture.json). The picture
 * (BGRA, any size: an HD picture stays HD) becomes a host texture with its
 * own mip chain the first time the texture is uploaded.
 *
 * The game thread adds and drops pictures (by owner: one package each) and
 * then commits; the pump drops its texture cache once after a commit, so
 * textures already on screen (the rider on the outfit screen) are uploaded
 * again and pick up the change. Unused: nothing is hashed and nothing is
 * looked up. */
#ifndef NV2A_MODTEX_H
#define NV2A_MODTEX_H

#include <stdint.h>
#include "../d3d/d3d8_xbox.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Game thread. A picture of owner `owner` (w x h BGRA, straight alpha;
 * copied) shown in place of the game's texture of key `key`, of size gw x gh
 * (0 x 0: any size). Several keys can show one picture: pass pic = the value
 * an earlier call returned (bgra NULL). Returns the picture's number, -1 when
 * out of memory. Takes effect at modtex_commit. */
int modtex_put(uint32_t owner, uint64_t key, uint32_t gw, uint32_t gh,
               int pic, const uint8_t *bgra, int w, int h);
/* Game thread: every picture of `owner` is dropped (at modtex_commit). */
void modtex_drop(uint32_t owner);
/* Game thread: the changes so far are shown from the next pump round. */
void modtex_commit(void);

/* Pump: called at the start of each round; 1 when the textures changed since
 * the last call (the caller then drops its texture cache). */
int modtex_tick(void);
/* Pump: 1 when a texture of this size may be replaced (cheap: called for
 * every texture uploaded). */
int modtex_wants(uint32_t w, uint32_t h);
/* Pump: the host texture for the game texture of this key and size, with a
 * reference for the caller; NULL when it is not replaced. */
IDirect3DTexture8 *modtex_lookup(uint64_t key, uint32_t w, uint32_t h);

#ifdef __cplusplus
}
#endif
#endif
