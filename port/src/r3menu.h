/* r3menu -- the R3 list of custommaps.c (Select Venue's custom maps), shared
 * with the texture mods' lists on the outfit and board screens
 * (customtextures.c). Implemented in custommaps.c, which owns the hooks the
 * lists live in (the screens' per-frame update, their prompts, the text
 * widget's draw and the language-file lookup). */
#ifndef R3MENU_H
#define R3MENU_H

#include <stdint.h>
#include <windows.h>

#define R3MENU_SCREEN_PROMPTS 0x200Au   /* a screen's own: select, previous, options */
#define R3MENU_LIST_PROMPTS   0x000Au   /* while a list is open: select, previous */
#define R3MENU_PROMPT_BIT     0x4000u   /* the row that shows the R3 prompt */

/* R3, A, B, up, down: from every controller and the keyboard, through the
 * player's bindings. */
typedef struct { int l3, a, b, up, down; } R3Keys;

void r3menu_poll(R3Keys *k);
/* Up / down: 1 once on the press, then repeated while held. */
int r3menu_repeat(int held, int *was, ULONGLONG *next);
/* The sound of the game's lists when the selection moves (the screen's list, state + 0x34). */
void r3menu_move_sound(uint32_t self);
/* The guest scratch buffer (allocated on first use), 0 if none. */
uint32_t r3menu_gbuf(void);
/* The width of guest string `str` in text widget `w`'s font, -1 if unknown. */
float r3menu_text_width(uint32_t w, uint32_t str);
/* The screen's R3 prompt row gets `text` (at most 19 letters) and the R3
 * glyph; 0 when the screen has no such row. Call when its prompts are shown. */
int r3menu_prompt(uint32_t self, const char *text);
/* A single-line text widget's text (vtable +0xA8): it keeps the pointer, a
 * guest string that must stay alive while it is shown. */
void r3menu_set_text(uint32_t w, uint32_t str);
/* Shows the screen's prompts of `mask` (R3MENU_SCREEN_PROMPTS, or
 * R3MENU_LIST_PROMPTS while a list is open). */
void r3menu_show_prompts(uint32_t self, uint32_t mask);
/* The screen's prompt row `bit` gets glyph `shape` (a shape of the menus'
 * set) and the text of string id `id`; 0 when the screen has no such row. */
int r3menu_set_prompt(uint32_t self, uint32_t bit, uint32_t shape, uint32_t id);
/* The text widget of the screen's prompt row `bit` (e.g. 0x2, "select"), 0 if none. */
uint32_t r3menu_prompt_text(uint32_t self, uint32_t bit);
/* Draws the list in place of text widget `w` (from its draw): n rows,
 * title(i, ctx) each, the one at `cursor` gold, at most rows_max at once
 * from *top (kept in view), centred on x = cx; foot1 / foot2 (or NULL)
 * smaller at the bottom of the panel. */
void r3menu_draw(uint32_t w, int n, const char *(*title)(int i, void *ctx), void *ctx,
                 int cursor, int *top, int rows_max, float cx, const char *foot1, const char *foot2);

#endif
