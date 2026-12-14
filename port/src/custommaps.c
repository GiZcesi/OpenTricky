/*
 * custommaps -- custom maps on the Select Venue screen (fork). See custommaps.h.
 *
 * Select Venue (state class vtable 0x198438, built by 0x89480 when the front
 * end's step [[0x1E3C7C]+0x730]+0xE8 is 4) shows ten venues in a ring:
 * venue i (0..9) is course [0x1961F0 + i] of the course table 0x1B6470
 * (0x1C bytes a course: id, name, NAME, ?, stem, stem, ?). Its pieces:
 *   +0x34          the title list; [+0x120] the venue in view (a text widget,
 *                  [+4] = its venue index)
 *   +0x44          the description (multi-line text, SetText 0xA67E0)
 *   +0x4C + 4*i    venue i's title (single-line text: vtable +0xA8 SetText,
 *                  the pointer is kept, not copied; +0x7C SetEnabled, a
 *                  locked venue is disabled; +0x92 enabled)
 * Its methods (vtable): +0x28 0x987A0 accept (the course chosen goes to
 * [0x1DEC90]), +0x38 0x99530 enter, +0x40 0x995E0 resume, +0x58 0x99600
 * focus change (old, new), +0x44 0x85D50 the per-frame update (input), the
 * base class's. 0x98A40 (state, venue widget) writes a venue's description:
 * its course text when unlocked, the unlock hint when not.
 *
 * Text widget colours (0x7FC50 picks one of four from +0x90 focused and
 * +0x92 enabled): focused 0x94 (gold), focused disabled 0xC4, unfocused
 * 0xA4, unfocused disabled 0xB4 -- four floats each.
 *
 * Course files: at start-up 0xB08A0 copies the course table into a list at
 * [0x1E3C7C]+0x64: u32 count, then per course 0x84 bytes: path[64]
 * ("data/models/<stem>.big", 0xB0830), name[64] (the stem, 0xB0810: the
 * archive's member names "data/models/<stem>.xbd", "<stem>_sky", ...), id.
 * The loader reads the entry of [[0x1E3C7C]+0x72C]+0x10.
 *
 * The stem is used past the archive's own members: the sky is loaded by a
 * course's own name from the table 0x1BA658 ("gari_sky", "megaple_sky", ...,
 * 0xB07C5 -> 0xB0660 "data/models/%s.xbd/.xsh"), and the audio set-up
 * (0x10EDA0, 0x112870) looks the course up by its stem (BASEPATH, BOARD,
 * BANK, CROWD sections). So the course list is never changed: a package's
 * custom.big (built with the stem "custom", converter) is copied once per
 * venue into <package>\cache\<venue stem>.big with its member names renamed
 * ("data/models/custom.xbd" -> "data/models/megaple.xbd", "custom_L.xsh" ->
 * "megapl_L.xsh": the first six letters, as on the disc), the members' bytes
 * unchanged, and on accept the venue's own archive path is redirected to that
 * copy (xbox_file_set_redirect); any other accept, and entering the screen,
 * remove the redirect. Camera, music, sounds, videos and the loading screen
 * are the venue's.
 *
 * Input (R3, A, B, up, down) is read from the controllers and the keyboard
 * through the player's bindings (controls.h); while the selector is open the
 * screen's own update does not run, so the game does not see those presses.
 */
#define COBJMACROS
#include <windows.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "recomp/recomp_types.h"
#include "kernel/xbox_file_hook.h"
#include "controls.h"
#include "custommaps.h"
#include "jukeboxeditor.h"
#include "r3menu.h"
#include "customtextures.h"

BOOL xbox_translate_path(const char *xbox_path, WCHAR *host_path_buf, DWORD buf_size);   /* kernel_path.c */

uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);   /* kernel: guest heap */

#define TEX_NONE 0xFFFFFFFFu      /* "no picture" */

void sub_00085D50(void);
void sub_00099600(void);
void sub_00099530(void);
void sub_000995E0(void);
void sub_000987A0(void);
void sub_00098A40(void);
void sub_000A67E0(void);
void sub_00085000(void);
void sub_000A3940(void);
void sub_000A4410(void);
void sub_000A41C0(void);
void sub_000A68B0(void);
void sub_000C23F0(void);
void sub_000C2610(void);
void sub_0014FEC0(void);
void sub_000F4380(void);

#define VENUE_VTABLE   0x198438u
#define VENUE_COURSE   0x1961F0u    /* byte per venue: its course */
#define COURSE_TABLE   0x1B6470u
#define COURSE_SIZE    0x1Cu
#define GAME_GLOBALS   0x1E3C7Cu
#define GAME_MODE      0x1DEC94u
/* Custom maps are offered in single events (race 2, showoff 3, time
 * challenge 7) and practice (1) only: never in World Circuit (4, 5), the
 * trick tutorial or any other mode. */
static int mode_allowed(void)
{
    uint32_t m = MEM32(GAME_MODE);
    return m == 1 || m == 2 || m == 3 || m == 7;
}
#define COURSE_LIST    0x64u        /* [GAME_GLOBALS] + : the course file list */
#define LIST_ENTRY     0x84u
#define N_VENUES       10


#define MAX_MAPS       256
#define TITLE_MAX      64
#define DESC_MAX       400

typedef struct MapPkg {
    char  folder[64];
    char  title[TITLE_MAX];
    char  author[64];
    char  desc[DESC_MAX];
    char  version[32];
    WCHAR big[MAX_PATH];
    WCHAR dir[MAX_PATH];          /* the package folder */
    WCHAR preview[MAX_PATH];      /* "" = none (placeholder) */
    unsigned modes;               /* MODE_* bits, 0 = every mode */
    uint32_t preview_tex;         /* unused (the preview is a picture of the pump's, preview_made) */
    int      preview_made, preview_failed;
} MapPkg;

enum { MODE_RACE = 1, MODE_SHOWOFF = 2, MODE_TIMETRIAL = 4, MODE_FREERIDE = 8 };

static MapPkg *s_maps;
static int     s_n;

/* Selector state. */
static int s_open;                /* the selector is showing */
static int s_cursor;              /* map under the cursor */
static int s_chosen = -1;         /* map chosen, -1 none */
static int s_chosen_venue = -1;   /* the venue it was chosen on */
static int s_block;               /* wait for A / B / R3 to be let go */

/* The venue title currently showing a map, and what it was. */
static struct {
    uint32_t self, w;
    uint8_t  enabled;
    uint32_t pal_focus_dis[4];
    uint32_t x_layout;            /* +0x70 as the screen laid it out (float bits) */
    uint32_t x_set;               /* +0x70 as centred for the map's title */
    float    w_venue;             /* the venue name's width */
} s_shown;

/* The disc path redirected to a package's copy for the venue, "" none. */
static char s_redir[64];

static uint32_t s_gbuf;           /* guest text and scratch */
#define GBUF_TITLE 0u             /* [0, 128): a title, 8-bit */
#define GBUF_DESC  128u           /* [128, 2128): the description, UTF-16 (ID_DESC) */
#define GBUF_PROMPT 2200u         /* "custom maps", UTF-16 (ID_PROMPT) */
#define GBUF_NAME  2240u          /* short scratch text */
#define GBUF_RECT  2300u          /* 4 ints / floats: the text measure, a colour */
#define GBUF_SIZE  4096u

/* Our two language-file string ids (hook_loc_0014FEC0). */
#define ID_PROMPT  0x7F00u        /* "custom maps" */
#define ID_DESC    0x7F01u        /* the map's description and author */

/* ---- Packages ------------------------------------------------------------ */

/* The text just after "key" at the top level of the JSON object; nested
 * objects are skipped (Slopesmith's "props" block has its own "preview",
 * its "textures" their own "level"). NULL when there is none. */
static const char *json_top_key(const char *js, const char *key)
{
    size_t kl = strlen(key);
    int depth = 0;
    const char *p = js;
    while (*p) {
        if (*p == '"') {
            const char *q = p + 1;
            while (*q && *q != '"') q += (*q == '\\' && q[1]) ? 2 : 1;
            if (!*q) return NULL;
            if (depth == 1 && (size_t)(q - p - 1) == kl && !strncmp(p + 1, key, kl)) {
                const char *r = q + 1;
                while (*r == ' ' || *r == '\t' || *r == '\r' || *r == '\n') r++;
                if (*r == ':') return q + 1;
            }
            p = q + 1;
            continue;
        }
        if (*p == '{' || *p == '[') depth++;
        else if (*p == '}' || *p == ']') depth--;
        p++;
    }
    return NULL;
}

/* The string value of a top-level "key", as printable ASCII (others become '?'). */
static int json_string(const char *js, const char *key, char *out, size_t n)
{
    const char *p;
    size_t i = 0;
    out[0] = 0;
    if (!(p = json_top_key(js, key))) return 0;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p++ != ':') return 0;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p++ != '"') return 0;
    while (*p && *p != '"' && i + 1 < n) {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\' && *p) {
            char e = *p++;
            if (e == 'n' || e == 'r' || e == 't') c = ' ';
            else if (e == 'u') { int k; for (k = 0; k < 4 && *p; k++) p++; c = '?'; }
            else c = (unsigned char)e;
        } else if (c >= 0x80) {
            while ((((unsigned char)*p) & 0xC0) == 0x80) p++;   /* rest of a UTF-8 sequence */
            c = '?';
        } else if (c < 0x20) c = ' ';
        out[i++] = (char)c;
    }
    out[i] = 0;
    return 1;
}

static unsigned mode_bit(const char *w, size_t len)
{
    static const struct { const char *name; unsigned bit; } k[] = {
        { "race", MODE_RACE }, { "showoff", MODE_SHOWOFF },
        { "timetrial", MODE_TIMETRIAL }, { "freeride", MODE_FREERIDE },
    };
    size_t i;
    for (i = 0; i < sizeof k / sizeof k[0]; i++)
        if (strlen(k[i].name) == len && _strnicmp(w, k[i].name, len) == 0) return k[i].bit;
    return 0;
}

/* "mode": "race" or ["race", "freeride"]; missing or nothing known = 0 (all). */
static unsigned json_modes(const char *js, const char *folder)
{
    const char *p = json_top_key(js, "mode"), *end;
    unsigned m = 0;
    if (!p) return 0;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p++ != ':') return 0;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    end = *p == '[' ? strchr(p, ']') : NULL;
    if (*p == '"') end = strchr(p + 1, '"') ? strchr(p + 1, '"') + 1 : NULL;
    if (!end) return 0;
    while (p < end) {
        const char *q;
        unsigned b;
        if (*p != '"') { p++; continue; }
        q = strchr(p + 1, '"');
        if (!q || q > end) break;
        b = mode_bit(p + 1, (size_t)(q - p - 1));
        if (!b) fprintf(stderr, "[CUSTOMMAPS] %s: mode \"%.*s\" not known, ignored\n",
                        folder, (int)(q - p - 1), p + 1);
        m |= b;
        p = q + 1;
    }
    return m;
}

