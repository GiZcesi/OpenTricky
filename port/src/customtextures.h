/* customtextures -- texture mods made with tools/customtextures (the texture
 * tool): mods\skins, mods\boards and mods\ui beside the executable.
 *
 * A package is a folder mods\<skins|boards|ui|packs>\<package>\ with
 *   texture.json   title, author, description, version, and its items: each
 *                  an outfit, a board or UI pictures (type, rider, outfit or
 *                  board, the name to show for it), and per bank of the game
 *                  it changes ("target") its file here and the pictures it
 *                  replaces: their index and the keys of the game's pictures
 *                  (tools/customtextures/lib/package.py has the format)
 *   <bank>.xsh     the game's banks with the new pictures (DXT1/3/5, 32-bit)
 *   preview.png    (not used by the game)
 * A pack (all of a rider's boards, or outfits, boards and UI together) is one
 * package with many items.
 *
 * The game's textures are replaced as they are sent to the GPU, matched by
 * key (nv2a_modtex.h): nothing on the disc changes.
 *   - ui packages are used whenever they are installed;
 *   - a skin is chosen for a rider's outfit with R3 on the outfit screen, a
 *     board for a rider's board with R3 on the board screen. The list shows
 *     "Original" and the packages made for that outfit or board; moving
 *     through it shows each on the rider at once, select keeps it, previous
 *     (or R3) puts the earlier choice back. Choices are kept in
 *     custom_texture_choices.json beside the saves. The chosen package's
 *     name for that outfit or board takes the place of the game's own at
 *     the top of the screen.
 *   - a skin item may also name a character "model" instead of (or as well
 *     as) pictures: "model": "mmm" (or { "character": "mmm" }) puts one of
 *     the game's own character models on the rider -- for now the riders'
 *     and Mix Master Mike's ("mmm"; his suit and head pictures come with
 *     him). "rider": "any" with "outfit": 0 offers an item on every outfit
 *     of every rider. Chosen like any skin, and "Original" takes it off;
 *   - "model" can also name model files of the package: { "body": "x.mxf",
 *     "head": "y.mxf" } on a skin, { "board": "z.mxf" } on a board (the
 *     game's .mxf format, RefPack or not). They are added to
 *     data\char\mdlxbx.big / brdxbx.big as the game opens them (nothing on
 *     the disc changes) and loaded in place of the rider's own for that
 *     outfit / board.
 * No package: nothing is hooked and nothing is looked up. */
#ifndef CUSTOMTEXTURES_H
#define CUSTOMTEXTURES_H

#include <stdint.h>

/* Finds the packages and uses the ui ones and the choices saved. Call once,
 * before the title starts. */
void customtextures_init(void);
/* The packages found (0: none, nothing to hook). */
int customtextures_count(void);

/* From the hooks of custommaps.c (r3menu.h), for every screen: */
/* 1 when `self` is the outfit or board screen. */
int customtextures_screen(uint32_t self);
/* Its per-frame update: 1 when the frame was the list's (the screen's own
 * update must not run). */
int customtextures_update(uint32_t self);
/* The prompts it is making (once) / showing: the mask is at guest address
 * `mask_at`; the R3 row is added to it when there is something to choose. */
void customtextures_mkprompts(uint32_t self, uint32_t mask_at);
void customtextures_prompts(uint32_t self, uint32_t mask_at);
/* A text widget's draw: 1 when the list was drawn in its place. */
int customtextures_draw(uint32_t widget);
/* 0x106C70, a rider put together (the outfit screen's and the race's):
 * the chosen character model, if any (hooked from custommaps_lookup). */
void hook_charload_00106C70(void);
/* 0x1073D0, a load put on its rider (the log). */
void hook_apply_001073D0(void);
/* 0x107200, a race's rider put together (models from the packages). */
void hook_raceload_00107200(void);
/* 0x7FA00, a front-end rider's update: a waiting model change reloaded where models load. */
void hook_feride_0007FA00(void);
/* 0x12A200, a model stream deleted: the menus' kept. */
void hook_streamdel_0012A200(void);
/* 0x87B20 / 0x88CC0, the outfit / board screens deleted: model changes load again. */
void hook_outfitdel_00087B20(void);
void hook_boarddel_00088CC0(void);

#endif
