/*
 * jukeboxeditor -- the Jukebox Editor: an entry of the main menu's Options
 * and a screen of its own, in the game's own style. See jukeboxeditor.h.
 *
 * The Options menu (state class vtable 0x199918, "f3stopt", 0xC4 bytes,
 * constructor 0x9D850) builds its five entries in 0xA3260 (vtable +0x2C).
 * Each entry has three widgets:
 *   - its name, a text widget in the menu's list (state +0x34), whose +4 is
 *     the entry's number -- the list draws and focuses these, in list order;
 *   - its panel's heading group (state +0x7C + 12 * entry);
 *   - its panel (state +0x78 + 12 * entry).
 * The language-file string id of entry n is at state +0x74 + 12 * n.
 *
 * Choosing a name calls 0x9EB80 (vtable +0x68) with the name widget: when
 * no panel is open (state +0x70 == -1) it opens panel number name+4.
 *
 * The help line under the frame is set on each focus change by 0x9EF70, from
 * a table of the five entries' string ids at 0x1BA040.
 *
 * A sixth name, "Jukebox Editor", is built exactly like the game's five and
 * placed right after "Sound", with its own help line. Choosing it opens the
 * editor (below) instead of a panel of the game's.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "recomp/recomp_types.h"
#include "controls.h"
#include "custommusic.h"
#include "jukeboxeditor.h"
#include "musicpacks.h"
#include "r3menu.h"

uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);   /* kernel: guest heap */

void sub_000A3260(void);   /* Options menu: build (thiscall, no arguments) */
void sub_0009EB80(void);   /* Options menu: an entry chosen (thiscall, name widget) */
void sub_00150D70(void);   /* allocate (cdecl: allocation name, size, flags) */
void sub_00150DB0(void);   /* fill memory (cdecl: address, value, size) */
void sub_000A6840(void);   /* text widget constructor (thiscall: owner, parent, font) */
void sub_000A3990(void);   /* a container's child by number (thiscall: number) */
void sub_000A39E0(void);   /* append to a container (thiscall: child) */
void sub_000A1E90(void);   /* Options menu: focus moved (thiscall: old widget, new widget) */
void sub_000A67E0(void);   /* a text widget's string id (thiscall: id) */
void sub_000C2610(void);   /* a font: draw 8-bit text (thiscall: text, scale, x, y) */
void sub_000C2940(void);   /* a font: measure 8-bit text (thiscall: text, int box[4], scale) */
void sub_000F4380(void);   /* a shape: draw (thiscall: x, y, w, h, flags; 2 = upside down) */

/* The Options menu state. */
#define OPTIONS_OPEN_PANEL    0x70u    /* the open panel's number, -1 for none */
#define OPTIONS_LIST          0x34u    /* the list widget holding the names */
#define OPTIONS_HELP          0x44u    /* the help line under the frame */

/* Widgets. */
#define WIDGET_NUMBER         0x04u    /* the entry's number */
#define WIDGET_CHILDREN       0xF8u    /* a container's list of children */
#define CHILDREN_TAIL         0x1Cu    /* ...its last child */
#define NODE_PREVIOUS         0x08u
#define NODE_NEXT             0x0Cu
#define TEXT_SCALE            0xF8u    /* a text widget's scale */

/* The game's addresses. */
#define FRONTEND              0x1E3C7Cu  /* pointer to the front end */
#define FRONTEND_FONT         0x5Cu      /* ...its menu font */
#define NAME_ALLOCATION       0x199A9Cu  /* "f3stopname" */
#define NAME_SIZE             0x110u
#define MENU_TEXT_SCALE       0x197BB8u  /* the scale the game gives the names */

/* Our entry. */
#define JUKEBOX_ENTRY         5          /* after the game's 0..4 */
#define ID_JUKEBOX_NAME       0x7F10u    /* "Jukebox Editor" */
#define ID_JUKEBOX_HELP       0x7F11u    /* its help line */
#define ID_EDITOR_HELP        0x7F12u    /* the editor's help line */
#define ID_PREVIEW_PROMPT     0x7F13u    /* Square: "preview" / "stop preview" */
#define ID_ORDER_PROMPT       0x7F14u    /* Triangle: "randomize" / "play in-order" */

/* The screens' prompts (custommaps.c has the details): rows of the table at
 * 0x1B9D00, one bit each. The Options menu's own are select and previous;
 * while the editor is open it also shows rows 15 and 16 (bits 0x4000 and
 * 0x8000, which Options never uses), with our texts and glyphs. */
#define OPTIONS_VTABLE        0x199918u
#define PREVIEW_PROMPT_BIT    0x4000u
#define ORDER_PROMPT_BIT      0x8000u
#define SELECT_PROMPT_BIT     0x0002u    /* "select": its font is the songs' */
#define SHAPE_SQUARE          0x40u      /* the menus' X button glyph: Square in the PS2 styles */
#define SHAPE_SQUARE_X        31.0f      /* ...its place in the atlas (nv2a_btnicons.c) */
#define SHAPE_TRIANGLE_X      5.0f       /* the Y button's glyph, just left of it: Triangle */
#define SHAPE_TRIANGLE        174u       /* our shape for it (custommaps.c uses 150-154, the editor 170-173) */
#define PROMPT_TEXT_CHARS     24u

static uint32_t s_options;             /* the Options menu state, while it is built */
static uint32_t s_our_name;            /* the "Jukebox Editor" name widget */
#define OPTIONS_N_NAMES 5
static uint32_t s_names[OPTIONS_N_NAMES];  /* the game's five names */
static int s_open;                     /* the editor is showing */

static void open_editor(uint32_t state);
static void set_help(uint32_t state, uint32_t id);

static uint32_t s_name_text;           /* "Jukebox Editor" in UTF-16, guest memory */
static uint32_t s_help_text;           /* its help line in UTF-16, guest memory */
static uint32_t s_editor_help_text;    /* the editor's help line in UTF-16, guest memory */
static uint32_t s_preview_prompt;      /* the Square prompt's text, UTF-16, rewritten in place */
static uint32_t s_order_prompt;         /* the Triangle prompt's text, UTF-16, rewritten in place */
static uint32_t s_options_mask = 0x000Au;   /* the Options menu's own prompts (select, previous) */