static char *read_small(const WCHAR *path, size_t max, size_t *len)
{
    FILE *f = _wfopen(path, L"rb");
    char *b;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || (size_t)n > max) { fclose(f); return NULL; }
    b = (char *)malloc((size_t)n + 1);
    if (!b) { fclose(f); return NULL; }
    *len = fread(b, 1, (size_t)n, f);
    b[*len] = 0;
    fclose(f);
    return b;
}

/* The archive is ours: built with the stem "custom". */
static int big_is_custom(const WCHAR *path)
{
    FILE *f = _wfopen(path, L"rb");
    char head[4096];
    size_t n, i;
    static const char want[] = "data/models/custom.xbd";
    if (!f) return 0;
    n = fread(head, 1, sizeof head, f);
    fclose(f);
    if (n < 4 || memcmp(head, "\xC0\xFB", 2) != 0) return 0;
    for (i = 0; i + sizeof want - 1 <= n; i++)
        if (memcmp(head + i, want, sizeof want - 1) == 0) return 1;
    return 0;
}

static void load_package(const WCHAR *root, const WCHAR *folder)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    MapPkg *m;
    char *js;
    size_t len;
    char level[64], preview[128];
    WIN32_FIND_DATAW fd;
    HANDLE h;

    if (s_n >= MAX_MAPS) return;
    m = &s_maps[s_n];
    memset(m, 0, sizeof *m);
    WideCharToMultiByte(CP_UTF8, 0, folder, -1, m->folder, sizeof m->folder - 1, NULL, NULL);
    _snwprintf(dir, MAX_PATH, L"%ls\\%ls", root, folder);
    dir[MAX_PATH - 1] = 0;

    _snwprintf(path, MAX_PATH, L"%ls\\custom.big", dir);
    path[MAX_PATH - 1] = 0;
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "[CUSTOMMAPS] %s: no custom.big, skipped\n", m->folder);
        return;
    }
    if (!big_is_custom(path)) {
        fprintf(stderr, "[CUSTOMMAPS] %s: custom.big was not built with the stem \"custom\" "
                "(rebuild it with the converter), skipped\n", m->folder);
        return;
    }
    wcscpy(m->big, path);
    wcscpy(m->dir, dir);

    _snwprintf(path, MAX_PATH, L"%ls\\Slopesmith.json", dir);
    path[MAX_PATH - 1] = 0;
    js = read_small(path, 1u << 20, &len);
    if (!js) {
        fprintf(stderr, "[CUSTOMMAPS] %s: no Slopesmith.json, the folder name is the title\n", m->folder);
        js = (char *)calloc(1, 1);
        if (!js) return;
    }
    json_string(js, "title", m->title, sizeof m->title);
    json_string(js, "level", level, sizeof level);
    json_string(js, "author", m->author, sizeof m->author);
    json_string(js, "description", m->desc, sizeof m->desc);
    json_string(js, "version", m->version, sizeof m->version);
    json_string(js, "preview", preview, sizeof preview);
    m->modes = json_modes(js, m->folder);
    free(js);

    if (!m->title[0]) strcpy(m->title, level[0] ? level : m->folder);
    if (!m->author[0]) strcpy(m->author, "Unknown");

    /* The preview: the file the JSON names, else preview.png; none = placeholder. */
    if (!preview[0] || strstr(preview, "..") || strchr(preview, ':')) strcpy(preview, "preview.png");
    {
        WCHAR wp[128];
        MultiByteToWideChar(CP_UTF8, 0, preview, -1, wp, 128);
        _snwprintf(path, MAX_PATH, L"%ls\\%ls", dir, wp);
        path[MAX_PATH - 1] = 0;
        h = FindFirstFileW(path, &fd);
        if (h != INVALID_HANDLE_VALUE) { FindClose(h); wcscpy(m->preview, path); }
    }

    fprintf(stderr, "[CUSTOMMAPS] map %d: \"%s\" by %s%s%s (%s), modes 0x%X, preview %s\n",
            s_n + 1, m->title, m->author, m->version[0] ? " v" : "", m->version, m->folder,
            m->modes, m->preview[0] ? "yes" : "placeholder");
    s_n++;
}

static int cmp_title(const void *a, const void *b)
{
    return _stricmp(((const MapPkg *)a)->title, ((const MapPkg *)b)->title);
}

void custommaps_init(void)
{
    WCHAR exe[MAX_PATH], root[MAX_PATH], pat[MAX_PATH], *slash;
    WIN32_FIND_DATAW fd;
    HANDLE h;
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    const char *e = getenv("XBOX_CUSTOM_MAPS");

    if (e && e[0] == '0') { fprintf(stderr, "[CUSTOMMAPS] off (XBOX_CUSTOM_MAPS=0)\n"); return; }
    if (!n || n >= MAX_PATH || !(slash = wcsrchr(exe, L'\\'))) return;
    *slash = 0;
    _snwprintf(root, MAX_PATH, L"%ls\\mods\\maps", exe);
    root[MAX_PATH - 1] = 0;
    _snwprintf(pat, MAX_PATH, L"%ls\\*", root);
    pat[MAX_PATH - 1] = 0;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "[CUSTOMMAPS] no map folder at %ls: custom maps off\n", root);
        return;
    }
    s_maps = (MapPkg *)calloc(MAX_MAPS, sizeof *s_maps);
    if (!s_maps) { FindClose(h); return; }
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        load_package(root, fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (s_n > 1) qsort(s_maps, (size_t)s_n, sizeof *s_maps, cmp_title);
    fprintf(stderr, "[CUSTOMMAPS] %d map(s) in %ls\n", s_n, root);
}

/* ---- Guest helpers ------------------------------------------------------- */

static recomp_func_t guest_fn(uint32_t va)
{
    recomp_func_t f = recomp_lookup_manual(va);
    return f ? f : recomp_lookup(va);
}

/* A guest thiscall with one argument; returns eax. */
static uint32_t guest_this1(recomp_func_t fn, uint32_t self, uint32_t arg)
{
    uint32_t sv_eax = g_eax, sv_ecx = g_ecx, sv_edx = g_edx, esp0 = g_esp, r;
    if (!fn) return 0;
    g_esp -= 4; MEM32(g_esp) = arg;
    g_esp -= 4; MEM32(g_esp) = 0;           /* return address */
    g_ecx = self;
    fn();
    r = g_eax;
    g_esp = esp0;
    g_eax = sv_eax; g_ecx = sv_ecx; g_edx = sv_edx;
    return r;
}

static void vcall1(uint32_t obj, uint32_t off, uint32_t arg)
{
    if (obj < 0x1000u || MEM32(obj) < 0x1000u) return;
    guest_this1(guest_fn(MEM32(MEM32(obj) + off)), obj, arg);
}

