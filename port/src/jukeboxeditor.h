/*
 * jukeboxeditor -- the Jukebox Editor (custom music): an entry of the main
 * menu's Options between "Sound" and "Configure Controller", opening a
 * screen of its own in the Options frame -- the music packs one at a time
 * (L1 / R1), their songs in a TITLE / ARTIST / GENRE table with a tick each,
 * Square to preview, Triangle for in order or random. It writes
 * custom_music_choices.json, which custom music reads (custommusic.h).
 *
 * Design: Custom Music Support/design/jukebox-editor-*.png.
 */
#ifndef JUKEBOXEDITOR_H
#define JUKEBOXEDITOR_H

/* The hooks into the Options menu, for recomp_lookup_manual(). */
void (*jukeboxeditor_lookup(unsigned int xbox_va))(void);

/* Our texts for the language-file lookup (hook_loc_0014FEC0 in custommaps.c):
 * the guest UTF-16 text for string id `id`, or 0 when it is not ours. */
unsigned int jukeboxeditor_text(unsigned int id);

/* Asked first by the screens' per-frame update (hook_update_00085D50 in
 * custommaps.c): 1 when the editor took the frame (the menu must not run). */
int jukeboxeditor_update(unsigned int state);

/* Asked first by the text widgets' draw (hook_tdraw_000A68B0 in
 * custommaps.c): 1 when the widget was the editor's to draw or to hide. */
int jukeboxeditor_draw(unsigned int widget);

/* From the screens' prompt hooks in custommaps.c (thiscall mask; `mask_at`
 * is the mask argument on the guest stack, changed in place):
 * hook_mkprompts_00086170 -- the Options menu makes two more prompt rows;
 * hook_prompts_00085000  -- the editor's prompts show while it is open. */
void jukeboxeditor_mkprompts(unsigned int self, unsigned int mask_at);
void jukeboxeditor_prompts(unsigned int self, unsigned int mask_at);

#endif