/* ---- Calling the game ------------------------------------------------------ */

/* A guest function by address: our hook if there is one, else the game's. */
static recomp_func_t guest_function(uint32_t address)
{
    recomp_func_t fn = recomp_lookup_manual(address);
    return fn ? fn : recomp_lookup(address);
}

/* Calls fn with `count` stack arguments (and `self` in ecx for thiscall);
 * returns eax. The registers are as they were afterwards. */
static uint32_t guest_call(recomp_func_t fn, uint32_t self, int count, const uint32_t *arguments)
{
    uint32_t saved_eax = g_eax, saved_ecx = g_ecx, saved_edx = g_edx, saved_esp = g_esp;
    uint32_t result;
    int i;

    if (!fn) return 0;
    for (i = count - 1; i >= 0; i--) {
        g_esp -= 4;
        MEM32(g_esp) = arguments[i];
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;                  /* the return address the call takes off */
    g_ecx = self;
    fn();
    result = g_eax;
    g_esp = saved_esp;
    g_eax = saved_eax;
    g_ecx = saved_ecx;
    g_edx = saved_edx;
    return result;
}

/* A widget's virtual method `offset` with one argument. */
static void widget_call(uint32_t widget, uint32_t offset, uint32_t argument)
{
    if (widget < 0x10000u || MEM32(widget) < 0x10000u) return;
    guest_call(guest_function(MEM32(MEM32(widget) + offset)), widget, 1, &argument);
}

/* Guest memory holding a colour (four floats, given as their bits so they
 * are exactly the game's), for the widgets' colour methods. */
static uint32_t colour(uint32_t a, uint32_t r, uint32_t g, uint32_t b)
{
    static uint32_t buffer;
    if (!buffer) buffer = xbox_HeapAlloc(16, 16);
    if (!buffer) return 0;
    MEM32(buffer) = a;
    MEM32(buffer + 4u) = r;
    MEM32(buffer + 8u) = g;
    MEM32(buffer + 12u) = b;
    return buffer;
}

#define FLOAT_ONE 0x3F800000u

/* ---- Our text -------------------------------------------------------------- */

static uint32_t utf16_text(const char *text)
{
    size_t length = strlen(text), i;
    uint32_t guest = xbox_HeapAlloc((uint32_t)(length + 1) * 2u, 16);
    if (!guest) return 0;
    for (i = 0; i <= length; i++) MEM16(guest + (uint32_t)i * 2u) = (uint16_t)(unsigned char)text[i];
    return guest;
}

unsigned int jukeboxeditor_text(unsigned int id)
{
    if (id == ID_JUKEBOX_NAME) {
        if (!s_name_text) s_name_text = utf16_text("Jukebox Editor");
        return s_name_text;
    }
    if (id == ID_JUKEBOX_HELP) {
        if (!s_help_text)
            s_help_text = utf16_text("Modify in-game music tracks and assign them to playlists.");
        return s_help_text;
    }
    if (id == ID_EDITOR_HELP) {
        if (!s_editor_help_text)
            s_editor_help_text = utf16_text("Add custom soundtracks/music packs to a custom playlist "
                                            "to enhance your in-game rider experience.");
        return s_editor_help_text;
    }
    if (id == ID_PREVIEW_PROMPT || id == ID_ORDER_PROMPT) {
        if (!s_preview_prompt) s_preview_prompt = xbox_HeapAlloc(PROMPT_TEXT_CHARS * 2u, 16);
        if (!s_order_prompt) s_order_prompt = xbox_HeapAlloc(PROMPT_TEXT_CHARS * 2u, 16);
        return id == ID_PREVIEW_PROMPT ? s_preview_prompt : s_order_prompt;
    }
    return 0;
}

/* Rewrites a prompt's text (at most PROMPT_TEXT_CHARS - 1 letters). */
static void set_prompt_text(uint32_t id, const char *text)
{
    uint32_t guest = jukeboxeditor_text(id), i;
    if (!guest) return;
    for (i = 0; text[i] && i < PROMPT_TEXT_CHARS - 1u; i++) MEM16(guest + 2u * i) = (uint16_t)(uint8_t)text[i];
    MEM16(guest + 2u * i) = 0;
}

/* ---- The entry ------------------------------------------------------------- */

/* Builds the "Jukebox Editor" name exactly as 0xA3310 builds the game's. */
static uint32_t build_name(uint32_t state, uint32_t list)
{
    uint32_t arguments[3], name;

    arguments[0] = NAME_ALLOCATION; arguments[1] = NAME_SIZE; arguments[2] = 0;
    name = guest_call(sub_00150D70, 0, 3, arguments);
    if (!name) return 0;
    arguments[0] = name; arguments[1] = 0xDEADC0DEu; arguments[2] = NAME_SIZE;
    guest_call(sub_00150DB0, 0, 3, arguments);

    arguments[0] = state;
    arguments[1] = list;
    arguments[2] = MEM32(MEM32(FRONTEND) + FRONTEND_FONT);
    name = guest_call(sub_000A6840, name, 3, arguments);
    if (!name) return 0;

    MEM32(name + TEXT_SCALE) = MEM32(MENU_TEXT_SCALE);
    widget_call(name, 0xA0u, ID_JUKEBOX_NAME);                          /* its text */
    widget_call(name, 0x80u, colour(FLOAT_ONE, 0x3F73F7CFu, 0x3F3A9FBEu, 0x3DD91687u)); /* focused: gold */
    widget_call(name, 0x84u, colour(FLOAT_ONE, FLOAT_ONE, FLOAT_ONE, FLOAT_ONE));
    widget_call(name, 0x24u, colour(FLOAT_ONE, FLOAT_ONE, FLOAT_ONE, FLOAT_ONE));
    MEM32(name + WIDGET_NUMBER) = JUKEBOX_ENTRY;
    return name;
}

/* Puts `child` in the list right after `after` (0xA39E0 appends after the
 * list's last child, so it is pointed at `after` for the call). */
static void insert_after(uint32_t list, uint32_t after, uint32_t child)
{
    uint32_t children = list + WIDGET_CHILDREN;
    uint32_t last = MEM32(children + CHILDREN_TAIL);
    uint32_t next;

    MEM32(children + CHILDREN_TAIL) = after;
    guest_call(sub_000A39E0, children, 1, &child);
    if (last != after) MEM32(children + CHILDREN_TAIL) = last;

    next = MEM32(child + NODE_NEXT);   /* 0xA39E0 leaves the next child's back link */
    if (next >= 0x10000u && MEM32(next + NODE_PREVIOUS) != next)
        MEM32(next + NODE_PREVIOUS) = child;
}

void hook_options_build_000A3260(void);
void hook_options_build_000A3260(void)
{
    uint32_t state = g_ecx, list, sound, name;
    uint32_t number = 0;

    sub_000A3260();

    if (state < 0x10000u) return;
    list = MEM32(state + OPTIONS_LIST);
    if (list < 0x10000u) return;
    sound = guest_call(sub_000A3990, list + WIDGET_CHILDREN, 1, &number);
    name = build_name(state, list);
    if (!name || !sound) {
        fprintf(stderr, "[JUKEBOX] Options menu: could not add the entry\n");
        return;
    }
    insert_after(list, sound, name);
    s_options = state;
    s_our_name = name;
    s_open = 0;
    for (number = 0; number < OPTIONS_N_NAMES; number++)
        s_names[number] = guest_call(sub_000A3990, list + WIDGET_CHILDREN, 1, &number);

    /* The list placed its names when they were added; place them again
     * now that ours is among them (list vtable +0x9C). */
    fprintf(stderr, "[JUKEBOX] list layout %d, rows %d\n",
            (int)MEM32(list + 0x170u), (int)MEM32(list + 0x180u));
    guest_call(guest_function(MEM32(MEM32(list) + 0x9Cu)), list, 0, NULL);

    fprintf(stderr, "[JUKEBOX] Options menu: \"Jukebox Editor\" added (%08X after %08X)\n",
            name, sound);
}

/* The help line follows the focus: 0x9EF70 (called from the focus change)
 * reads it from a table of five, so ours would get "Buddy" (string 0). Ours
 * is put in straight after, in the same frame. */
void hook_options_focus_000A1E90(void);
void hook_options_focus_000A1E90(void)
{
    uint32_t state = g_ecx, focused = MEM32(g_esp + 8u);

    sub_000A1E90();

    if (state < 0x10000u || focused < 0x10000u) return;
    if (MEM32(state + OPTIONS_OPEN_PANEL) != 0xFFFFFFFFu) return;
    if (MEM32(focused + WIDGET_NUMBER) != JUKEBOX_ENTRY) return;
    set_help(state, ID_JUKEBOX_HELP);
}

/* The help line under the frame gets string `id` (0xA67E0, then laid out). */
static void set_help(uint32_t state, uint32_t id)
{
    uint32_t help = MEM32(state + OPTIONS_HELP);
    if (help < 0x10000u) return;
    guest_call(sub_000A67E0, help, 1, &id);
    guest_call(guest_function(MEM32(MEM32(help) + 0x9Cu)), help, 0, NULL);
}

void hook_options_choose_0009EB80(void);
void hook_options_choose_0009EB80(void)
{
    uint32_t state = g_ecx, name = MEM32(g_esp + 4u);

    if (state >= 0x10000u && name >= 0x10000u
        && MEM32(state + OPTIONS_OPEN_PANEL) == 0xFFFFFFFFu
        && MEM32(name + WIDGET_NUMBER) == JUKEBOX_ENTRY) {
        open_editor(state);
        g_esp += 8;                    /* thiscall, one argument: ret 4 */
        return;
    }
    sub_0009EB80();
}

/* ==== The editor ============================================================
 *
 * Opened by choosing "Jukebox Editor". It is drawn by our name widget's own
 * draw (the text widget draw 0xA68B0, hooked in custommaps.c, asks
 * jukeboxeditor_draw first), in place of the menu's names, inside the
 * Options frame. While it is open the Options menu's per-frame update
 * (0x85D50, hooked in custommaps.c, asks jukeboxeditor_update first) does
 * not run, so the menu does not see the pad.
 *
 * Pages, L1 / R1 (or left / right): "SSX Tricky" -- the game's own songs --
 * then one per music pack. On a page: the pack's name (gold when the cursor
 * is on it), then its songs as TITLE / ARTIST / GENRE rows, each with a
 * tick. X on a song ticks it; X on the pack's name turns the whole pack on
 * or off and keeps its songs' ticks. Square plays the song (again: stops
 * it), the game's own songs too (from jukebox.big); Triangle switches the
 * playlist between playing in order and at random. Circle goes back to the list and saves:
 * with a pack ticked, the ticked songs of the ticked pages ("SSX Tricky"
 * included) are the playlist from the next race on (custommusic.h).
 *
 * Coordinates are the menus' 640 x 480, and everything stays inside x 24 to
 * 616: the part of the frame every aspect ratio shows (4:3 shows 0 to 640,
 * wider screens show more), so the editor looks the same in 4:3 and 16:9.
 * The proportions are the design's (design/jukebox-editor-*.png); text too
 * long for its column is made smaller to fit it.
 *
 * Layers: what is drawn at one layer of the 2D renderer shows in the
 * opposite order (the first drawn is in front), so the table's own pieces
 * (row stripes, header bar, button boxes) are drawn at the name's layer and
 * never overlap; text, ticks, arrows and the scroll bar go one layer either
 * side of it, as r3menu_draw does, and show over them. */

#define ED_TITLE_Y        60.0f    /* "Jukebox Editor" */
#define ED_PACK_Y         99.0f    /* the pack's name, L1 and R1 */
#define ED_LEFT           24.0f    /* everything is inside ED_LEFT .. ED_RIGHT */
#define ED_RIGHT         616.0f
#define ED_L1_X          ED_LEFT
#define ED_BUTTON_W       22.0f
#define ED_R1_X          (ED_RIGHT - ED_BUTTON_W)
#define ED_TABLE_X0      ED_LEFT
#define ED_TITLE_X1      198.0f    /* the columns: title | artist | genre */
#define ED_ARTIST_X0     202.0f
#define ED_ARTIST_X1     427.0f
#define ED_GENRE_X0      431.0f
#define ED_TABLE_X1      588.0f
#define ED_HEADER_Y0     130.0f
#define ED_HEADER_Y1     144.0f
#define ED_ROWS_Y0       151.0f    /* the first row's top */
#define ED_ROW_PITCH      20.0f    /* every row the same height, down to the frame's edge */
#define ED_ROWS           11       /* rows in view */
#define ED_TABLE_Y1      (ED_ROWS_Y0 + ED_ROW_PITCH * ED_ROWS)
#define ED_TICK_SIZE      12.0f
#define ED_TICK_X        (ED_TABLE_X1 - 4.0f - ED_TICK_SIZE)
/* The labels' font (the songs) draws its letters' middle this far below
 * the y it is given, per unit of scale (measured on screen: 7.8 at 0.7). */
#define ROW_TEXT_MIDDLE   11.1f
#define ED_ARROW_SIZE     20.0f
#define ED_BAR_X         (ED_RIGHT - ED_ARROW_SIZE)   /* the scroll bar: its arrows' left edge */
#define ED_TRACK_W         6.0f

/* Shapes of the front end's shape set we define for ourselves (custommaps.c
 * uses 150..154; 0..107 are the game's). */
#define ED_SHAPE_SOLID   170u
#define ED_SHAPE_ARROW   171u
#define ED_SHAPE_TRACK   172u
#define ED_SHAPE_THUMB   173u

#define FRONTEND_RENDERER 0x720u   /* [front end + 0x720]: the 2D renderer */
#define FRONTEND_SHAPES   0x724u   /* [front end + 0x724]: the shape set */
#define DRAW_COLOUR       0x1BAF70u  /* A, R, G, B floats: the colour shapes and text are drawn in */

#define GBUF_SIZE         1024u
#define GBUF_TEXT         0u       /* one line of 8-bit text */
#define GBUF_BOX          512u     /* 4 ints: a text's measure */

typedef struct {
    const char *title, *artist, *genre;
} EdSong;

typedef struct { int up, down, left, right, a, b, x, y, l1, r1; } EdKeys;

static struct {
    uint32_t gbuf;                 /* guest text and scratch */
    int page;                      /* 0: SSX Tricky, 1..: pack page - 1 */
    int cursor;                    /* -1: the pack's name, 0..: a song */
    int top;                       /* first song row in view */
    int pages;                     /* SSX Tricky, then the packs */
    int previewing;                /* a song is being previewed */
    int block;                     /* wait for every button to be let go */
    EdKeys prev;
    int up_was, down_was;
    ULONGLONG up_next, down_next;
} ed;

static float to_float(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t to_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }


/* ---- The songs of a page ---- */

/* Page 0 is "SSX Tricky" (the game's own songs), page n the pack n - 1
 * (custommusic.h keeps the songs and their ticks). */
static int page_songs(int page)
{
    const MusicPack *pack = custommusic_page(page);
    return pack ? pack->ntracks : 0;
}

static EdSong page_song(int page, int i)
{
    const MusicTrack *t = &custommusic_page(page)->tracks[i];
    EdSong song;
    song.title = t->title;
    song.artist = t->artist;
    song.genre = t->genre ? t->genre : "";
    return song;
}

/* A page's heading: "Artist - Album" when every song has the same artist
 * and the songs name their album, else the pack's name. */
static void page_heading(int page, char *out, size_t size)
{
    const MusicPack *pack = custommusic_page(page);
    int i;
    if (!pack) { out[0] = 0; return; }
    snprintf(out, size, "%s", pack->name);
    if (pack->ntracks <= 0 || !pack->tracks[0].artist[0] || !pack->tracks[0].album || !pack->tracks[0].album[0])
        return;
    for (i = 1; i < pack->ntracks; i++)
        if (strcmp(pack->tracks[i].artist, pack->tracks[0].artist) != 0) return;
    snprintf(out, size, "%s - %s", pack->tracks[0].artist, pack->tracks[0].album);
}

static int pack_ticked(int page) { return custommusic_page_ticked(page); }
static void toggle_pack(int page) { custommusic_tick_page(page, !custommusic_page_ticked(page)); }
static int song_ticked(int page, int song) { return custommusic_song_ticked(page, song); }
static void toggle_song(int page, int song) { custommusic_tick_song(page, song, !custommusic_song_ticked(page, song)); }

/* ---- Opening and closing ---- */

/* The pad and the keyboard, through the player's bindings: X is Cross (A),
 * Circle is B, Square is X, Triangle is Y, L1 is White, R1 is Black (the
 * PS2 layout). */
static void poll_keys(EdKeys *k)
{
    ControlsPad p;
    DWORD port;
    memset(k, 0, sizeof *k);
    for (port = 0; port < 5; port++) {
        memset(&p, 0, sizeof p);
        if (port < 4) { if (!controls_read_pad(port, &p)) continue; }
        else controls_read_keyboard(&p);
        k->up    |= (p.buttons & 0x1) != 0 || p.ly > 16000;
        k->down  |= (p.buttons & 0x2) != 0 || p.ly < -16000;
        k->left  |= (p.buttons & 0x4) != 0 || p.lx < -16000;
        k->right |= (p.buttons & 0x8) != 0 || p.lx > 16000;
        k->a  |= p.analog[0] > 30;
        k->b  |= p.analog[1] > 30;
        k->x  |= p.analog[2] > 30;
        k->y  |= p.analog[3] > 30;
        k->r1 |= p.analog[4] > 30;
        k->l1 |= p.analog[5] > 30;
    }
}

/* The prompts while the editor is open: select, previous, then ours. */
static void show_prompts(uint32_t state)
{
    r3menu_show_prompts(state, s_options_mask);   /* jukeboxeditor_prompts adds ours */
}

static void open_editor(uint32_t state)
{
    EdKeys k;
    if (!ed.gbuf) ed.gbuf = xbox_HeapAlloc(GBUF_SIZE, 16);
    if (!ed.gbuf) return;
    s_open = 1;
    ed.pages = custommusic_page_count();
    if (ed.pages < 1) { s_open = 0; return; }
    ed.page = 0;
    ed.cursor = page_songs(0) > 0 ? 0 : -1;
    ed.top = 0;
    ed.previewing = 0;
    poll_keys(&k);                     /* the X that opened it is not a press */
    ed.prev = k;
    ed.up_was = ed.down_was = 1;
    set_help(state, ID_EDITOR_HELP);
    show_prompts(state);
    fprintf(stderr, "[JUKEBOX] editor opened: %d pages (%d of the game's songs)\n", ed.pages, page_songs(0));
}

static void close_editor(uint32_t state)
{
    if (ed.previewing) custommusic_preview(-1, -1);
    ed.previewing = 0;
    s_open = 0;
    ed.block = 1;
    custommusic_save_choices();
    set_help(state, ID_JUKEBOX_HELP);
    show_prompts(state);
    fprintf(stderr, "[JUKEBOX] editor closed\n");
}

/* Square: the song under the cursor plays, or stops if it is playing. */
static void toggle_preview(uint32_t state)
{
    if (ed.cursor < 0) return;
    if (custommusic_preview_playing(ed.page, ed.cursor)) custommusic_preview(-1, -1);
    else custommusic_preview(ed.page, ed.cursor);
    ed.previewing = custommusic_preview_playing(-1, -1);
    show_prompts(state);
}

/* The prompt rows the Options menu makes (thiscall mask, from its first
 * frame, through custommaps.c's hook): rows 15 and 16 too, for the editor. */
void jukeboxeditor_mkprompts(unsigned int self, unsigned int mask_at)
{
    if (self < 0x10000u || MEM32(self) != OPTIONS_VTABLE) return;
    MEM32(mask_at) |= PREVIEW_PROMPT_BIT | ORDER_PROMPT_BIT;
}

/* The Triangle glyph: the Square glyph's shape, moved to the glyph left of
 * it in the same atlas. */
static void define_triangle(void)
{
    uint32_t fe = MEM32(FRONTEND), shapes, from, to, i;
    float shift = (SHAPE_SQUARE_X - SHAPE_TRIANGLE_X) / 256.0f;
    if (fe < 0x10000u || (shapes = MEM32(fe + FRONTEND_SHAPES)) < 0x10000u) return;
    from = shapes + 8u + SHAPE_SQUARE * 0x1Cu;
    to = shapes + 8u + SHAPE_TRIANGLE * 0x1Cu;
    for (i = 0; i < 0x1Cu; i += 4u) MEM32(to + i) = MEM32(from + i);
    MEM32(to + 0x10u) = to_bits(to_float(MEM32(from + 0x10u)) - shift);   /* u0 */
    MEM32(to + 0x14u) = to_bits(to_float(MEM32(from + 0x14u)) - shift);   /* u1 */
}

/* The prompts shown (through custommaps.c's hook): while the editor is open,
 * select and previous get "preview" (Square) and "play in-order" /
 * "randomize" (Triangle) under them; otherwise the menu's own mask is noted. */
void jukeboxeditor_prompts(unsigned int self, unsigned int mask_at)
{
    uint32_t mask;
    if (self < 0x10000u || self != s_options) return;
    mask = MEM32(mask_at) & ~(PREVIEW_PROMPT_BIT | ORDER_PROMPT_BIT);
    if (!s_open) {
        s_options_mask = mask;
        MEM32(mask_at) = mask;
        return;
    }
    set_prompt_text(ID_PREVIEW_PROMPT, ed.previewing ? "stop preview" : "preview");
    set_prompt_text(ID_ORDER_PROMPT, custommusic_shuffle() ? "randomize" : "play in-order");
    define_triangle();
    if (r3menu_set_prompt(self, PREVIEW_PROMPT_BIT, SHAPE_SQUARE, ID_PREVIEW_PROMPT)) mask |= PREVIEW_PROMPT_BIT;
    if (r3menu_set_prompt(self, ORDER_PROMPT_BIT, SHAPE_TRIANGLE, ID_ORDER_PROMPT)) mask |= ORDER_PROMPT_BIT;
    {
        static int s_logged;
        if (!s_logged) {
            s_logged = 1;
            fprintf(stderr, "[JUKEBOX] prompts 0x%X (the menu's own 0x%X)\n", mask, s_options_mask);
        }
    }
    MEM32(mask_at) = mask;
}

/* ---- Input ---- */

static void move_page(int step)
{
    ed.page = (ed.page + step + ed.pages) % ed.pages;
    ed.cursor = page_songs(ed.page) > 0 ? 0 : -1;
    ed.top = 0;
}

int jukeboxeditor_update(unsigned int state)
{
    EdKeys k, was;
    int n;

    if (state != s_options || state < 0x10000u) return 0;
    if (!s_open && !ed.block) return 0;

    poll_keys(&k);
    was = ed.prev;
    ed.prev = k;

    if (ed.block) {                    /* the Circle that closed it, still held */
        if (k.a || k.b || k.x || k.y) return 1;
        ed.block = 0;
        return 0;
    }

    n = page_songs(ed.page);
    if (r3menu_repeat(k.up, &ed.up_was, &ed.up_next)) {
        if (ed.cursor > -1) { ed.cursor--; r3menu_move_sound(state); }
    } else if (r3menu_repeat(k.down, &ed.down_was, &ed.down_next)) {
        if (ed.cursor < n - 1) { ed.cursor++; r3menu_move_sound(state); }
    }
    if ((k.l1 && !was.l1) || (k.left && !was.left)) { move_page(-1); r3menu_move_sound(state); }
    if ((k.r1 && !was.r1) || (k.right && !was.right)) { move_page(1); r3menu_move_sound(state); }

    if (k.a && !was.a) {
        if (ed.cursor < 0) toggle_pack(ed.page);
        else toggle_song(ed.page, ed.cursor);
    }
    if (k.x && !was.x) toggle_preview(state);
    if (k.y && !was.y) {
        custommusic_set_shuffle(!custommusic_shuffle());
        show_prompts(state);
    }
    if (ed.previewing && !custommusic_preview_playing(-1, -1)) {   /* it played to its end */
        custommusic_preview(-1, -1);
        ed.previewing = 0;
        show_prompts(state);
    }
    if (k.b && !was.b) close_editor(state);
    return 1;
}

/* ---- Drawing ---- */

static void draw_colour(float a, float r, float g, float b)
{
    MEM32(DRAW_COLOUR) = to_bits(a);
    MEM32(DRAW_COLOUR + 4u) = to_bits(r);
    MEM32(DRAW_COLOUR + 8u) = to_bits(g);
    MEM32(DRAW_COLOUR + 12u) = to_bits(b);
}

static void define_shape(uint32_t shapes, uint32_t n, uint32_t texture,
                         float u0, float v0, float u1, float v1)
{
    uint32_t r = shapes + 8u + n * 0x1Cu;
    MEM32(r) = texture;
    MEM32(r + 4u) = to_bits(u1 - u0);
    MEM32(r + 8u) = to_bits(v1 - v0);
    MEM32(r + 0xCu) = to_bits(v0 / 256.0f);
    MEM32(r + 0x10u) = to_bits(u0 / 256.0f);
    MEM32(r + 0x14u) = to_bits(u1 / 256.0f);
    MEM32(r + 0x18u) = to_bits(v1 / 256.0f);
}

static void draw_shape(uint32_t shapes, uint32_t n, float x, float y, float w, float h, uint32_t flags)
{
    uint32_t a[5];
    a[0] = to_bits(x); a[1] = to_bits(y); a[2] = to_bits(w); a[3] = to_bits(h); a[4] = flags;
    guest_call(sub_000F4380, shapes + 8u + n * 0x1Cu, 5, a);
}

static void fill(uint32_t shapes, float x0, float y0, float x1, float y1)
{
    draw_shape(shapes, ED_SHAPE_SOLID, x0, y0, x1 - x0, y1 - y0, 0);
}

/* Text into guest memory: 8-bit (the font has no accents: they are
 * dropped), lower case when asked. */
static void put_text(const char *text, int lower)
{
    static const char latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    const unsigned char *in;
    uint32_t n = 0;
    for (in = (const unsigned char *)text; *in && n < 120u; in++) {
        int c;
        if (*in < 0x80) c = *in;
        else if ((*in & 0xE0) == 0xC0 && in[1]) {
            unsigned code = ((unsigned)(*in & 0x1F) << 6) | (in[1] & 0x3F);
            c = code >= 0xC0 && code <= 0xFF ? latin1[code - 0xC0] : '?';
            in++;
        } else if ((*in & 0xC0) == 0x80) continue;
        else c = '?';
        if (c < 0x20) continue;
        if (lower && c >= 'A' && c <= 'Z') c += 'a' - 'A';
        MEM8(ed.gbuf + GBUF_TEXT + n++) = (uint8_t)c;
    }
    MEM8(ed.gbuf + GBUF_TEXT + n) = 0;
}

static float text_width(uint32_t font, float scale)
{
    uint32_t a[3];
    int32_t l, r;
    a[0] = ed.gbuf + GBUF_TEXT; a[1] = ed.gbuf + GBUF_BOX; a[2] = to_bits(scale);
    MEM32(ed.gbuf + GBUF_BOX) = 0; MEM32(ed.gbuf + GBUF_BOX + 8u) = 0;
    guest_call(sub_000C2940, font, 3, a);
    l = (int32_t)MEM32(ed.gbuf + GBUF_BOX);
    r = (int32_t)MEM32(ed.gbuf + GBUF_BOX + 8u);
    return (r > l && r - l < 4000) ? (float)(r - l) : 0.0f;
}

/* The scale that fits the text in guest memory between x0 and x1 (a little
 * inside them), and its width at that scale. */
static float fit_text(uint32_t font, float scale, float x0, float x1, float *width)
{
    float w = text_width(font, scale);
    if (w > x1 - x0 - 6.0f && w > 0.0f) {
        scale *= (x1 - x0 - 6.0f) / w;
        w = text_width(font, scale);
    }
    *width = w;
    return scale;
}

static void draw_text_at(uint32_t font, float scale, float x, float y)
{
    uint32_t a[4];
    a[0] = ed.gbuf + GBUF_TEXT;
    a[1] = to_bits(scale);
    a[2] = to_bits(x);
    a[3] = to_bits(y);
    guest_call(sub_000C2610, font, 4, a);
}

/* Text centred between x0 and x1 at the top y, made smaller to fit. */
static void draw_text(uint32_t font, float scale, const char *text, int lower,
                      float x0, float x1, float y)
{
    float w, fitted;
    if (font < 0x10000u || !text || !text[0]) return;
    put_text(text, lower);
    fitted = fit_text(font, scale, x0, x1, &w);
    y += (scale - fitted) * 6.0f;              /* keep smaller text where the full size would sit */
    draw_text_at(font, fitted, (x0 + x1) * 0.5f - w * 0.5f, y);
}

/* A song's text (lower case) centred in its cell: between x0 and x1, its
 * letters' middle on `middle`, made smaller to fit. */
static void draw_cell_text(uint32_t font, float scale, const char *text, float x0, float x1, float middle)
{
    float w, fitted;
    if (font < 0x10000u || !text || !text[0]) return;
    put_text(text, 1);
    fitted = fit_text(font, scale, x0, x1, &w);
    draw_text_at(font, fitted, (x0 + x1) * 0.5f - w * 0.5f, middle - ROW_TEXT_MIDDLE * fitted);
}

/* A tick mark, `size` square with its top left at x, y: a short stroke down
 * to the bottom, a long one up to the top right, drawn as small squares. */
static void draw_tick(uint32_t shapes, float x, float y, float size)
{
    static const float k_points[3][2] = { { 0.05f, 0.55f }, { 0.38f, 0.88f }, { 0.95f, 0.12f } };
    float pen = size * 0.2f;                   /* the stroke's thickness */
    int leg;
    for (leg = 0; leg < 2; leg++) {
        float ax = x + k_points[leg][0] * size, ay = y + k_points[leg][1] * size;
        float bx = x + k_points[leg + 1][0] * size, by = y + k_points[leg + 1][1] * size;
        float dx = bx - ax, dy = by - ay;
        int steps = (int)(sqrtf(dx * dx + dy * dy) / (pen * 0.35f)) + 1, i;
        for (i = 0; i <= steps; i++) {
            float px = ax + dx * (float)i / (float)steps, py = ay + dy * (float)i / (float)steps;
            fill(shapes, px - pen * 0.5f, py - pen * 0.5f, px + pen * 0.5f, py + pen * 0.5f);
        }
    }
}

/* The atlas pieces custommaps.c's lists use (the "xbox" page of fe_1, see
 * there): the gold arrow, the scroll bar's track and its moving piece. */
static void define_atlas(uint32_t shapes, uint32_t n, float x, float y, float w, float h)
{
    define_shape(shapes, n, MEM32(shapes + 0x15FCu), x + 0.5f, y + 0.5f, x + w - 0.5f, y + h - 0.5f);
}

static void set_layer(uint32_t renderer, uint32_t layer)
{
    guest_call(guest_function(MEM32(MEM32(renderer) + 0xE8u)), renderer, 1, &layer);
}

static void row_colour(int i)
{
    if (i % 2 == 0) draw_colour(1.0f, 0.20f, 0.20f, 0.20f);
    else draw_colour(1.0f, 0.15f, 0.15f, 0.15f);
}

static void draw_editor(uint32_t name)
{
    uint32_t fe = MEM32(FRONTEND), renderer, shapes, title_font, row_font, help, base, own;
    uint32_t prompt;
    float title_scale, row_scale;
    char heading[256];
    int n, rows, i, layer;

    if (fe < 0x10000u || !ed.gbuf) return;
    renderer = MEM32(fe + FRONTEND_RENDERER);
    shapes = MEM32(fe + FRONTEND_SHAPES);
    if (renderer < 0x10000u || shapes < 0x10000u) return;
    title_font = MEM32(name + 0xF0u);
    title_scale = to_float(MEM32(name + 0xF8u));
    /* The songs: in the font of the menus' white labels (the prompts, the
     * Sound panel's rows), taken from the "select" prompt; else the help
     * line's. */
    prompt = r3menu_prompt_text(s_options, SELECT_PROMPT_BIT);
    help = MEM32(s_options + OPTIONS_HELP);
    row_font = 0;
    row_scale = 0.0f;
    if (prompt) {
        row_font = MEM32(prompt + 0xF0u);
        row_scale = to_float(MEM32(prompt + 0xF8u));
    }
    if ((row_font < 0x10000u || !(row_scale > 0.05f && row_scale < 4.0f)) && help >= 0x10000u) {
        row_font = MEM32(help + 0xF0u);
        row_scale = to_float(MEM32(help + 0xF8u));
    }
    if (row_font < 0x10000u || !(row_scale > 0.05f && row_scale < 4.0f)) {
        row_font = title_font;
        row_scale = title_scale * 0.45f;
    }
    {
        static int s_logged;
        if (!s_logged) {
            s_logged = 1;
            fprintf(stderr, "[JUKEBOX] song rows: font %08X (%s), scale %.3f\n", row_font,
                    prompt ? "the prompts'" : "the help line's", row_scale);
        }
    }

    define_shape(shapes, ED_SHAPE_SOLID, MEM32(shapes + 0x15F4u), 250.5f, 199.5f, 251.5f, 200.5f);
    define_atlas(shapes, ED_SHAPE_ARROW, 226.0f, 130.0f, 15.0f, 15.0f);
    define_atlas(shapes, ED_SHAPE_TRACK, 220.0f, 73.0f, 6.0f, 20.0f);
    define_atlas(shapes, ED_SHAPE_THUMB, 220.0f, 96.0f, 6.0f, 10.0f);

    n = page_songs(ed.page);
    rows = n < ED_ROWS ? n : ED_ROWS;
    if (ed.cursor >= 0 && ed.cursor < ed.top) ed.top = ed.cursor;
    if (ed.cursor >= ed.top + ED_ROWS) ed.top = ed.cursor - ED_ROWS + 1;
    if (ed.top > n - rows) ed.top = n - rows;
    if (ed.top < 0) ed.top = 0;

    base = guest_call(guest_function(MEM32(MEM32(renderer) + 0xECu)), renderer, 0, NULL);
    own = base + MEM32(name + 0x60u);

    /* At the name's layer: the table, in pieces that never overlap. */
    set_layer(renderer, own);
    draw_colour(1.0f, 0.70f, 0.70f, 0.70f);                 /* the header bar */
    fill(shapes, ED_TABLE_X0, ED_HEADER_Y0, ED_TITLE_X1, ED_HEADER_Y1);
    fill(shapes, ED_ARTIST_X0, ED_HEADER_Y0, ED_ARTIST_X1, ED_HEADER_Y1);
    fill(shapes, ED_GENRE_X0, ED_HEADER_Y0, ED_TABLE_X1, ED_HEADER_Y1);
    draw_colour(1.0f, 0.15f, 0.15f, 0.15f);                 /* between the header and the rows */
    fill(shapes, ED_TABLE_X0, ED_HEADER_Y1, ED_TITLE_X1, ED_ROWS_Y0);
    fill(shapes, ED_ARTIST_X0, ED_HEADER_Y1, ED_ARTIST_X1, ED_ROWS_Y0);
    fill(shapes, ED_GENRE_X0, ED_HEADER_Y1, ED_TABLE_X1, ED_ROWS_Y0);
    for (i = 0; i < ED_ROWS; i++) {                          /* the rows, every other one lighter */
        float y0 = ED_ROWS_Y0 + ED_ROW_PITCH * (float)i;
        float y1 = y0 + ED_ROW_PITCH;
        row_colour(i);
        fill(shapes, ED_TABLE_X0, y0, ED_TITLE_X1, y1);
        fill(shapes, ED_ARTIST_X0, y0, ED_ARTIST_X1, y1);
        fill(shapes, ED_GENRE_X0, y0, ED_TABLE_X1, y1);
    }
    draw_colour(1.0f, 0.22f, 0.22f, 0.22f);                 /* the L1 / R1 boxes */
    fill(shapes, ED_L1_X, ED_PACK_Y + 3.0f, ED_L1_X + ED_BUTTON_W, ED_PACK_Y + 16.0f);
    fill(shapes, ED_R1_X, ED_PACK_Y + 3.0f, ED_R1_X + ED_BUTTON_W, ED_PACK_Y + 16.0f);

    /* One layer either side: everything on top of the table. */
    for (layer = 0; layer < 2; layer++) {
        set_layer(renderer, own + (layer ? 0xFFFFFFFFu : 1u));

        draw_colour(1.0f, 1.0f, 1.0f, 1.0f);
        draw_text(title_font, title_scale * 1.1f, "Jukebox Editor", 0, ED_LEFT, ED_RIGHT, ED_TITLE_Y);

        page_heading(ed.page, heading, sizeof heading);
        if (ed.cursor < 0) draw_colour(1.0f, 0.953f, 0.729f, 0.106f);
        else if (pack_ticked(ed.page)) draw_colour(1.0f, 0.80f, 0.62f, 0.12f);
        else draw_colour(1.0f, 0.45f, 0.45f, 0.45f);
        draw_text(title_font, title_scale * 0.7f, heading, 0, ED_L1_X + ED_BUTTON_W + 8.0f,
                  ED_R1_X - 8.0f, ED_PACK_Y);

        draw_colour(1.0f, 0.85f, 0.85f, 0.85f);
        draw_text(row_font, row_scale * 0.8f, "L1", 0, ED_L1_X, ED_L1_X + ED_BUTTON_W, ED_PACK_Y + 4.0f);
        draw_text(row_font, row_scale * 0.8f, "R1", 0, ED_R1_X, ED_R1_X + ED_BUTTON_W, ED_PACK_Y + 4.0f);

        draw_colour(1.0f, 0.0f, 0.0f, 0.0f);                /* the headings */
        draw_text(title_font, title_scale * 0.42f, "TITLE", 0, ED_TABLE_X0, ED_TITLE_X1, ED_HEADER_Y0 + 1.0f);
        draw_text(title_font, title_scale * 0.42f, "ARTIST", 0, ED_ARTIST_X0, ED_ARTIST_X1, ED_HEADER_Y0 + 1.0f);
        draw_text(title_font, title_scale * 0.42f, "GENRE", 0, ED_GENRE_X0, ED_TABLE_X1, ED_HEADER_Y0 + 1.0f);

        for (i = 0; i < rows; i++) {                         /* the songs */
            int k = ed.top + i;
            float y = ED_ROWS_Y0 + ED_ROW_PITCH * (float)i;
            EdSong song = page_song(ed.page, k);
            if (k == ed.cursor) draw_colour(1.0f, 0.953f, 0.729f, 0.106f);
            else if (pack_ticked(ed.page)) draw_colour(1.0f, 0.85f, 0.85f, 0.85f);
            else draw_colour(1.0f, 0.50f, 0.50f, 0.50f);
            {
                float middle = y + ED_ROW_PITCH * 0.5f;
                draw_cell_text(row_font, row_scale, song.title, ED_TABLE_X0, ED_TITLE_X1, middle);
                draw_cell_text(row_font, row_scale, song.artist, ED_ARTIST_X0, ED_ARTIST_X1, middle);
                draw_cell_text(row_font, row_scale, song.genre, ED_GENRE_X0, ED_TICK_X - 2.0f, middle);
            }

            /* The tick: orange when ticked (duller while the page is off),
             * dark grey when not. */
            if (!song_ticked(ed.page, k)) draw_colour(1.0f, 0.32f, 0.32f, 0.32f);
            else if (pack_ticked(ed.page)) draw_colour(1.0f, 1.0f, 0.55f, 0.10f);
            else draw_colour(1.0f, 0.60f, 0.42f, 0.20f);
            draw_tick(shapes, ED_TICK_X, y + (ED_ROW_PITCH - ED_TICK_SIZE) * 0.5f, ED_TICK_SIZE);
        }

        {                                                     /* arrows and scroll bar */
            float ty0 = ED_HEADER_Y0 + ED_ARROW_SIZE + 6.0f, ty1 = ED_TABLE_Y1 - ED_ARROW_SIZE - 6.0f;
            float th = 18.0f, bx = ED_BAR_X + (ED_ARROW_SIZE - ED_TRACK_W) * 0.5f;
            float tt = ty0 + (n > 1 && ed.cursor > 0 ? (ty1 - ty0 - th) * (float)ed.cursor / (float)(n - 1) : 0.0f);
            draw_colour(1.0f, 1.0f, 1.0f, 1.0f);
            draw_shape(shapes, ED_SHAPE_ARROW, ED_BAR_X, ED_HEADER_Y0, ED_ARROW_SIZE, ED_ARROW_SIZE, 0);
            draw_shape(shapes, ED_SHAPE_ARROW, ED_BAR_X, ED_TABLE_Y1 - ED_ARROW_SIZE, ED_ARROW_SIZE, ED_ARROW_SIZE, 2);
            if (tt - ty0 >= 0.5f) draw_shape(shapes, ED_SHAPE_TRACK, bx, ty0, ED_TRACK_W, tt - ty0, 0);
            if (ty1 - tt - th >= 0.5f) draw_shape(shapes, ED_SHAPE_TRACK, bx, tt + th, ED_TRACK_W, ty1 - tt - th, 0);
            draw_shape(shapes, ED_SHAPE_THUMB, bx, tt, ED_TRACK_W, th, 0);
        }
    }
    set_layer(renderer, base);
}

/* Called by every text widget's draw: 1 when it was ours to draw (the
 * editor in place of our name) or to leave out (the menu's other names
 * while the editor shows). */
int jukeboxeditor_draw(unsigned int widget)
{
    int i;
    if (!s_open || !s_options || widget < 0x10000u) return 0;
    if (widget == s_our_name) {
        draw_editor(widget);
        return 1;
    }
    for (i = 0; i < OPTIONS_N_NAMES; i++)
        if (widget == s_names[i]) return 1;
    return 0;
}

void (*jukeboxeditor_lookup(unsigned int xbox_va))(void)
{
    /* all three are reached through the Options menu's vtable */
    if (xbox_va == 0x000A3260u) return hook_options_build_000A3260;     /* indirect only */
    if (xbox_va == 0x0009EB80u) return hook_options_choose_0009EB80;    /* indirect only */
    if (xbox_va == 0x000A1E90u) return hook_options_focus_000A1E90;     /* indirect only */
    return 0;
}