/* A guest thiscall with n arguments; returns eax. */
static uint32_t guest_thisn(recomp_func_t fn, uint32_t self, int n, const uint32_t *args)
{
    uint32_t sv_eax = g_eax, sv_ecx = g_ecx, sv_edx = g_edx, esp0 = g_esp, r;
    int i;
    if (!fn) return 0;
    for (i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;           /* return address */
    g_ecx = self;
    fn();
    r = g_eax;
    g_esp = esp0;
    g_eax = sv_eax; g_ecx = sv_ecx; g_edx = sv_edx;
    return r;
}

static float u2f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t f2u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

void sub_000C2940(void);

/* The width of guest string `str` in text widget `w`'s font at its scale:
 * the font's measure (0xC2940: thiscall font, string, int box[4], scale;
 * box = left, top, right, bottom). -1 if unknown. */
static float text_width(uint32_t w, uint32_t str)
{
    uint32_t font = MEM32(w + 0xF0u), a[3];
    int32_t l, r;
    if (font < 0x1000u || str < 0x1000u || !s_gbuf) return -1.0f;
    a[0] = str; a[1] = s_gbuf + GBUF_RECT; a[2] = MEM32(w + 0xF8u);
    guest_thisn(sub_000C2940, font, 3, a);
    l = (int32_t)MEM32(s_gbuf + GBUF_RECT);
    r = (int32_t)MEM32(s_gbuf + GBUF_RECT + 8u);
    return (r > l && r - l < 4000) ? (float)(r - l) : -1.0f;
}

static void gput(uint32_t at, const char *s, uint32_t max)
{
    uint32_t i;
    for (i = 0; s[i] && i + 1 < max; i++) MEM8(at + i) = (uint8_t)s[i];
    MEM8(at + i) = 0;
}

/* The same as UTF-16: the multi-line texts (the description) draw the
 * language file's wide strings. */
static void gput_w(uint32_t at, const char *s, uint32_t max_chars)
{
    uint32_t i;
    for (i = 0; s[i] && i + 1 < max_chars; i++) MEM16(at + 2u * i) = (uint16_t)(uint8_t)s[i];
    MEM16(at + 2u * i) = 0;
}

static int gbuf_ready(void)
{
    if (!s_gbuf) s_gbuf = xbox_HeapAlloc(GBUF_SIZE, 16);
    return s_gbuf != 0;
}

/* ---- The venue screen ---------------------------------------------------- */

static uint32_t focused_widget(uint32_t self)
{
    uint32_t list = MEM32(self + 0x34u);
    return list >= 0x1000u ? MEM32(list + 0x120u) : 0;
}

static int widget_venue(uint32_t w)
{
    uint32_t v;
    if (w < 0x1000u) return -1;
    v = MEM32(w + 4u) & 0xFFu;
    return v < N_VENUES ? (int)v : -1;
}

static int venue_course(int v) { return (int)(int8_t)MEM8(VENUE_COURSE + (uint32_t)v); }

/* The title laid out for the venue's name is drawn from its left edge
 * (+0x70): the map's title is moved so that its centre is the name's. Each
 * frame too (keep_centred), in case the screen lays the title out again. */
static void center_title(uint32_t w)
{
    float wm;
    if (s_shown.w != w || s_shown.w_venue <= 0.0f) return;
    wm = text_width(w, MEM32(w + 0x104u));
    if (wm <= 0.0f) return;
    s_shown.x_set = f2u(u2f(s_shown.x_layout) + (s_shown.w_venue - wm) * 0.5f);
    MEM32(w + 0x70u) = s_shown.x_set;
}

static void keep_centred(void)
{
    uint32_t w = s_shown.w;
    if (!w) return;
    if (MEM32(w + 0x70u) != s_shown.x_set) {       /* laid out again */
        s_shown.x_layout = MEM32(w + 0x70u);
        center_title(w);
    }
}

/* Shows map `i` on the venue title `w`: its title (gold: focused and enabled)
 * and, below, its description and author; `selecting` adds where it is in
 * the list. */
static void show_map(uint32_t self, uint32_t w, int i, int selecting)
{
    const MapPkg *m = &s_maps[i];
    char d[(GBUF_PROMPT - GBUF_DESC) / 2 - 8];
    int k;

    if (!gbuf_ready() || w < 0x1000u) return;
    if (s_shown.self != self || s_shown.w != w) {
        s_shown.self = self;
        s_shown.w = w;
        s_shown.enabled = MEM8(w + 0x92u);
        for (k = 0; k < 4; k++) s_shown.pal_focus_dis[k] = MEM32(w + 0xC4u + 4u * (uint32_t)k);
        s_shown.x_layout = s_shown.x_set = MEM32(w + 0x70u);
        s_shown.w_venue = text_width(w, MEM32(w + 0x104u));
    }
    for (k = 0; k < 4; k++) MEM32(w + 0xC4u + 4u * (uint32_t)k) = MEM32(w + 0x94u + 4u * (uint32_t)k);
    gput(s_gbuf + GBUF_TITLE, m->title, TITLE_MAX);
    vcall1(w, 0xA8u, s_gbuf + GBUF_TITLE);
    vcall1(w, 0x7Cu, 1);                       /* enabled: a custom map is never locked */
    center_title(w);

    if (selecting)
        _snprintf(d, sizeof d, "%s%sAuthor: %s%s%s",
                  m->desc, m->desc[0] ? "   " : "", m->author,
                  m->version[0] ? "   Version " : "", m->version);
    else
        _snprintf(d, sizeof d, "%s%sAuthor: %s%s%s",
                  m->desc, m->desc[0] ? "   " : "", m->author,
                  m->version[0] ? "   Version " : "", m->version);
    d[sizeof d - 1] = 0;
    gput_w(s_gbuf + GBUF_DESC, d, (GBUF_PROMPT - GBUF_DESC) / 2 - 8);
    if (MEM32(self + 0x44u) >= 0x1000u)
        guest_this1(sub_000A67E0, MEM32(self + 0x44u), ID_DESC);
}

/* The venue title `w` back to its venue (name, lock, colours, description). */
static void restore_venue(uint32_t self, uint32_t w)
{
    int v = widget_venue(w), k;
    if (v < 0) return;
    if (s_shown.self == self && s_shown.w == w) {
        for (k = 0; k < 4; k++) MEM32(w + 0xC4u + 4u * (uint32_t)k) = s_shown.pal_focus_dis[k];
        if (MEM32(w + 0x70u) == s_shown.x_set) MEM32(w + 0x70u) = s_shown.x_layout;
        vcall1(w, 0xA8u, MEM32(COURSE_TABLE + (uint32_t)venue_course(v) * COURSE_SIZE + 4u));
        vcall1(w, 0x7Cu, s_shown.enabled);
        memset(&s_shown, 0, sizeof s_shown);
    }
    if (focused_widget(self) == w) guest_this1(sub_00098A40, self, w);
}

/* ---- The venue's course archive ------------------------------------------ */

static uint32_t be(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = (v << 8) | *p++; return v; }
static void put_be(uint8_t *p, uint32_t v, int n) { while (n--) { p[n] = (uint8_t)v; v >>= 8; } }

/* <package>\cache\<stem>.big: custom.big with its member names renamed for
 * the venue whose stem is `stem`; made again when custom.big is newer. */
static int venue_archive(const MapPkg *m, const char *stem, WCHAR *out)
{
    static const char pre[] = "data/models/custom";
    WCHAR dir[MAX_PATH], tmp[MAX_PATH], wstem[64];
    WIN32_FILE_ATTRIBUTE_DATA src, dst;
    uint8_t *in = NULL, *hdr = NULL;
    FILE *f;
    long n;
    uint32_t count, i, p, hs, pos, ok = 0;
    char s6[7];
    struct { uint32_t off, size; char name[96]; } *e = NULL;

    MultiByteToWideChar(CP_ACP, 0, stem, -1, wstem, 64);
    _snwprintf(dir, MAX_PATH, L"%ls\\cache", m->dir);
    dir[MAX_PATH - 1] = 0;
    _snwprintf(out, MAX_PATH, L"%ls\\%ls.big", dir, wstem);
    out[MAX_PATH - 1] = 0;
    if (GetFileAttributesExW(m->big, GetFileExInfoStandard, &src) &&
        GetFileAttributesExW(out, GetFileExInfoStandard, &dst) &&
        CompareFileTime(&dst.ftLastWriteTime, &src.ftLastWriteTime) >= 0)
        return 1;                                   /* made already */

    snprintf(s6, sizeof s6, "%s", stem);
    if (!(f = _wfopen(m->big, L"rb"))) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 16 || n > (64L << 20) || !(in = (uint8_t *)malloc((size_t)n))) { fclose(f); return 0; }
    if (fread(in, 1, (size_t)n, f) != (size_t)n) { fclose(f); goto done; }
    fclose(f);
    if (in[0] != 0xC0 || in[1] != 0xFB) goto done;
    count = be(in + 4, 2);
    if (!count || count > 64 || !(e = calloc(count, sizeof *e))) goto done;
    for (i = 0, p = 6, hs = 6; i < count; i++) {
        const char *nm, *rest;
        size_t len;
        if (p + 7 > (uint32_t)n) goto done;
        e[i].off = be(in + p, 3);
        e[i].size = be(in + p + 3, 3);
        nm = (const char *)in + p + 6;
        len = strnlen(nm, (size_t)n - p - 6);
        if (e[i].off + e[i].size > (uint32_t)n || strncmp(nm, pre, sizeof pre - 1) != 0) goto done;
        rest = nm + sizeof pre - 1;                  /* ".xbd", "_sky.xbd", "_L.xsh", ... */
        snprintf(e[i].name, sizeof e[i].name, "data/models/%s%s",
                 (rest[0] == '_' && (rest[1] == 'L' || rest[1] == 'B') && rest[2] == '.') ? s6 : stem, rest);
        p += 6 + (uint32_t)len + 1;
        hs += 7 + (uint32_t)strlen(e[i].name);
    }
    pos = (hs + 127u) & ~127u;
    if (!(hdr = calloc(1, pos))) goto done;
    hdr[0] = 0xC0; hdr[1] = 0xFB;
    put_be(hdr + 2, hs - 4, 2);                      /* header size field: length - 4 (retail) */
    put_be(hdr + 4, count, 2);
    CreateDirectoryW(dir, NULL);
    _snwprintf(tmp, MAX_PATH, L"%ls.tmp", out);
    tmp[MAX_PATH - 1] = 0;
    if (!(f = _wfopen(tmp, L"wb"))) goto done;
    {
        uint32_t q = 6, at = pos;
        for (i = 0; i < count; i++) {
            size_t len = strlen(e[i].name) + 1;
            put_be(hdr + q, at, 3);
            put_be(hdr + q + 3, e[i].size, 3);
            memcpy(hdr + q + 6, e[i].name, len);
            q += 6 + (uint32_t)len;
            at = (at + e[i].size + 127u) & ~127u;
            if (at >= (1u << 24)) { fclose(f); DeleteFileW(tmp); goto done; }
        }
        fwrite(hdr, 1, pos, f);
        for (i = 0, at = pos; i < count; i++) {
            static const uint8_t zero[128];
            uint32_t next = (at + e[i].size + 127u) & ~127u;
            fwrite(in + e[i].off, 1, e[i].size, f);
            if (i + 1 < count) fwrite(zero, 1, next - at - e[i].size, f);
            at = next;
        }
    }
    ok = !ferror(f);
    fclose(f);
    ok = ok && MoveFileExW(tmp, out, MOVEFILE_REPLACE_EXISTING);
    if (!ok) DeleteFileW(tmp);
done:
    fprintf(stderr, "[CUSTOMMAPS] %s: copy for the venue \"%s\" %s\n", m->folder, stem, ok ? "made" : "FAILED");
    free(in); free(hdr); free(e);
    return (int)ok;
}

static void unpatch_course(void)
{
    if (!s_redir[0]) return;
    xbox_file_set_redirect(s_redir, NULL);
    fprintf(stderr, "[CUSTOMMAPS] %s is the disc's again\n", s_redir);
    s_redir[0] = 0;
}

/* The course list entry of `course`: its archive path and its stem. */
static int course_files(int course, char path[64], char stem[64])
{
    uint32_t g = MEM32(GAME_GLOBALS), list, n, k, e, i;
    if (g < 0x1000u) return 0;
    list = g + COURSE_LIST;
    n = MEM32(list);
    if (n > 32u) return 0;
    for (k = 0; k < n; k++) {
        if ((int)MEM32(list + 0x84u + k * LIST_ENTRY) != course) continue;
        e = list + 4u + k * LIST_ENTRY;
        for (i = 0; i < 63u; i++) path[i] = (char)MEM8(e + i);
        for (i = 0; i < 63u; i++) stem[i] = (char)MEM8(e + 64u + i);
        path[63] = stem[63] = 0;
        return path[0] && stem[0];
    }
    return 0;
}

static int patch_course(int course, const MapPkg *m)
{
    char path[64], stem[64];
    WCHAR big[MAX_PATH];
    unpatch_course();
    if (!course_files(course, path, stem)) {
        fprintf(stderr, "[CUSTOMMAPS] course %d not in the course list\n", course);
        return 0;
    }
    if (!venue_archive(m, stem, big)) return 0;
    xbox_file_set_redirect(path, big);
    snprintf(s_redir, sizeof s_redir, "%s", path);
    fprintf(stderr, "[CUSTOMMAPS] \"%s\" races as %s (course %d, mode %u)\n",
            m->title, path, course, (unsigned)MEM32(GAME_MODE));
    return 1;
}

/* ---- The "custom maps" prompt ------------------------------------------------
 *
 * The screens' prompts ("select", "previous", ...) are one list built once
 * (0x86170 from the table 0x1B9D00: 12-byte rows {bit, shape, string id},
 * shape 0x3E/0x3F/0x40 = the A/B/X glyphs of the menus' atlas), each screen
 * showing the rows of its bits (0x85000, thiscall mask, ret 4; Select Venue
 * 0x200A: select, previous, options). Row 15 (bit 0x4000, "accept") is not
 * used by Select Venue: there it becomes "custom maps" with the left stick's
 * glyph (menu shape 72, the stick the replay help shows; the button icon
 * styles draw it as the R3 picture, nv2a_btnicons.c). The rows are the
 * screen's own, freed with it: nothing is put back. A prompt row {+4 bit, +0xC next, +0xF0 text,
 * +0xF4 icon} is set by 0xA4410 (thiscall shape, string id, ret 8): the text
 * is the language file's string, looked up then and kept as a pointer, so
 * the id's string is pointed at ours for that one call. */
#define PROMPT_ROW     (0x1B9D00u + 15u * 12u)
#define PROMPT_BIT     0x4000u
#define SHAPE_LSTICK   72u
#define VENUE_PROMPTS  0x200Au
#define SELECTOR_PROMPTS 0x000Au  /* select, previous */

static uint32_t s_prompt_row;     /* the row showing "custom maps", 0 none */

/* Text by string id: the widgets take a language-file string id, not text
 * (prompt rows 0xA4410 -> 0xA5320, the description 0xA67E0 -> 0xA5110), and
 * look it up through 0x14FEC0 (cdecl file, id; returns the UTF-16 string).
 * Two ids past the file's last one are ours: the lookup returns our strings
 * for them (every direct call is routed here by fix_manual_hook_calls). */

void hook_loc_0014FEC0(void);
void hook_loc_0014FEC0(void)
{
    uint32_t id = MEM32(g_esp + 8u), text;
    if ((text = jukeboxeditor_text(id)) != 0) {     /* the Jukebox Editor's texts */
        g_eax = text;
        g_esp += 4;
        return;
    }
    if (s_gbuf && (id == ID_PROMPT || id == ID_DESC)) {
        g_eax = s_gbuf + (id == ID_PROMPT ? GBUF_PROMPT : GBUF_DESC);
        g_esp += 4;                                 /* cdecl: plain ret */
        return;
    }
    sub_0014FEC0();
}

static uint32_t prompt_row(uint32_t self, uint32_t bit)
{
    uint32_t list = MEM32(self + 0x40u), r;
    int guard = 0;
    if (list < 0x1000u) return 0;
    for (r = guest_this1(sub_000A3940, list + 0xF8u, 0); r >= 0x1000u && guard < 64;
         r = MEM32(r + 0xCu), guard++)
        if (MEM32(r + 4u) == bit) return r;
    return 0;
}

static void prompt_set(uint32_t row, uint32_t shape, uint32_t id)
{
    uint32_t a[3], text;
    a[0] = shape; a[1] = id;
    guest_thisn(sub_000A4410, row, 2, a);
    if (shape == SHAPE_LSTICK && MEM32(row + 0xF4u) >= 0x1000u) {
        a[0] = f2u(22.0f); a[1] = f2u(22.0f); a[2] = shape;   /* a round glyph: square */
        guest_thisn(sub_000A41C0, MEM32(row + 0xF4u), 3, a);
    }
    /* As 0x86170 finishes each row: white (0xA4410 leaves its text black,
     * which showed as a dim grey line), text right-aligned. */
    if (s_gbuf) {
        MEM32(s_gbuf + GBUF_RECT) = f2u(1.0f); MEM32(s_gbuf + GBUF_RECT + 4u) = f2u(1.0f);
        MEM32(s_gbuf + GBUF_RECT + 8u) = f2u(1.0f); MEM32(s_gbuf + GBUF_RECT + 12u) = f2u(1.0f);
        vcall1(row, 0x24u, s_gbuf + GBUF_RECT);
    }
    text = MEM32(row + 0xF0u);
    if (text >= 0x1000u) MEM8(text + 0xF4u) = 1;
}

static void prompt_custom(uint32_t self)
{
    static const char k_text[] = "custom maps";
    uint32_t row, i;
    if (!gbuf_ready() || MEM32(PROMPT_ROW) != PROMPT_BIT) return;
    row = prompt_row(self, PROMPT_BIT);
    if (!row) return;
    /* Set again every time: the screen remakes its rows when it comes back
     * (from a menu, after a race), and a remade row can sit at the old one's
     * address, so "already done" cannot be told from the address. */
    for (i = 0; k_text[i]; i++) MEM16(s_gbuf + GBUF_PROMPT + 2u * i) = (uint16_t)k_text[i];
    MEM16(s_gbuf + GBUF_PROMPT + 2u * i) = 0;
    prompt_set(row, SHAPE_LSTICK, ID_PROMPT);
    s_prompt_row = row;
}

void sub_00086170(void);

/* The prompt rows made for a screen (thiscall mask, arg, ret 8; once, from
 * its frame 0x86320): Select Venue's mask gets row 15 too, for "custom maps". */
void hook_mkprompts_00086170(void);
void hook_mkprompts_00086170(void)
{
    uint32_t self = g_ecx;
    if (s_n > 0 && mode_allowed() && MEM32(self) == VENUE_VTABLE && MEM32(g_esp + 4u) == VENUE_PROMPTS)
        MEM32(g_esp + 4u) = VENUE_PROMPTS | PROMPT_BIT;
    customtextures_mkprompts(self, g_esp + 4u);   /* the outfit and board screens */
    jukeboxeditor_mkprompts(self, g_esp + 4u);    /* the Options menu (jukeboxeditor.c) */
    g_ecx = self;
    sub_00086170();
}

/* The prompts shown (thiscall mask, ret 4; direct calls routed here by
 * fix_manual_hook_calls). */
void hook_prompts_00085000(void);
void hook_prompts_00085000(void)
{
    uint32_t self = g_ecx;
    if (s_n > 0 && MEM32(self) == VENUE_VTABLE) {
        uint32_t mask = MEM32(g_esp + 4u);
        if (mask == VENUE_PROMPTS && mode_allowed()) {   /* not the selector's own */
            prompt_custom(self);
            if (s_prompt_row) MEM32(g_esp + 4u) = mask | PROMPT_BIT;
        }
    } else {
        /* Another screen: its prompt rows are its own (each screen builds its
         * frame, 0x86320). Select Venue's rows may be freed by now: forget
         * ours, never write to it (writing to it put the start menu's text
         * out of place when quitting to the title screen). */
        s_prompt_row = 0;
        /* The same for the venue title we changed: another screen is taking
         * over, so it is forgotten, never written back (reshow sets it again
         * when Select Venue comes back). */
        if (s_shown.self) memset(&s_shown, 0, sizeof s_shown);
        s_open = 0;
        /* The outfit and board screens get their own R3 prompt (customtextures.c). */
        customtextures_prompts(self, g_esp + 4u);
        /* The Jukebox Editor's prompts (jukeboxeditor.c). */
        jukeboxeditor_prompts(self, g_esp + 4u);
    }
    g_ecx = self;
    sub_00085000();
}

/* The prompts of the screen while the selector is open / closed. */
static void show_prompts(uint32_t self, int selector)
{
    guest_this1(hook_prompts_00085000, self, selector ? SELECTOR_PROMPTS : VENUE_PROMPTS);
}

/* ---- The selector's list ----------------------------------------------------
 *
 * While the selector is open, the venue title's draw (text widget, vtable
 * +0x2C 0xA68B0) draws the list instead, at the title's depth (the 2D
 * renderer [[0x1E3C7C]+0x720]: +0xEC the base depth, +0xE8 set it, as the
 * widgets do with their +0x60): a dark panel over the venue room, the map
 * titles in the title's font (gold: the one under the cursor; white), and,
 * when they do not all fit, the up / down arrows and a scroll bar.
 * Drawing: shapes of the front end's shape set ([[0x1E3C7C]+0x724]: records
 * {texture, w, h, v0, u0, u1, v1} at +8 + 0x1C each; textures of fe_1.xsh at
 * +0x15F4 "fe_1" and +0x15FC "xbox"; 0xF2550 fills 0..107, the rest is free)
 * drawn by 0xF4380 (thiscall record, x, y, w, h, flags: 1 mirror, 2 flip),
 * in the colour at 0x1BAF70 (A, R, G, B floats); text by 0xC23F0 (thiscall
 * font, x, y, string, scale), the venue title's own call. */
#define SHAPE_SOLID   150u      /* one white texel of fe_1 (251, 200) */
#define SHAPE_ARROW   151u      /* the gold "up" disc of the xbox page (222, 147, 33 x 33) */
#define LIST_ROWS     6
#define LIST_PITCH    40.0f
#define PANEL_X0      -40.0f    /* edge to edge (the screen's sides reach past 0..640 in 16:9) */
#define PANEL_X1      680.0f
#define PANEL_ALPHA   0.65f     /* see-through, as the options menu's box */
#define PANEL_Y0      84.0f
#define PANEL_Y1      384.0f
#define LIST_Y0       112.0f    /* the first row's text */
#define ARROW_X       568.0f
#define ARROW_SIZE    24.0f
#define BAR_W         6.0f
#define THUMB_H       22.0f     /* the slider's moving piece */
#define SHAPE_TRACK   153u
#define SHAPE_THUMB   154u

static int s_list_top;          /* first row shown */

static void colour(float a, float r, float g, float b)
{
    MEM32(0x1BAF70u) = f2u(a); MEM32(0x1BAF74u) = f2u(r);
    MEM32(0x1BAF78u) = f2u(g); MEM32(0x1BAF7Cu) = f2u(b);
}

static uint32_t shapes(void)
{
    uint32_t g = MEM32(GAME_GLOBALS);
    return g >= 0x1000u ? MEM32(g + 0x724u) : 0;
}

static void def_shape(uint32_t mgr, uint32_t n, uint32_t tex, float u0, float v0, float u1, float v1)
{
    uint32_t r = mgr + 8u + n * 0x1Cu;
    MEM32(r) = tex;
    MEM32(r + 4u) = f2u(u1 - u0); MEM32(r + 8u) = f2u(v1 - v0);
    MEM32(r + 0xCu) = f2u(v0 / 256.0f); MEM32(r + 0x10u) = f2u(u0 / 256.0f);
    MEM32(r + 0x14u) = f2u(u1 / 256.0f); MEM32(r + 0x18u) = f2u(v1 / 256.0f);
}

static void draw_shape(uint32_t mgr, uint32_t n, float x, float y, float w, float h, uint32_t flags)
{
    uint32_t a[5];
    a[0] = f2u(x); a[1] = f2u(y); a[2] = f2u(w); a[3] = f2u(h); a[4] = flags;
    guest_thisn(sub_000F4380, mgr + 8u + n * 0x1Cu, 5, a);
}

enum { RES_ARROW, RES_TRACK, RES_THUMB, RES_NOPREVIEW, RES_COUNT };   /* the pictures (resources) */

/* The list's arrow, track and slider piece: drawn from the menus' atlas
 * (shape manager +0x15FC, the "xbox" page of fe_1.xsh), where the pump
 * stretches cm_arrow.png, cm_scroll_track.png and cm_scroll_thumb.png into
 * empty rectangles when it composes the atlas (xboxrecomp/src/nv2a/
 * nv2a_btnicons.c, k_cm_pic: keep the two in step). In texels; the shapes
 * stop half a texel inside, against filtering bleed. Textures made at run
 * time cannot be used: the renderer only uses the ones it commits when a
 * screen loads (0xF9F00), and its handles 0.. are the first of those. */
static const float k_cm_uv[3][4] = {     /* x, y, w, h */
    { 226.0f, 130.0f, 15.0f, 15.0f },    /* arrow */
    { 220.0f,  73.0f,  6.0f, 20.0f },    /* track */
    { 220.0f,  96.0f,  6.0f, 10.0f },    /* slider piece */
};
static void def_atlas(uint32_t mgr, uint32_t n, int k)
{
    def_shape(mgr, n, MEM32(mgr + 0x15FCu), k_cm_uv[k][0] + 0.5f, k_cm_uv[k][1] + 0.5f,
              k_cm_uv[k][0] + k_cm_uv[k][2] - 0.5f, k_cm_uv[k][1] + k_cm_uv[k][3] - 0.5f);
}

/* The lines at the bottom of the panel (a package's description, its
 * author): between the panel's left edge and the scroll bar, smaller than the
 * titles (FOOT_SCALE of their size); a line too wide for that is made smaller,
 * down to FOOT_MIN, then broken in two at a space, and only then cut short
 * with "...". Worked out again only when the text changes: measuring is a
 * call of the game's font. */
#define FOOT_X0     16.0f
#define FOOT_X1     (ARROW_X - 14.0f)
#define FOOT_SCALE  0.7f
#define FOOT_MIN    0.45f
#define FOOT_LINES  4

typedef struct { char t[128]; float s, tw, y; } FootLine;
static struct {
    uint32_t w;
    char src[2][128];
    int n;
    FootLine ln[FOOT_LINES];
} s_foot;

static float foot_measure(uint32_t w, const char *t)
{
    gput(s_gbuf + GBUF_TITLE, t, 128);
    return text_width(w, s_gbuf + GBUF_TITLE);
}

static void foot_add(uint32_t w, const char *t, float s)
{
    FootLine *l;
    if (s_foot.n == FOOT_LINES) return;
    l = &s_foot.ln[s_foot.n++];
    _snprintf(l->t, sizeof l->t, "%s", t);
    l->t[sizeof l->t - 1] = 0;
    l->s = s;
    l->tw = foot_measure(w, l->t);
    while (l->tw > 0.0f && l->tw * s > FOOT_X1 - FOOT_X0) {       /* still too wide: cut short */
        size_t n = strlen(l->t);
        if (n <= 4) break;
        n -= n > 3 && !strcmp(l->t + n - 3, "...") ? 4 : 1;
        while (n > 0 && l->t[n - 1] == ' ') n--;
        l->t[n] = 0;
        strcat(l->t, "...");
        l->tw = foot_measure(w, l->t);
    }
}

static void foot_line(uint32_t w, const char *t)
{
    float maxw = FOOT_X1 - FOOT_X0, tw = foot_measure(w, t), s;
    char a[128], b[128];
    size_t n = strlen(t), k, best = 0;
    if (tw <= 0.0f || tw * FOOT_SCALE <= maxw) { foot_add(w, t, FOOT_SCALE); return; }
    s = maxw / tw;
    if (s >= FOOT_MIN) { foot_add(w, t, s); return; }
    for (k = 1; k < n; k++)                                     /* the space nearest the middle */
        if (t[k] == ' ' && (!best || (k > n / 2 ? k - n / 2 : n / 2 - k) < (best > n / 2 ? best - n / 2 : n / 2 - best)))
            best = k;
    if (!best || n >= sizeof a) { foot_add(w, t, FOOT_MIN); return; }
    memcpy(a, t, best); a[best] = 0;
    _snprintf(b, sizeof b, "%s", t + best + 1); b[sizeof b - 1] = 0;
    {
        float wa = foot_measure(w, a), wb = foot_measure(w, b), wm = wa > wb ? wa : wb;
        s = wm > 0.0f ? maxw / wm : FOOT_SCALE;
        if (s > FOOT_SCALE) s = FOOT_SCALE;
        if (s < FOOT_MIN) s = FOOT_MIN;
    }
    foot_add(w, a, s);
    foot_add(w, b, s);
}

/* Lays the lines out from the panel's bottom up; returns the top of the first, or PANEL_Y1. */
static float foot_layout(uint32_t w, const char *foot1, const char *foot2)
{
    const char *src[2];
    float y;
    int i;
    src[0] = foot1 ? foot1 : "";
    src[1] = foot2 ? foot2 : "";
    if (s_foot.w != w || strncmp(s_foot.src[0], src[0], 127) || strncmp(s_foot.src[1], src[1], 127)) {
        s_foot.w = w;
        s_foot.n = 0;
        for (i = 0; i < 2; i++) {
            _snprintf(s_foot.src[i], sizeof s_foot.src[i], "%s", src[i]);
            s_foot.src[i][sizeof s_foot.src[i] - 1] = 0;
            if (src[i][0]) foot_line(w, src[i]);
        }
        y = PANEL_Y1 - 10.0f;
        for (i = s_foot.n - 1; i >= 0; i--) {
            y -= 37.0f * s_foot.ln[i].s;
            s_foot.ln[i].y = y;
        }
    }
    return s_foot.n ? s_foot.ln[0].y : PANEL_Y1;
}

/* The list in place of text widget `w` (r3menu.h; also the texture mods'
 * lists, customtextures.c): n rows from title(i), at most rows_max at once
 * (fewer when the lines at the bottom need the room), centred on cx, and the
 * lines at the bottom of the panel (foot1, foot2: see above). */
void r3menu_draw(uint32_t w, int n, const char *(*title)(int i, void *ctx), void *ctx,
                 int cursor, int *top, int rows_max, float cx, const char *foot1, const char *foot2)
{
    uint32_t g = MEM32(GAME_GLOBALS), r, mgr = shapes(), base, font = MEM32(w + 0xF0u), a[4];
    float scale = u2f(MEM32(w + 0xF8u));
    int i, layer, rows = n < rows_max ? n : rows_max;

    if (n <= 0 || g < 0x1000u || mgr < 0x1000u || font < 0x1000u || !gbuf_ready()) return;
    r = MEM32(g + 0x720u);
    if (r < 0x1000u) return;
    base = guest_thisn(guest_fn(MEM32(MEM32(r) + 0xECu)), r, 0, NULL);
    guest_this1(guest_fn(MEM32(MEM32(r) + 0xE8u)), r, base + MEM32(w + 0x60u));

    def_shape(mgr, SHAPE_SOLID, MEM32(mgr + 0x15F4u), 250.5f, 199.5f, 251.5f, 200.5f);
    def_atlas(mgr, SHAPE_ARROW, 0);

    colour(PANEL_ALPHA, 0.0f, 0.0f, 0.0f);                     /* the panel */
    draw_shape(mgr, SHAPE_SOLID, PANEL_X0, PANEL_Y0, PANEL_X1 - PANEL_X0, PANEL_Y1 - PANEL_Y0, 0);

    if (foot1 || foot2) {                                     /* rows above the bottom lines */
        float y_foot = foot_layout(w, foot1, foot2);
        int fit = (int)((y_foot - LIST_Y0 - 36.0f) / LIST_PITCH) + 1;
        if (fit < 1) fit = 1;
        if (rows > fit) rows = fit;
    }
    if (cursor < *top) *top = cursor;
    if (cursor >= *top + rows) *top = cursor - rows + 1;
    if (*top > n - rows) *top = n - rows;
    if (*top < 0) *top = 0;

    /* The panel is drawn at the title's layer and the rest one layer either
     * side of it: drawn at the panel's own layer, nothing showed on top of it
     * (first test), and which side is "in front" is not known yet. Over the
     * panel only the one in front shows. */
    for (layer = 0; layer < 2; layer++) {
    guest_this1(guest_fn(MEM32(MEM32(r) + 0xE8u)), r, base + MEM32(w + 0x60u) + (layer ? 0xFFFFFFFFu : 1u));
    for (i = 0; i < rows; i++) {
        int k = *top + i;
        float tw;
        gput(s_gbuf + GBUF_TITLE, title(k, ctx), TITLE_MAX);
        tw = text_width(w, s_gbuf + GBUF_TITLE);
        if (k == cursor) colour(1.0f, 0.953f, 0.729f, 0.106f);     /* the widgets' focused gold */
        else colour(1.0f, 1.0f, 1.0f, 1.0f);
        a[0] = s_gbuf + GBUF_TITLE;
        a[1] = f2u(scale);
        a[2] = f2u(cx - (tw > 0.0f ? tw : 0.0f) * 0.5f);
        a[3] = f2u(LIST_Y0 + LIST_PITCH * (float)i);
        guest_thisn(sub_000C2610, font, 4, a);
    }
    for (i = 0; (foot1 || foot2) && i < s_foot.n; i++) {      /* the lines at the bottom */
        const FootLine *l = &s_foot.ln[i];
        gput(s_gbuf + GBUF_TITLE, l->t, 128);
        colour(1.0f, 0.85f, 0.85f, 0.85f);
        a[0] = s_gbuf + GBUF_TITLE;
        a[1] = f2u(scale * l->s);
        a[2] = f2u((FOOT_X0 + FOOT_X1) * 0.5f - (l->tw > 0.0f ? l->tw * l->s : 0.0f) * 0.5f);
        a[3] = f2u(l->y);
        guest_thisn(sub_000C2610, font, 4, a);
    }

    {                                                          /* arrows and scroll bar, always */
        /* The track is one fixed piece between the arrows; the piece on it
         * moves with the entry selected: at the top for the first entry, at
         * the bottom for the last. */
        float ty0 = PANEL_Y0 + 12.0f + ARROW_SIZE + 6.0f, ty1 = PANEL_Y1 - 12.0f - ARROW_SIZE - 6.0f;
        float th = THUMB_H, bx = ARROW_X + (ARROW_SIZE - BAR_W) * 0.5f;
        float tt = ty0 + (n > 1 ? (ty1 - ty0 - th) * (float)cursor / (float)(n - 1) : 0.0f);
        colour(1.0f, 1.0f, 1.0f, 1.0f);
        draw_shape(mgr, SHAPE_ARROW, ARROW_X, PANEL_Y0 + 12.0f, ARROW_SIZE, ARROW_SIZE, 0);
        draw_shape(mgr, SHAPE_ARROW, ARROW_X, PANEL_Y1 - 12.0f - ARROW_SIZE, ARROW_SIZE, ARROW_SIZE, 2);
        /* The track is drawn above and below the piece, never under it. */
        {
            float seg[2][2];
            int k;
            seg[0][0] = ty0; seg[0][1] = tt; seg[1][0] = tt + th; seg[1][1] = ty1;
            def_atlas(mgr, SHAPE_TRACK, 1);
            for (k = 0; k < 2; k++)
                if (seg[k][1] - seg[k][0] >= 0.5f)
                    draw_shape(mgr, SHAPE_TRACK, bx, seg[k][0], BAR_W, seg[k][1] - seg[k][0], 0);
        }
        def_atlas(mgr, SHAPE_THUMB, 2);
        draw_shape(mgr, SHAPE_THUMB, bx, tt, BAR_W, th, 0);
    }
    }
    gput(s_gbuf + GBUF_TITLE, title(cursor, ctx), TITLE_MAX);   /* the title widget's text */
    guest_this1(guest_fn(MEM32(MEM32(r) + 0xE8u)), r, base);
}

static const char *map_title(int i, void *ctx) { (void)ctx; return s_maps[i].title; }

static void draw_list(uint32_t w)
{
    float cx = s_shown.w == w && s_shown.w_venue > 0.0f
             ? u2f(s_shown.x_layout) + s_shown.w_venue * 0.5f : 320.0f;
    r3menu_draw(w, s_n, map_title, NULL, s_cursor, &s_list_top, LIST_ROWS, cx, NULL, NULL);
}

/* ---- The preview -------------------------------------------------------------
 *
 * A chosen map's preview.png is shown on its venue's screen in the room
 * (hook_screen_000812D0, below), read once per map at 256 x 256. No
 * preview: cm_no_preview.png. */
#define PV_SIDE       256u

static int load_png_256(const WCHAR *path, const void *data, DWORD size, uint8_t *bgra)
{
    IWICImagingFactory *f = NULL;
    IWICStream *st = NULL;
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICBitmapScaler *sc = NULL;
    IWICFormatConverter *cv = NULL;
    int ok = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);     /* already done on this thread: refused, fine */
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                   &IID_IWICImagingFactory, (void **)&f)) &&
        (path ? SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(f, path, NULL, GENERIC_READ,
                                                                       WICDecodeMetadataCacheOnDemand, &d))
              : (SUCCEEDED(IWICImagingFactory_CreateStream(f, &st)) &&
                 SUCCEEDED(IWICStream_InitializeFromMemory(st, (BYTE *)data, size)) &&
                 SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)st, NULL,
                                                                      WICDecodeMetadataCacheOnDemand, &d)))) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &fr)) &&
        SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(f, &sc)) &&
        SUCCEEDED(IWICBitmapScaler_Initialize(sc, (IWICBitmapSource *)fr, PV_SIDE, PV_SIDE,
                                              WICBitmapInterpolationModeFant)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &cv)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)sc, &GUID_WICPixelFormat32bppBGRA,
                                                 WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICFormatConverter_CopyPixels(cv, NULL, PV_SIDE * 4, PV_SIDE * PV_SIDE * 4, bgra)))
        ok = 1;
    if (cv) IWICFormatConverter_Release(cv);
    if (sc) IWICBitmapScaler_Release(sc);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (d) IWICBitmapDecoder_Release(d);
    if (st) IWICStream_Release(st);
    if (f) IWICImagingFactory_Release(f);
    return ok;
}

/* The previews reach the screen through the pump (xboxrecomp/src/nv2a/
 * nv2a_cmtex.c): a picture is registered there under a number, and the
 * venue screen's video texture shows it while its map is chosen. No game
 * texture is made: the renderer only uses the textures it commits when a
 * screen loads (0xF9F00); one made later gets the handle of one of those. */
void cmtex_set_picture(uint32_t id, const uint8_t *bgra, int w, int h);   /* nv2a_cmtex.h */
void cmtex_set_addresses(const uint32_t *addr, int n, uint32_t id);
#define PIC_PREVIEW0 16u          /* map k's preview: picture 16 + k; the list's: 0..RES_COUNT-1 */

/* Map k's preview registered as picture PIC_PREVIEW0 + k (once); 0 when it
 * has none or it cannot be read (the placeholder is shown). */
static int preview_picture(int k)
{
    MapPkg *m = &s_maps[k];
    uint8_t *px;
    if (m->preview_made) return 1;
    if (m->preview_failed || !m->preview[0]) return 0;
    m->preview_failed = 1;
    if (!(px = (uint8_t *)malloc(PV_SIDE * PV_SIDE * 4u))) return 0;
    if (load_png_256(m->preview, NULL, 0, px)) {
        cmtex_set_picture(PIC_PREVIEW0 + (uint32_t)k, px, (int)PV_SIDE, (int)PV_SIDE);
        m->preview_made = 1;
        m->preview_failed = 0;
    } else {
        fprintf(stderr, "[CUSTOMMAPS] %s: preview could not be read, placeholder\n", m->folder);
    }
    free(px);
    return m->preview_made;
}

/* The list's pictures, in the executable's resources (port/assets/btnicons/
 * drawn/, ssx_recomp.rc.in), registered as pictures 0..3 the first time they
 * are needed:
 *   CM_ARROW         cm_arrow.png          the up arrow (down: drawn flipped)
 *   CM_SCROLL_TRACK  cm_scroll_track.png   the slider's track, stretched to its length
 *   CM_SCROLL_THUMB  cm_scroll_thumb.png   the slider's piece, moved to the map selected
 *   CM_NO_PREVIEW    cm_no_preview.png     the venue screen of a map without preview.png
 * One missing: the game's gold disc / plain colours are drawn instead. */
static const char *const k_res_name[RES_COUNT] = { "CM_ARROW", "CM_SCROLL_TRACK", "CM_SCROLL_THUMB", "CM_NO_PREVIEW" };

static int res_picture(int i)
{
    static int s_state[RES_COUNT];      /* 0 not tried, 1 registered, -1 missing */
    HRSRC rs;
    HGLOBAL hg;
    uint8_t *px;
    if (s_state[i]) return s_state[i] > 0;
    s_state[i] = -1;
    if (!(rs = FindResourceA(NULL, k_res_name[i], MAKEINTRESOURCEA(10))) || !(hg = LoadResource(NULL, rs))) {
        fprintf(stderr, "[CUSTOMMAPS] picture %s missing: drawn without it\n", k_res_name[i]);
        return 0;
    }
    if (!(px = (uint8_t *)malloc(PV_SIDE * PV_SIDE * 4u))) return 0;
    if (load_png_256(NULL, LockResource(hg), SizeofResource(NULL, rs), px)) {
        cmtex_set_picture((uint32_t)i, px, (int)PV_SIDE, (int)PV_SIDE);
        s_state[i] = 1;
    } else {
        fprintf(stderr, "[CUSTOMMAPS] picture %s could not be read: drawn without it\n", k_res_name[i]);
    }
    free(px);
    return s_state[i] > 0;
}

/* The venue screens. Each venue has a screen widget ([[0x1E3C7C]+0x730] +
 * 0xF4 + 4 * venue; draw, vtable only: 0x812D0, thiscall, ret 4). Playing,
 * it draws its model with the venue's video: video manager [FE + 0x11C],
 * video [screen + 0xA0], ready when [vm + 4 * video + 0x1C] > 0, player
 * object [vm + 4 * video + 0x10]. The player's texture is one of the
 * renderer's (0xF6B30): its number, 16-bit, at player + 0x8C (also at
 * + 0xB8, in the texture list at + 0xA4 that the draw is given); the
 * renderer's table of the textures it committed (0xF9F20) has 0x28 bytes
 * each from + 0x9B50, count at + 0x9B4C: + 0x10 its Xbox D3D texture
 * (Common, Data, ...), + 0x18 its pixels. While a custom map is chosen on a
 * venue, the pump (xboxrecomp/src/nv2a/nv2a_cmtex.c) shows its preview (or
 * cm_no_preview.png) in place of that texture, at both addresses: the
 * picture takes the screen's own shape, perspective and light. Read at each
 * draw. */
void sub_000812D0(void);
static uint32_t s_tv_addr[4], s_tv_id = TEX_NONE;
static int s_tv_n;

static void tv_clear(void)
{
    if (s_tv_n || s_tv_id != TEX_NONE) {
        s_tv_n = 0;
        s_tv_id = TEX_NONE;
        cmtex_set_addresses(NULL, 0, 0);
    }
}

static void tv_show(const uint32_t *addr, int n, uint32_t id)
{
    int i;
    if (id == s_tv_id && n == s_tv_n && !memcmp(addr, s_tv_addr, (size_t)n * sizeof addr[0])) return;
    memcpy(s_tv_addr, addr, (size_t)n * sizeof addr[0]);
    s_tv_n = n;
    s_tv_id = id;
    cmtex_set_addresses(s_tv_addr, s_tv_n, id);
    fprintf(stderr, "[CUSTOMMAPS] venue screen: picture %u in place of the video's texture at", (unsigned)id);
    for (i = 0; i < n; i++) fprintf(stderr, " 0x%08X", addr[i]);
    fprintf(stderr, "\n");
}

void hook_screen_000812D0(void);
void hook_screen_000812D0(void)
{
    uint32_t self = g_ecx, g = MEM32(GAME_GLOBALS), fe, vm, obj = 0, r, ent, hdr = 0, pix = 0, id, addr[2];
    int32_t vid, h = -1, count = -1;
    int n = 0;
    if (s_n > 0 && s_chosen >= 0 && s_chosen_venue >= 0 && g >= 0x1000u &&
        (fe = MEM32(g + 0x730u)) >= 0x1000u && MEM32(fe + 0xF4u + 4u * (uint32_t)s_chosen_venue) == self) {
        id = preview_picture(s_chosen) ? PIC_PREVIEW0 + (uint32_t)s_chosen
           : res_picture(RES_NOPREVIEW) ? (uint32_t)RES_NOPREVIEW : TEX_NONE;
        vm = MEM32(fe + 0x11Cu);
        vid = (int32_t)MEM32(self + 0xA0u);
        r = MEM32(g + 0x720u);
        if (id != TEX_NONE && vm >= 0x1000u && r >= 0x1000u && vid >= 0 &&
            (int32_t)MEM32(vm + 4u * (uint32_t)vid + 0x1Cu) > 0 &&
            (obj = MEM32(vm + 4u * (uint32_t)vid + 0x10u)) >= 0x1000u) {
            h = (int16_t)MEM16(obj + 0x8Cu);
            count = (int32_t)MEM32(r + 0x9B4Cu);
            if (h >= 0 && h < count) {
                ent = r + 0x9B50u + (uint32_t)h * 0x28u;
                hdr = MEM32(ent + 0x10u);
                pix = MEM32(ent + 0x18u);
                if (hdr >= 0x1000u && MEM32(hdr + 4u)) addr[n++] = MEM32(hdr + 4u);
                if (pix && (!n || (pix & 0x03FFFFFFu) != (addr[0] & 0x03FFFFFFu))) addr[n++] = pix;
                if (n) tv_show(addr, n, id);
            }
        }
        {   /* what was found, once per choice (the log only) */
            static int s_told_for = -1;
            if (s_told_for != s_chosen) {
                s_told_for = s_chosen;
                fprintf(stderr, "[CUSTOMMAPS] venue screen %d: picture %d, video %d, player 0x%08X, "
                                "texture %d of %d, D3D texture 0x%08X (%08X %08X %08X %08X %08X), pixels 0x%08X\n",
                        s_chosen_venue, (int)id, (int)vid, obj, (int)h, (int)count, hdr,
                        hdr >= 0x1000u ? MEM32(hdr) : 0, hdr >= 0x1000u ? MEM32(hdr + 4u) : 0,
                        hdr >= 0x1000u ? MEM32(hdr + 8u) : 0, hdr >= 0x1000u ? MEM32(hdr + 0xCu) : 0,
                        hdr >= 0x1000u ? MEM32(hdr + 0x10u) : 0, pix);
            }
        }
    } else if (s_chosen < 0) {
        tv_clear();
    }
    g_ecx = self;
    sub_000812D0();
}

/* Text widget draw (vtable +0x2C, thiscall, plain ret). */
void hook_tdraw_000A68B0(void);
void hook_tdraw_000A68B0(void)
{
    uint32_t self = g_ecx;
    if (jukeboxeditor_draw(self)) {         /* the Jukebox Editor (jukeboxeditor.c) */
        g_ecx = self;
        g_esp += 4;
        return;
    }
    if (customtextures_draw(self)) {        /* a texture mods' list (customtextures.c) */
        g_ecx = self;
        g_esp += 4;
        return;
    }
    if (s_open && s_shown.w && self == s_shown.w && MEM8(self + 0x11u)) {
        static int s_logged;
        if (!s_logged) {
            s_logged = 1;
            fprintf(stderr, "[CUSTOMMAPS] list drawn: title at %.1f, %.1f, scale %.2f, width %.1f, layer %u\n",
                    u2f(MEM32(self + 0x70u)), u2f(MEM32(self + 0x74u)), u2f(MEM32(self + 0xF8u)),
                    s_shown.w_venue, (unsigned)MEM32(self + 0x60u));
        }
        draw_list(self);
        g_ecx = self;
        g_esp += 4;
        return;
    }
    sub_000A68B0();
}

/* ---- Input --------------------------------------------------------------- */

/* The sound of the game's lists when the selection moves (0x84000: the front
 * end's sound object [FE + 0x9C], vtable +0x24, thiscall, with the list's own
 * sound number, signed byte +0xF1): the venue titles' list (state + 0x34). */
static void move_sound(uint32_t self)
{
    uint32_t g = MEM32(GAME_GLOBALS), fe, snd, list;
    if (g < 0x1000u || (fe = MEM32(g + 0x730u)) < 0x1000u || (snd = MEM32(fe + 0x9Cu)) < 0x1000u ||
        (list = MEM32(self + 0x34u)) < 0x1000u) return;
    guest_this1(guest_fn(MEM32(MEM32(snd) + 0x24u)), snd, (uint32_t)(int32_t)(int8_t)MEM8(list + 0xF1u));
}

/* The game mode [0x1DEC94], as the menus name it (the log only). */
static const char *mode_name(uint32_t m)
{
    switch (m) {
    case 1: return "practice";
    case 2: return "single event race";
    case 3: return "single event showoff";
    case 4: return "world circuit race";
    case 5: return "world circuit showoff";
    case 7: return "single event time challenge";
    default: return "unknown";
    }
}

/* The selector's button: R3 (the right stick pressed; L3 is kept free for
 * later). The field keeps its name: "the stick press that opens it". */
#define OPEN_BUTTON 0x80u         /* XInput RIGHT_THUMB */

typedef R3Keys Keys;      /* r3menu.h */

static void merge(Keys *k, const ControlsPad *p)
{
    k->l3 |= (p->buttons & OPEN_BUTTON) != 0;
    k->up |= (p->buttons & 0x1) != 0 || p->ly > 16000;
    k->down |= (p->buttons & 0x2) != 0 || p->ly < -16000;
    k->a |= p->analog[0] > 30;
    k->b |= p->analog[1] > 30;
}

static void poll(Keys *k)
{
    ControlsPad p;
    DWORD port;
    memset(k, 0, sizeof *k);
    for (port = 0; port < 4; port++)
        if (controls_read_pad(port, &p)) merge(k, &p);
    memset(&p, 0, sizeof p);
    controls_read_keyboard(&p);
    merge(k, &p);
}

/* Up / down: once on the press, then repeated while held. */
static int repeat(int held, int *was, ULONGLONG *next)
{
    ULONGLONG now = GetTickCount64();
    int fire = 0;
    if (held && !*was) { fire = 1; *next = now + 400; }
    else if (held && now >= *next) { fire = 1; *next = now + 120; }
    *was = held;
    return fire;
}

/* ---- Hooks --------------------------------------------------------------- */

static Keys s_prev;
static int s_up_was, s_down_was;
static ULONGLONG s_up_next, s_down_next;

/* The screen's per-frame update (base class 0x85D50; thiscall, no argument,
 * plain ret). Other screens pass straight through; the base's direct callers
 * (subclasses' own updates) are routed here by fix_manual_hook_calls too. */
void hook_update_00085D50(void);
void hook_update_00085D50(void)
{
    uint32_t self = g_ecx, w;
    Keys k;
    int l3e, ae, be, v;

    if (jukeboxeditor_update(self)) {       /* the Jukebox Editor is open (jukeboxeditor.c) */
        g_esp += 4;
        return;
    }
    if (customtextures_screen(self)) {      /* the outfit and board screens: their own R3 lists */
        if (customtextures_update(self)) { g_esp += 4; return; }
        g_ecx = self;
        sub_00085D50();
        return;
    }
    if (s_n <= 0 || MEM32(self) != VENUE_VTABLE) { sub_00085D50(); return; }
    poll(&k);
    l3e = k.l3 && !s_prev.l3;
    ae = k.a && !s_prev.a;
    be = k.b && !s_prev.b;
    s_prev = k;
    w = focused_widget(self);
    v = widget_venue(w);
    if (s_shown.self == self) keep_centred();

    if (s_block) {                          /* the press that closed the selector */
        if (k.a || k.b || k.l3) { g_esp += 4; return; }
        s_block = 0;
    }

    if (!s_open) {
        if (l3e && v >= 0 && mode_allowed()) {
            s_open = 1;
            s_cursor = (s_chosen >= 0 && s_chosen_venue == v) ? s_chosen : 0;
            s_up_was = s_down_was = 1;      /* no move on the opening frame */
            fprintf(stderr, "[CUSTOMMAPS] selector opened on venue %d (course %d, mode %u, %s)\n",
                    v, venue_course(v), (unsigned)MEM32(GAME_MODE), mode_name(MEM32(GAME_MODE)));
            show_map(self, w, s_cursor, 1);
            show_prompts(self, 1);
            g_esp += 4;
            return;
        }
        sub_00085D50();
        return;
    }

    /* The selector is open: the screen does not see the pad. */
    if (repeat(k.up, &s_up_was, &s_up_next)) {
        s_cursor = (s_cursor + s_n - 1) % s_n;
        show_map(self, w, s_cursor, 1);
        if (s_n > 1) move_sound(self);
    } else if (repeat(k.down, &s_down_was, &s_down_next)) {
        s_cursor = (s_cursor + 1) % s_n;
        show_map(self, w, s_cursor, 1);
        if (s_n > 1) move_sound(self);
    }
    if (ae) {
        s_chosen = s_cursor;
        s_chosen_venue = v;
        s_open = 0;
        s_block = 1;
        show_map(self, w, s_chosen, 0);
        show_prompts(self, 0);
        fprintf(stderr, "[CUSTOMMAPS] \"%s\" chosen on venue %d\n", s_maps[s_chosen].title, v);
    } else if (be || l3e) {
        s_open = 0;
        s_block = 1;
        if (s_chosen >= 0 && s_chosen_venue == v) show_map(self, w, s_chosen, 0);
        else restore_venue(self, w);
        show_prompts(self, 0);
    }
    g_esp += 4;
}

/* Focus change (thiscall old, new; ret 8): moving off a venue showing a map
 * puts that venue back and forgets the choice. */
void hook_focus_00099600(void);
void hook_focus_00099600(void)
{
    uint32_t self = g_ecx, old = MEM32(g_esp + 4u);
    if (s_shown.self == self && s_shown.w && s_shown.w == old) {
        restore_venue(self, old);
        s_chosen = s_chosen_venue = -1;
    }
    g_ecx = self;
    sub_00099600();
}

/* Re-shows the chosen map after the screen (re)builds its venue's texts. */
static void reshow(uint32_t self)
{
    uint32_t w = focused_widget(self);
    if (s_shown.self != self) memset(&s_shown, 0, sizeof s_shown);   /* a new screen */
    if (!mode_allowed()) { s_chosen = -1; s_chosen_venue = -1; return; }   /* World Circuit etc.: the disc's venues */
    if (s_chosen >= 0 && widget_venue(w) == s_chosen_venue) show_map(self, w, s_chosen, 0);
}

/* ---- Records -----------------------------------------------------------------
 *
 * A custom map races in a venue's course slot, so the game would write its
 * times and scores into that venue's records. They go to a file of their own
 * instead: custom_map_records.json, in the folder the game's saves are in
 * (U:\, <save folder>\UDATA\<title id>\), one entry per map (its folder
 * name), for every map raced, installed or not.
 *
 * The profile (0x1DBF50) keeps each course's records in one block of 0x144
 * bytes at + 0x1930 + 0x144 * course (0x68A30): three leaderboards of 0x6C
 * (0x68A30's board 0 / 1 / 2, the results by game mode in 0x6C9A0), each five
 * entries of 0x14 (name, 12 bytes; rider + 0xC; value + 0x10) and four
 * bytes of the game's after them; value 0 and no name = no record (a new
 * profile's, 0x6AF60). The save game is the profile's 0x29A8 bytes from
 * + 4 (0xE5990), these blocks included.
 *
 * While a custom map is raced, its own block is in the venue's place (the
 * results screen shows its records): put there when the race is accepted
 * (or when an event ends without it, a restart after a save), written to the
 * file after each event (0x6C9A0), and the venue's own block put back before
 * the game saves (0xE5990) and when Select Venue comes back. */
#define PROFILE      0x1DBF50u
#define REC_BASE     0x1930u
#define REC_SIZE     0x144u
#define REC_COURSES  13
#define REC_BOARDS   3
#define REC_ENTRIES  5

typedef struct { char id[64]; char title[TITLE_MAX]; uint8_t block[REC_SIZE]; } RecEntry;
static RecEntry *s_rec;
static int s_nrec, s_rec_loaded;
static int s_rec_on;                      /* a map's block is in the profile */
static int s_rec_course = -1, s_rec_map = -1;
static uint8_t s_rec_real[REC_SIZE];      /* the venue's own, meanwhile */

static int rec_path(WCHAR *out, int tmp)
{
    WCHAR dir[MAX_PATH];
    size_t i;
    if (!xbox_translate_path("U:\\custom_map_records.json", out, MAX_PATH)) return 0;
    if (tmp) wcscat_s(out, MAX_PATH, L".tmp");
    wcscpy_s(dir, MAX_PATH, out);         /* make the folders if there is no save yet */
    for (i = 3; dir[i]; i++)
        if (dir[i] == L'\\' || dir[i] == L'/') { WCHAR c = dir[i]; dir[i] = 0; CreateDirectoryW(dir, NULL); dir[i] = c; }
    return 1;
}

static RecEntry *rec_find(const char *id, int create)
{
    int i;
    RecEntry *e;
    for (i = 0; i < s_nrec; i++) if (!_stricmp(s_rec[i].id, id)) return &s_rec[i];
    if (!create || !(e = (RecEntry *)realloc(s_rec, (size_t)(s_nrec + 1) * sizeof *e))) return NULL;
    s_rec = e;
    e = &s_rec[s_nrec++];
    memset(e, 0, sizeof *e);
    strncpy(e->id, id, sizeof e->id - 1);
    return e;
}

static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static void rec_load(void)
{
    WCHAR path[MAX_PATH];
    size_t len;
    char *js, *p;
    int n = 0;
    if (s_rec_loaded) return;
    s_rec_loaded = 1;
    if (!rec_path(path, 0) || !(js = read_small(path, 64u << 20, &len))) return;
    for (p = js; (p = strstr(p, "\"map\": \"")) != NULL; ) {
        char id[64];
        size_t i = 0;
        const char *b, *next;
        RecEntry *e;
        p += 8;
        while (*p && *p != '"' && i + 1 < sizeof id) id[i++] = *p++;
        id[i] = 0;
        next = strstr(p, "\"map\": \"");
        b = strstr(p, "\"block\": \"");
        if (!id[0] || !b || (next && b > next)) continue;
        b += 10;
        for (i = 0; i < REC_SIZE * 2 && hexval(b[i]) >= 0; i++) ;
        if (i != REC_SIZE * 2 || !(e = rec_find(id, 1))) continue;
        for (i = 0; i < REC_SIZE; i++) e->block[i] = (uint8_t)(hexval(b[2 * i]) << 4 | hexval(b[2 * i + 1]));
        n++;
    }
    free(js);
    fprintf(stderr, "[CUSTOMMAPS] records: %d map(s) in custom_map_records.json\n", n);
}

static void json_text(FILE *f, const char *t, size_t max)
{
    size_t i;
    fputc('"', f);
    for (i = 0; i < max && t[i]; i++) {
        unsigned char c = (unsigned char)t[i];
        if (c == '"' || c == '\\') fprintf(f, "\\%c", c);
        else if (c < 0x20 || c >= 0x7F) fputc('?', f);
        else fputc(c, f);
    }
    fputc('"', f);
}

static void rec_save(void)
{
    WCHAR path[MAX_PATH], tmp[MAX_PATH];
    FILE *f;
    int i, b, k;
    size_t j;
    if (!rec_path(path, 0) || !rec_path(tmp, 1) || !(f = _wfopen(tmp, L"wb"))) {
        fprintf(stderr, "[CUSTOMMAPS] records: custom_map_records.json could not be written\n");
        return;
    }
    fprintf(f, "{\n  \"about\": \"OpenTricky custom map records: the best times and scores of each custom map, "
               "by map folder. boards: the game's three leaderboards of the course (0 race, 1 showoff, 2 the third); "
               "block: the same, as the game keeps it (this is what is read back).\",\n  \"maps\": [");
    for (i = 0; i < s_nrec; i++) {
        const RecEntry *e = &s_rec[i];
        fprintf(f, "%s\n    { \"map\": ", i ? "," : "");
        json_text(f, e->id, sizeof e->id);
        fprintf(f, ", \"title\": ");
        json_text(f, e->title, sizeof e->title);
        fprintf(f, ",\n      \"boards\": [");
        for (b = 0; b < REC_BOARDS; b++) {
            fprintf(f, "%s\n        [", b ? "," : "");
            for (k = 0; k < REC_ENTRIES; k++) {
                const uint8_t *q = e->block + b * 0x6C + k * 0x14;
                uint32_t rider, value;
                memcpy(&rider, q + 0xC, 4);
                memcpy(&value, q + 0x10, 4);
                fprintf(f, "%s{ \"name\": ", k ? ", " : "");
                json_text(f, (const char *)q, 12);
                fprintf(f, ", \"rider\": %u, \"value\": %u }", rider, value);
            }
            fprintf(f, "]");
        }
        fprintf(f, "\n      ],\n      \"block\": \"");
        for (j = 0; j < REC_SIZE; j++) fprintf(f, "%02x", e->block[j]);
        fprintf(f, "\" }");
    }
    fprintf(f, "\n  ]\n}\n");
    if (fclose(f) != 0 || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        fprintf(stderr, "[CUSTOMMAPS] records: custom_map_records.json could not be written\n");
}

static void rec_copy(uint8_t *dst, uint32_t src) { uint32_t i; for (i = 0; i < REC_SIZE; i++) dst[i] = MEM8(src + i); }
static void rec_put(uint32_t dst, const uint8_t *src) { uint32_t i; for (i = 0; i < REC_SIZE; i++) MEM8(dst + i) = src[i]; }

/* The map's block in the venue's place (its records, or none yet). */
static void rec_in(int course, int map)
{
    uint32_t at;
    RecEntry *e;
    if (s_rec_on || course < 0 || course >= REC_COURSES || map < 0 || map >= s_n) return;
    rec_load();
    at = PROFILE + REC_BASE + (uint32_t)course * REC_SIZE;
    rec_copy(s_rec_real, at);
    if ((e = rec_find(s_maps[map].folder, 0)) != NULL) {
        rec_put(at, e->block);
    } else {                                /* none yet: the venue's, every entry emptied */
        uint8_t blank[REC_SIZE];
        int b, k;
        memcpy(blank, s_rec_real, REC_SIZE);
        for (b = 0; b < REC_BOARDS; b++)
            for (k = 0; k < REC_ENTRIES; k++) {
                uint8_t *q = blank + b * 0x6C + k * 0x14;
                memset(q, 0, 12);
                memset(q + 0x10, 0, 4);
            }
        rec_put(at, blank);
    }
    s_rec_on = 1;
    s_rec_course = course;
    s_rec_map = map;
    fprintf(stderr, "[CUSTOMMAPS] records: %s's in place of course %d's (%s)\n", s_maps[map].folder, course,
            e ? "from the file" : "none yet");
}

/* The map's block as the game left it, to the file. */
static void rec_keep(void)
{
    RecEntry *e;
    uint32_t v;
    if (!s_rec_on || !(e = rec_find(s_maps[s_rec_map].folder, 1))) return;
    rec_copy(e->block, PROFILE + REC_BASE + (uint32_t)s_rec_course * REC_SIZE);
    strncpy(e->title, s_maps[s_rec_map].title, sizeof e->title - 1);
    rec_save();
    memcpy(&v, e->block + 0x10, 4);
    fprintf(stderr, "[CUSTOMMAPS] records: %s's saved (best values %u / ", e->id, v);
    memcpy(&v, e->block + 0x6C + 0x10, 4);
    fprintf(stderr, "%u / ", v);
    memcpy(&v, e->block + 2 * 0x6C + 0x10, 4);
    fprintf(stderr, "%u)\n", v);
}

/* The venue's own block back. */
static void rec_out(void)
{
    if (!s_rec_on) return;
    rec_keep();
    rec_put(PROFILE + REC_BASE + (uint32_t)s_rec_course * REC_SIZE, s_rec_real);
    s_rec_on = 0;
    fprintf(stderr, "[CUSTOMMAPS] records: course %d's own back\n", s_rec_course);
}

/* End of an event (thiscall, the profile): the records are written there. */
void sub_0006C9A0(void);
void hook_results_0006C9A0(void);
void hook_results_0006C9A0(void)
{
    uint32_t self = g_ecx;
    if (s_redir[0] && s_rec_map >= 0 && !s_rec_on) rec_in((int)MEM32(PROFILE + 0x2D40u), s_rec_map);
    g_ecx = self;
    sub_0006C9A0();
    rec_keep();
}

/* The game saves (the profile's bytes as they are): the venue's own records. */
void sub_000E5990(void);
void hook_save_000E5990(void);
void hook_save_000E5990(void)
{
    uint32_t self = g_ecx;
    rec_out();
    g_ecx = self;
    sub_000E5990();
}

/* Enter (thiscall, one argument, ret 4): the course list as on the disc. */
void hook_enter_00099530(void);
void hook_enter_00099530(void)
{
    uint32_t self = g_ecx;
    rec_out();
    s_rec_map = -1;
    unpatch_course();
    s_open = 0;
    sub_00099530();
    reshow(self);
}

/* Resume (thiscall). */
void hook_resume_000995E0(void);
void hook_resume_000995E0(void)
{
    uint32_t self = g_ecx;
    rec_out();
    s_open = 0;
    sub_000995E0();
    reshow(self);
}

/* Accept (thiscall, no argument, plain ret): the chosen map, on its venue,
 * takes that course's place; anything else, the disc's course. */
void hook_accept_000987A0(void);
void hook_accept_000987A0(void)
{
    uint32_t self = g_ecx;
    int v = widget_venue(focused_widget(self)), custom = mode_allowed() && s_chosen >= 0 && v >= 0 && v == s_chosen_venue;
    rec_out();
    s_rec_map = -1;
    if (custom) patch_course(venue_course(v), &s_maps[s_chosen]);
    else unpatch_course();
    g_ecx = self;
    sub_000987A0();
    if (custom && s_redir[0]) rec_in((int)MEM32(PROFILE + 0x2D40u), s_chosen);   /* the course the race is set to */
}

/* ---- The R3 list for the texture mods (r3menu.h) ----------------------------- */

uint32_t r3menu_gbuf(void) { return gbuf_ready() ? s_gbuf : 0; }
float r3menu_text_width(uint32_t w, uint32_t str) { return text_width(w, str); }
void r3menu_poll(R3Keys *k) { poll(k); }
int r3menu_repeat(int held, int *was, ULONGLONG *next) { return repeat(held, was, next); }
void r3menu_move_sound(uint32_t self) { move_sound(self); }
void r3menu_set_text(uint32_t w, uint32_t str) { vcall1(w, 0xA8u, str); }
void r3menu_show_prompts(uint32_t self, uint32_t mask) { guest_this1(hook_prompts_00085000, self, mask); }

int r3menu_set_prompt(uint32_t self, uint32_t bit, uint32_t shape, uint32_t id)
{
    uint32_t row;
    if (!gbuf_ready()) return 0;          /* prompt_set needs it to make the text white */
    row = prompt_row(self, bit);
    if (!row) return 0;
    prompt_set(row, shape, id);
    return 1;
}

uint32_t r3menu_prompt_text(uint32_t self, uint32_t bit)
{
    uint32_t row = prompt_row(self, bit), text;
    if (!row) return 0;
    text = MEM32(row + 0xF0u);
    return text >= 0x10000u ? text : 0;
}

/* As prompt_custom, with another text (at most 19 letters). */
int r3menu_prompt(uint32_t self, const char *text)
{
    uint32_t row, i;
    if (!gbuf_ready() || MEM32(PROMPT_ROW) != PROMPT_BIT) return 0;
    row = prompt_row(self, PROMPT_BIT);
    if (!row) return 0;
    for (i = 0; text[i] && i < 19u; i++) MEM16(s_gbuf + GBUF_PROMPT + 2u * i) = (uint16_t)(uint8_t)text[i];
    MEM16(s_gbuf + GBUF_PROMPT + 2u * i) = 0;
    prompt_set(row, SHAPE_LSTICK, ID_PROMPT);
    return 1;
}

void (*custommaps_lookup(unsigned int xbox_va))(void)
{
    /* Shared with the texture mods' R3 lists (customtextures.c) and the
     * Jukebox Editor (jukeboxeditor.c), which is always there. */
    if (xbox_va == 0x00085D50u) return hook_update_00085D50;
    if (xbox_va == 0x00085000u) return hook_prompts_00085000;
    if (xbox_va == 0x00086170u) return hook_mkprompts_00086170;
    if (xbox_va == 0x0014FEC0u) return hook_loc_0014FEC0;
    if (xbox_va == 0x000A68B0u) return hook_tdraw_000A68B0;
    if (s_n <= 0 && customtextures_count() <= 0) return 0;
    /* A rider put together: character models (customtextures.c). */
    if (xbox_va == 0x00106C70u) return hook_charload_00106C70;
    if (xbox_va == 0x001073D0u) return hook_apply_001073D0;
    if (xbox_va == 0x00107200u) return hook_raceload_00107200;
    if (xbox_va == 0x0007FA00u) return hook_feride_0007FA00;   /* indirect only */
    if (xbox_va == 0x0012A200u) return hook_streamdel_0012A200;   /* indirect only */
    if (xbox_va == 0x00087B20u) return hook_outfitdel_00087B20;   /* indirect only */
    if (xbox_va == 0x00088CC0u) return hook_boarddel_00088CC0;    /* indirect only */
    if (s_n <= 0) return 0;
    if (xbox_va == 0x00099600u) return hook_focus_00099600;
    if (xbox_va == 0x00099530u) return hook_enter_00099530;
    if (xbox_va == 0x000995E0u) return hook_resume_000995E0;
    if (xbox_va == 0x000987A0u) return hook_accept_000987A0;
    if (xbox_va == 0x000812D0u) return hook_screen_000812D0;
    if (xbox_va == 0x0006C9A0u) return hook_results_0006C9A0;
    if (xbox_va == 0x000E5990u) return hook_save_000E5990;
    return 0;
}
