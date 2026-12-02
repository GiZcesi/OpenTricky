/*
 * customtextures -- texture mods (fork). See customtextures.h.
 *
 * The outfit and board screens (front-end states made by 0x89480: "f3stoutfit"
 * 0x87B00, vtable 0x198358; "f3stboard" 0x88C60, vtable 0x1986B0) are states
 * of the same base class as Select Venue (custommaps.c): per-frame update
 * 0x85D50, prompts 0x85000 with the mask 0x200A, the choices a list at
 * state + 0x34 whose focused text widget is [list + 0x120], [+4] its index.
 *   - player: the signed byte state + 0x27;
 *   - the rider shown: the front end FE = [[0x1E3C7C] + 0x730], the
 *     character slot = (signed byte FE + 0x75 + 2 * player) % 12, the
 *     character [FE + 0x1C + 4 * slot], its rider [char + 0x9C]: 0..11 in the
 *     order of the name table 0x1B8998 (eddie, kaori, luther, mac, moby, zoe,
 *     jp, elise, psymon, seeiah, brodi, marisol);
 *   - outfit screen: 7 entries, index i = outfit i + 1 (the textures
 *     <rider><i+1>_suit / _boot.xsh; the names at 0x1B61D0, [rider * 7 + i]
 *     * 8: "Bamboo Peace" is Brodi's 1, the bamboo suit), the 7th the
 *     "Master" outfit; focusing one puts it on the rider (0x7EB30);
 *   - board screen: 12 entries, index i = board i + 1 (<rider><i+1>_bord.xsh;
 *     names at 0x1B5690, [rider * 12 + i] * 20; the 12th is the UBERBOARD,
 *     the same picture for every rider).
 *
 * Character models (a skin item's "model"): a rider is put together by
 * 0x106C70 (thiscall loader [[FE] + 0x14] or the race's, args character,
 * flags, ...; the front end's preview and the race both), from the record
 * at [character + 0x494] (0x98 bytes; the race's at 0x1DE900 + i * 0x98,
 * the count at 0x1DE8FC; set by 0x30D30). Of the record:
 *   +0x60 board picture      0x1C15D0 + i * 4     rider * 12 + board
 *   +0x64 suit / boots       0x1C12A8 + i * 8     rider * 7 + outfit
 *   +0x68 body model         0x1C1240 + i * 4     <rider>_body.mxf
 *   +0x6C head / helmet      0x1C1560 + i * 8     <rider>_head.xsh
 *   +0x70 head model         0x1C1274 + i * 4     <rider>_head.mxf, and its
 *                            mesh names 0x1C0E00 (0x106E20)
 * where the models 0..11 are the riders and 12 Mix Master Mike (zz_mmm_*,
 * suit 84 = mmm1_suit, head 12 = mmm_head). The board model is always
 * [0x1C181C] (board.mxf). The rider's own record is never changed: a rider
 * wearing a model gets a copy with the model's numbers, put at +0x494 (the
 * front end sets +0x494 again before every load). The outfit screen's
 * character reloads when +0x148 is set (0x7FA00, as 0x7EB30 does).
 * 0x106C70's third argument says what to load, its second byte: 0x01 the
 * body and head models, 0x02 the board model, 0x04 the board picture,
 * 0x08 the suit and boots, 0x10 the head and helmet (0x106AE0 / 0x106AF0:
 * all of them; the outfit screen's reload 0x106B00 + 0x7FA52: the board
 * model and the suit only, the rider keeping the models it has). When the
 * model a rider wears changes, the models and head are asked for as well.
 */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "recomp/recomp_types.h"
#include "r3menu.h"
#include "customtextures.h"
#include "nv2a/nv2a_modtex.h"
#include "kernel/xbox_file_hook.h"

BOOL xbox_translate_path(const char *xbox_path, WCHAR *host_path_buf, DWORD buf_size);   /* kernel_path.c */

#define GAME_GLOBALS   0x1E3C7Cu
#define OUTFIT_VTABLE  0x198358u
#define BOARD_VTABLE   0x1986B0u
#define N_RIDERS       12
#define N_OUTFITS      7
#define N_BOARDS       12

static const char *const k_riders[N_RIDERS] = {
    "eddie", "kaori", "luther", "mac", "moby", "zoe", "jp", "elise", "psymon", "seeiah", "brodi", "marisol"
};

enum { K_SKIN, K_BOARD, K_UI };

#define RIDER_ANY      (-2)      /* "rider": "any": every rider */
#define N_MODELS       13        /* the riders, then Mix Master Mike */
#define MODEL_MMM      12
static const char *const k_models[N_MODELS] = {
    "eddie", "kaori", "luther", "mac", "moby", "zoe", "jp", "elise", "psymon", "seeiah", "brodi", "marisol", "mmm"
};
static const char *const k_kind_type[3] = { "skin", "board", "ui" };

/* ---- JSON (just enough for texture.json and the choices) ---------------- */

typedef struct Json Json;
struct Json {
    int type;                  /* 0 null, 1 bool, 2 number, 3 string, 4 array, 5 object */
    double num;
    char *str;                 /* string (UTF-8) */
    int n;
    Json *items;               /* array items / object values */
    char **keys;               /* object keys */
};

static void json_free(Json *j)
{
    int i;
    if (!j) return;
    free(j->str);
    for (i = 0; i < j->n; i++) {
        json_free(&j->items[i]);
        if (j->keys) free(j->keys[i]);
    }
    free(j->items);
    free(j->keys);
    memset(j, 0, sizeof *j);
}

static const char *json_ws(const char *p) { while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++; return p; }

static const char *json_str(const char *p, char **out)
{
    size_t cap = 32, n = 0;
    char *s = (char *)malloc(cap);
    if (!s || *p != '"') { free(s); return NULL; }
    p++;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            c = *p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {
                unsigned v = 0, k;
                for (k = 0; k < 4 && p[k]; k++) {
                    char h = p[k];
                    v = v * 16 + (unsigned)(h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 :
                                            h >= 'A' && h <= 'F' ? h - 'A' + 10 : 0);
                }
                p += k;
                c = v < 0x80 ? (char)v : '?';
                break;
            }
            case 0: free(s); return NULL;
            default: break;          /* \" \\ \/ */
            }
        }
        if (n + 2 > cap) {
            char *t = (char *)realloc(s, cap *= 2);
            if (!t) { free(s); return NULL; }
            s = t;
        }
        s[n++] = c;
    }
    if (*p != '"') { free(s); return NULL; }
    s[n] = 0;
    *out = s;
    return p + 1;
}

static const char *json_parse(const char *p, Json *j, int depth)
{
    memset(j, 0, sizeof *j);
    p = json_ws(p);
    if (depth > 32) return NULL;
    if (*p == '{' || *p == '[') {
        int obj = *p == '{';
        char close = obj ? '}' : ']';
        int cap = 0;
        j->type = obj ? 5 : 4;
        p = json_ws(p + 1);
        if (*p == close) return p + 1;
        for (;;) {
            char *key = NULL;
            if (j->n == cap) {
                Json *it;
                char **ks;
                cap = cap ? cap * 2 : 8;
                it = (Json *)realloc(j->items, (size_t)cap * sizeof *it);
                if (!it) return NULL;
                j->items = it;
                if (obj) {
                    ks = (char **)realloc(j->keys, (size_t)cap * sizeof *ks);
                    if (!ks) return NULL;
                    j->keys = ks;
                }
            }
            if (obj) {
                p = json_ws(p);
                if (!(p = json_str(p, &key))) return NULL;
                p = json_ws(p);
                if (*p != ':') { free(key); return NULL; }
                p++;
            }
            if (obj) j->keys[j->n] = key;
            if (!(p = json_parse(p, &j->items[j->n], depth + 1))) { j->n++; return NULL; }
            j->n++;
            p = json_ws(p);
            if (*p == ',') { p++; continue; }
            if (*p == close) return p + 1;
            return NULL;
        }
    }
    if (*p == '"') { j->type = 3; return json_str(p, &j->str); }
    if (!strncmp(p, "true", 4)) { j->type = 1; j->num = 1; return p + 4; }
    if (!strncmp(p, "false", 5)) { j->type = 1; return p + 5; }
    if (!strncmp(p, "null", 4)) { return p + 4; }
    {
        char *e;
        j->num = strtod(p, &e);
        if (e == p) return NULL;
        j->type = 2;
        return e;
    }
}

static const Json *json_get(const Json *o, const char *key)
{
    int i;
    if (!o || o->type != 5) return NULL;
    for (i = 0; i < o->n; i++)
        if (o->keys[i] && !_stricmp(o->keys[i], key)) return &o->items[i];
    return NULL;
}

static void json_text(const Json *o, const char *key, char *out, size_t n)
{
    const Json *v = json_get(o, key);
    size_t i, k = 0;
    out[0] = 0;
    if (!v || v->type != 3 || !n) return;
    for (i = 0; v->str[i] && k + 1 < n; i++) {    /* printable ASCII: the game's fonts */
        unsigned char c = (unsigned char)v->str[i];
        if (c >= 0x80) {                         /* one '?' per UTF-8 character */
            while ((unsigned char)v->str[i + 1] >= 0x80 && ((unsigned char)v->str[i + 1] & 0xC0) == 0x80) i++;
            c = '?';
        } else if (c < 0x20) c = ' ';
        out[k++] = (char)c;
    }
    out[k] = 0;
}

static int json_int(const Json *o, const char *key, int def)
{
    const Json *v = json_get(o, key);
    if (v && v->type == 2) return (int)v->num;
    if (v && v->type == 3 && v->str[0]) return atoi(v->str);
    return def;
}

static char *read_file(const WCHAR *path, size_t max, size_t *len)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER sz;
    char *buf;
    DWORD got = 0;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || (unsigned long long)sz.QuadPart > max ||
        !(buf = (char *)malloc((size_t)sz.QuadPart + 1))) {
        CloseHandle(h);
        return NULL;
    }
    if (!ReadFile(h, buf, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart) {
        free(buf);
        CloseHandle(h);
        return NULL;
    }
    CloseHandle(h);
    buf[got] = 0;
    if (len) *len = got;
    return buf;
}

/* ---- Packages ------------------------------------------------------------ */

typedef struct {
    int index;
    uint32_t gw, gh;
    int nkeys;
    uint64_t keys[4];
} PkgTex;

typedef struct {
    WCHAR file[MAX_PATH];
    int ntex;
    PkgTex *tex;
} PkgFile;

/* One outfit, one board, or UI pictures of a package (texture.json "items"). */
typedef struct {
    int pkg;
    int kind;                    /* K_SKIN, K_BOARD, K_UI */
    int rider;                   /* 0..11, RIDER_ANY, -1: another (anette, mmm, ...) */
    int slot;                    /* skin: outfit 1..7, 0 every outfit; board: 1..12 */
    char name[64];               /* the name the game shows for it, "" the package's title */
    int model;                   /* skin: the game's character model to wear (k_models), -1 none */
    int mf[8];                   /* files of the package (s_mf, MF_*): models and their pictures; -1 none */
    int nfile;
    PkgFile *files;
    int active, broken;
} Item;

typedef struct {
    char folder[64];             /* its name (the choices name it) */
    char title[64], author[64], desc[200], version[32];
    int first, nitem;            /* its items: s_item[first .. first + nitem) */
} Pkg;

static Pkg *s_pkg;
static int s_npkg;
static Item *s_item;
static int s_nitem, s_nkind[3];

static int rider_index(const char *name)
{
    int i;
    if (!_stricmp(name, "any")) return RIDER_ANY;
    for (i = 0; i < N_RIDERS; i++)
        if (!_stricmp(name, k_riders[i])) return i;
    return -1;
}

static int kind_index(const char *type)
{
    int k;
    for (k = K_SKIN; k <= K_UI; k++)
        if (!_stricmp(type, k_kind_type[k])) return k;
    return -1;
}

static uint64_t hex64(const char *s)
{
    uint64_t v = 0;
    for (; *s; s++) {
        int c = *s;
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) break;
        v = v * 16 + (uint64_t)d;
    }
    return v;
}

/* The "files" of an item: what each .xsh of the folder replaces. */
static void read_files(const Json *files, const WCHAR *dir, const WCHAR *folder, Item *it)
{
    int i, k;
    if (!files || files->type != 4 || files->n <= 0) return;
    if (!(it->files = (PkgFile *)calloc((size_t)files->n, sizeof *it->files))) return;
    for (i = 0; i < files->n; i++) {
        const Json *f = &files->items[i], *tex = json_get(f, "textures");
        char name[MAX_PATH];
        WCHAR wname[MAX_PATH];
        PkgFile *pf = &it->files[it->nfile];
        json_text(f, "file", name, sizeof name);
        if (!name[0] || strchr(name, '\\') || strchr(name, '/') || strstr(name, "..") ||
            !tex || tex->type != 4 || !tex->n)
            continue;
        MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, MAX_PATH);
        _snwprintf(pf->file, MAX_PATH, L"%ls\\%ls\\%ls", dir, folder, wname);
        pf->file[MAX_PATH - 1] = 0;
        if (!(pf->tex = (PkgTex *)calloc((size_t)tex->n, sizeof *pf->tex))) continue;
        for (k = 0; k < tex->n; k++) {
            const Json *t = &tex->items[k], *keys = json_get(t, "keys");
            PkgTex *pt = &pf->tex[pf->ntex];
            int q;
            pt->index = json_int(t, "index", -1);
            pt->gw = (uint32_t)json_int(t, "gameWidth", 0);
            pt->gh = (uint32_t)json_int(t, "gameHeight", 0);
            for (q = 0; keys && keys->type == 4 && q < keys->n && pt->nkeys < 4; q++)
                if (keys->items[q].type == 3 && keys->items[q].str[0])
                    pt->keys[pt->nkeys++] = hex64(keys->items[q].str);
            if (pt->index >= 0 && pt->nkeys) pf->ntex++;
        }
        if (pf->ntex) it->nfile++;
        else free(pf->tex);
    }
    if (!it->nfile) { free(it->files); it->files = NULL; }
}

static int add_item(const Item *it)
{
    Item *grown = (Item *)realloc(s_item, (size_t)(s_nitem + 1) * sizeof *grown);
    if (!grown) return 0;
    s_item = grown;
    s_item[s_nitem++] = *it;
    return 1;
}

/* ---- Model files ----------------------------------------------------------------
 *
 * The .mxf files of the packages are appended to the game's archives as the
 * title opens them (xbox_file_hook.h): body and head models to
 * data\char\mdlxbx.big, board models to data\char\brdxbx.big, each a member
 * "data/char/zzm<NN>.mxf" (c0fb archives: magic, header size - 4, count, then
 * per member a 24-bit offset and size and its name; members RefPack, a file
 * that is not is stored in RefPack's literal blocks; data at 128-byte steps).
 * The rider's body / head / board name is pointed at the member while the
 * rider is put together (hook_charload_00106C70). */
#define MF_BODY        0         /* skins: models (mdlxbx.big) */
#define MF_HEAD        1
#define MF_BOARD       2         /* boards: the model (brdxbx.big) */
#define MF_SUIT        3         /* skins: pictures (texxbx.big) */
#define MF_BOOT        4
#define MF_FACE        5
#define MF_HELMET      6
#define MF_PICTURE     7         /* boards: the picture (texxbx.big) */
#define MF_N           8
#define MF_MAX         100
#define ARC_MDL        0
#define ARC_BRD        1
#define ARC_TEX        2

static const char *const k_mf_key[MF_N] = { "body", "head", "board", "suit", "boot", "face", "helmet", "picture" };
static const int k_mf_arc[MF_N] = { ARC_MDL, ARC_MDL, ARC_BRD, ARC_TEX, ARC_TEX, ARC_TEX, ARC_TEX, ARC_TEX };
static const int k_mf_board[MF_N] = { 0, 0, 1, 0, 0, 0, 0, 1 };   /* a board item's, else a skin's */

typedef struct {
    WCHAR path[MAX_PATH];
    int board;                   /* its archive: ARC_MDL, ARC_BRD or ARC_TEX */
    int served;                  /* added to its archive (only then is its name used) */
    uint32_t gname;              /* the guest "|data/char/zzm<NN>.mxf" / "zzt<NN>.xsh", 0 not made yet */
} ModelFile;

static ModelFile s_mf[MF_MAX];
static int s_nmf, s_nmf_kind[3];

static int add_model_file(const WCHAR *dir, const WCHAR *folder, const char *name, int board, const char *pkg)
{
    ModelFile *m;
    WCHAR wname[MAX_PATH], path[MAX_PATH];
    int i;
    if (!name[0] || strchr(name, '\\') || strchr(name, '/') || strstr(name, "..")) return -1;
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, MAX_PATH);
    _snwprintf(path, MAX_PATH, L"%ls\\%ls\\%ls", dir, folder, wname);
    path[MAX_PATH - 1] = 0;
    for (i = 0; i < s_nmf; i++)                      /* the same file for several items: once */
        if (s_mf[i].board == board && !_wcsicmp(s_mf[i].path, path)) return i;
    if (s_nmf >= MF_MAX) {
        fprintf(stderr, "[CUSTOMTEX] %s: more than %d model files in all, %s not used\n", pkg, MF_MAX, name);
        return -1;
    }
    m = &s_mf[s_nmf];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, MAX_PATH);
    _snwprintf(m->path, MAX_PATH, L"%ls\\%ls\\%ls", dir, folder, wname);
    m->path[MAX_PATH - 1] = 0;
    if (GetFileAttributesW(m->path) == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "[CUSTOMTEX] %s: model file %s is missing\n", pkg, name);
        return -1;
    }
    m->board = board;
    m->gname = 0;
    s_nmf_kind[board]++;
    return s_nmf++;
}

/* An item's "model": "mmm", or an object with
 *   "character": "mmm"            one of the game's own character models
 *                                 (k_models), worn in place of the rider's;
 *   skins: "body", "head"         .mxf model files of the package, and
 *          "suit", "boot", "face", "helmet"   .xsh pictures: with any of the
 *                                 pictures the outfit is a whole character of
 *                                 its own, worn in Mix Master Mike's place
 *                                 (his model / pictures where a file is not given);
 *   boards: "board"               the board's .mxf model, "picture" its .xsh. */
static void read_model(const Json *o, const char *pkg, Item *it, const WCHAR *dir, const WCHAR *folder)
{
    const Json *m = json_get(o, "model");
    char name[MAX_PATH];
    int i, k;
    it->model = -1;
    for (k = 0; k < MF_N; k++) it->mf[k] = -1;
    if (!m) return;
    if (m->type == 3) json_text(o, "model", name, sizeof name);
    else if (m->type == 5) json_text(m, "character", name, sizeof name);
    else name[0] = 0;
    if (name[0] && it->kind != K_SKIN) {
        fprintf(stderr, "[CUSTOMTEX] %s: a character model on a %s item is not used\n", pkg, k_kind_type[it->kind]);
    } else if (name[0]) {
        for (i = 0; i < N_MODELS && _stricmp(name, k_models[i]); i++) {}
        if (i < N_MODELS) it->model = i;
        else fprintf(stderr, "[CUSTOMTEX] %s: model \"%s\" is not one of the game's characters\n", pkg, name);
    }
    if (m->type != 5) return;
    for (k = 0; k < MF_N; k++) {
        json_text(m, k_mf_key[k], name, sizeof name);
        if (!name[0]) continue;
        if (k_mf_board[k] != (it->kind == K_BOARD)) {
            fprintf(stderr, "[CUSTOMTEX] %s: \"%s\" on a %s item is not used\n", pkg, k_mf_key[k], k_kind_type[it->kind]);
            continue;
        }
        it->mf[k] = add_model_file(dir, folder, name, k_mf_arc[k], pkg);
    }
}

/* An outfit that is a character of its own: pictures of its own. */
#define OWN_CHARACTER(it) ((it)->model < 0 && ((it)->mf[MF_SUIT] >= 0 || (it)->mf[MF_BOOT] >= 0 || \
                                               (it)->mf[MF_FACE] >= 0 || (it)->mf[MF_HELMET] >= 0))

static int has_model(const Item *it)
{
    int k;
    if (it->model >= 0) return 1;
    for (k = 0; k < MF_N; k++) if (it->mf[k] >= 0) return 1;
    return 0;
}
#define HAS_MODEL(it) has_model(it)

/* A package folder. Format 2: its "items", each an outfit, a board or UI
 * pictures with its own "type", "rider", "outfit" / "board", "name" and
 * "files". Format 1: one item, "type", "rider", "outfit" and "files" at the
 * top (its type, if it has none, from the folder it is in). */
static void load_package(int dir_kind, const char *dir_name, const WCHAR *dir, const WCHAR *folder)
{
    WCHAR path[MAX_PATH];
    char *text, type[16], rider[32];
    Json root;
    const Json *items;
    Pkg p, *grown;
    Item it;
    int i;

    memset(&p, 0, sizeof p);
    _snwprintf(path, MAX_PATH, L"%ls\\%ls\\texture.json", dir, folder);
    path[MAX_PATH - 1] = 0;
    if (!(text = read_file(path, 4u << 20, NULL))) return;
    if (!json_parse(text, &root, 0) || root.type != 5) {
        fprintf(stderr, "[CUSTOMTEX] %ls: texture.json could not be read\n", path);
        json_free(&root);
        free(text);
        return;
    }
    free(text);
    WideCharToMultiByte(CP_UTF8, 0, folder, -1, p.folder, sizeof p.folder, NULL, NULL);
    p.folder[sizeof p.folder - 1] = 0;
    json_text(&root, "title", p.title, sizeof p.title);
    json_text(&root, "author", p.author, sizeof p.author);
    json_text(&root, "description", p.desc, sizeof p.desc);
    json_text(&root, "version", p.version, sizeof p.version);
    if (!p.title[0]) {
        for (i = 0; p.folder[i] && i + 1 < (int)sizeof p.title; i++)
            p.title[i] = (unsigned char)p.folder[i] < 0x80 ? p.folder[i] : '?';
        p.title[i] = 0;
    }
    p.first = s_nitem;
    items = json_get(&root, "items");
    if (items && items->type == 4) {
        for (i = 0; i < items->n; i++) {
            const Json *o = &items->items[i];
            memset(&it, 0, sizeof it);
            json_text(o, "type", type, sizeof type);
            json_text(o, "rider", rider, sizeof rider);
            if ((it.kind = kind_index(type)) < 0) {
                fprintf(stderr, "[CUSTOMTEX] %s: item %d of type \"%s\" skipped\n", p.folder, i, type);
                continue;
            }
            it.rider = rider_index(rider);
            it.slot = json_int(o, it.kind == K_BOARD ? "board" : "outfit", json_int(o, "outfit", 0));
            json_text(o, "name", it.name, sizeof it.name);
            read_model(o, p.folder, &it, dir, folder);
            read_files(json_get(o, "files"), dir, folder, &it);
            it.pkg = s_npkg;
            if ((it.nfile || HAS_MODEL(&it)) && add_item(&it)) p.nitem++;
        }
    } else {
        memset(&it, 0, sizeof it);
        json_text(&root, "type", type, sizeof type);
        json_text(&root, "rider", rider, sizeof rider);
        it.kind = type[0] && kind_index(type) >= 0 ? kind_index(type) : dir_kind;
        if (it.kind < 0) {
            fprintf(stderr, "[CUSTOMTEX] %s: no type (skin, board or ui): skipped\n", p.folder);
            json_free(&root);
            return;
        }
        it.rider = rider_index(rider);
        it.slot = json_int(&root, "outfit", 0);
        read_model(&root, p.folder, &it, dir, folder);
        read_files(json_get(&root, "files"), dir, folder, &it);
        it.pkg = s_npkg;
        if ((it.nfile || HAS_MODEL(&it)) && add_item(&it)) p.nitem++;
    }
    json_free(&root);
    if (!p.nitem) {
        fprintf(stderr, "[CUSTOMTEX] %s: no picture or model to replace in texture.json\n", p.folder);
        return;
    }
    if (!(grown = (Pkg *)realloc(s_pkg, (size_t)(s_npkg + 1) * sizeof *grown))) {
        s_nitem = p.first;
        return;
    }
    s_pkg = grown;
    s_pkg[s_npkg++] = p;
    fprintf(stderr, "[CUSTOMTEX] package \"%s\" (mods\\%s\\%s): %d item%s\n", p.title, dir_name,
            p.folder, p.nitem, p.nitem == 1 ? "" : "s");
    for (i = p.first; i < p.first + p.nitem; i++) {
        const Item *q = &s_item[i];
        s_nkind[q->kind]++;
        if (q->kind == K_UI) {
            int k, slots = 0;
            for (k = p.first; k < p.first + p.nitem; k++) slots |= s_item[k].kind != K_UI;
            fprintf(stderr, "[CUSTOMTEX]   ui pictures (%d files): %s%s\n", q->nfile,
                    !slots ? "always used" : "used while this package is chosen for ",
                    !slots ? "" : q->rider >= 0 ? k_riders[q->rider] : "anyone");
        }
        else
            fprintf(stderr, "[CUSTOMTEX]   %s %s %d%s%s%s (%d files%s%s%s%s%s%s)%s\n",
                    q->rider >= 0 ? k_riders[q->rider] : q->rider == RIDER_ANY ? "every rider's" : "?",
                    q->kind == K_SKIN ? "outfit" : "board", q->slot, q->name[0] ? " \"" : "", q->name,
                    q->name[0] ? "\"" : "", q->nfile, q->model >= 0 ? ", model " : "",
                    q->model >= 0 ? k_models[q->model] : "", q->mf[MF_BODY] >= 0 ? ", body model" : "",
                    q->mf[MF_HEAD] >= 0 ? ", head model" : "", q->mf[MF_BOARD] >= 0 ? ", board model" : "",
                    OWN_CHARACTER(q) ? ", own pictures" : q->mf[MF_PICTURE] >= 0 ? ", picture file" : "",
                    q->rider == -1 ? ": no such rider, never offered" : "");
    }
}

/* ---- Pictures (the package's .xsh) ---------------------------------------- */

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

static void c565(uint32_t c, int *rgb)
{
    rgb[0] = (int)((c >> 11) & 31) * 255 / 31;
    rgb[1] = (int)((c >> 5) & 63) * 255 / 63;
    rgb[2] = (int)(c & 31) * 255 / 31;
}

/* DXT1 (kind 1), DXT3 (3), DXT5 (5) -> BGRA. */
static void dxt_decode(const uint8_t *src, int w, int h, int kind, uint8_t *bgra)
{
    int bw = (w + 3) / 4, bh = (h + 3) / 4, bx, by, i;
    int bs = kind == 1 ? 8 : 16;
    for (by = 0; by < bh; by++)
        for (bx = 0; bx < bw; bx++) {
            const uint8_t *b = src + (size_t)(by * bw + bx) * bs, *col = b + bs - 8;
            uint32_t c0 = rd16(col), c1 = rd16(col + 2), bits = rd32(col + 4);
            int pal[4][3], alpha[16], k, four = c0 > c1 || kind != 1;
            c565(c0, pal[0]);
            c565(c1, pal[1]);
            for (k = 0; k < 3; k++) {
                pal[2][k] = four ? (2 * pal[0][k] + pal[1][k]) / 3 : (pal[0][k] + pal[1][k]) / 2;
                pal[3][k] = four ? (pal[0][k] + 2 * pal[1][k]) / 3 : 0;
            }
            for (i = 0; i < 16; i++) alpha[i] = 255;
            if (kind == 3) {
                for (i = 0; i < 16; i++) alpha[i] = ((b[i / 2] >> (4 * (i & 1))) & 15) * 17;
            } else if (kind == 5) {
                int a0 = b[0], a1 = b[1], t[8];
                uint64_t ab = 0;
                for (k = 0; k < 6; k++) ab |= (uint64_t)b[2 + k] << (8 * k);
                t[0] = a0; t[1] = a1;
                if (a0 > a1) for (k = 2; k < 8; k++) t[k] = ((8 - k) * a0 + (k - 1) * a1) / 7;
                else { for (k = 2; k < 6; k++) t[k] = ((6 - k) * a0 + (k - 1) * a1) / 5; t[6] = 0; t[7] = 255; }
                for (i = 0; i < 16; i++) alpha[i] = t[(ab >> (3 * i)) & 7];
            }
            for (i = 0; i < 16; i++) {
                int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2), ci = (int)((bits >> (2 * i)) & 3);
                uint8_t *d;
                if (x >= w || y >= h) continue;
                d = bgra + ((size_t)y * w + x) * 4;
                d[0] = (uint8_t)pal[ci][2]; d[1] = (uint8_t)pal[ci][1]; d[2] = (uint8_t)pal[ci][0];
                d[3] = (uint8_t)(kind == 1 ? (!four && ci == 3 ? 0 : 255) : alpha[i]);
            }
        }
}

/* Picture `index` of a SHPX bank as BGRA (malloc'd), NULL if it cannot be read. */
static uint8_t *xsh_picture(const uint8_t *d, size_t n, int index, int *pw, int *ph)
{
    uint32_t count, off, fmt, w, h;
    size_t need;
    const uint8_t *px;
    uint8_t *out;
    if (n < 16 || memcmp(d, "SHPX", 4)) return NULL;
    count = rd32(d + 8);
    if (index < 0 || (uint32_t)index >= count || 24u + 8u * (uint32_t)index > n) return NULL;
    off = rd32(d + 20 + 8 * index);
    if (off + 16u > n) return NULL;
    fmt = d[off];
    w = rd16(d + off + 4);
    h = rd16(d + off + 6);
    if (!w || !h || w > 8192 || h > 8192) return NULL;
    px = d + off + 16;
    need = fmt == 0x60 ? (size_t)((w + 3) / 4) * ((h + 3) / 4) * 8
         : (fmt == 0x61 || fmt == 0x62) ? (size_t)((w + 3) / 4) * ((h + 3) / 4) * 16
         : fmt == 0x7D ? (size_t)w * h * 4 : 0;
    if (!need || off + 16u + need > n) return NULL;
    if (!(out = (uint8_t *)malloc((size_t)w * h * 4))) return NULL;
    if (fmt == 0x7D) memcpy(out, px, (size_t)w * h * 4);     /* BGRA, linear */
    else dxt_decode(px, (int)w, (int)h, fmt == 0x60 ? 1 : fmt == 0x61 ? 3 : 5, out);
    *pw = (int)w;
    *ph = (int)h;
    return out;
}


/* Item i's pictures to the pump (owner i + 1). */
static void activate(int i)
{
    Item *it = &s_item[i];
    const Pkg *p = &s_pkg[it->pkg];
    int f, t, k, shown = 0;
    for (f = 0; f < it->nfile; f++) {
        size_t n = 0;
        uint8_t *d = (uint8_t *)read_file(it->files[f].file, 256u << 20, &n);
        if (!d) {
            fprintf(stderr, "[CUSTOMTEX] \"%s\": %ls could not be read\n", p->title, it->files[f].file);
            it->broken = 1;
            continue;
        }
        for (t = 0; t < it->files[f].ntex; t++) {
            const PkgTex *pt = &it->files[f].tex[t];
            int w = 0, h = 0, pic;
            uint8_t *bgra = xsh_picture(d, n, pt->index, &w, &h);
            if (!bgra) {
                fprintf(stderr, "[CUSTOMTEX] \"%s\": picture %d of %ls could not be read\n",
                        p->title, pt->index, it->files[f].file);
                it->broken = 1;
                continue;
            }
            pic = modtex_put((uint32_t)i + 1u, pt->keys[0], pt->gw, pt->gh, -1, bgra, w, h);
            for (k = 1; pic >= 0 && k < pt->nkeys; k++)
                modtex_put((uint32_t)i + 1u, pt->keys[k], pt->gw, pt->gh, pic, NULL, 0, 0);
            if (pic >= 0) shown++;
            free(bgra);
        }
        free(d);
    }
    fprintf(stderr, "[CUSTOMTEX] \"%s\" %s in use: %d pictures\n", p->title, it->name[0] ? it->name : "", shown);
}

/* ---- Choices ---------------------------------------------------------------- */

static int s_skin[N_RIDERS][N_OUTFITS];    /* package, -1 the game's own */
static int s_board[N_RIDERS][N_BOARDS];
static int *s_override;                    /* the list's slot being tried, NULL none */
static int s_override_pkg = -1;

/* Item i serves a rider's outfit / board (slot from 0). Skin items of
 * outfit 0 (heads, helmets) serve every outfit. */
static int item_fits(const Item *it, int kind, int rider, int slot)
{
    if (it->kind != kind || (it->rider != rider && it->rider != RIDER_ANY)) return 0;
    return it->slot == slot + 1 || (kind == K_SKIN && it->slot == 0);
}

static int pkg_fits(int pkg, int kind, int rider, int slot)
{
    int i;
    for (i = s_pkg[pkg].first; i < s_pkg[pkg].first + s_pkg[pkg].nitem; i++)
        if (item_fits(&s_item[i], kind, rider, slot)) return 1;
    return 0;
}

/* The name a package shows for a rider's outfit / board: its item's own
 * name, else the package's title. */
static const char *pkg_name(int pkg, int kind, int rider, int slot)
{
    int i;
    for (i = s_pkg[pkg].first; i < s_pkg[pkg].first + s_pkg[pkg].nitem; i++)
        if (s_item[i].kind == kind && (s_item[i].rider == rider || s_item[i].rider == RIDER_ANY) &&
            (s_item[i].slot == slot + 1 || (kind == K_SKIN && s_item[i].slot == 0)) && s_item[i].name[0])
            return s_item[i].name;
    return s_pkg[pkg].title;
}

static int choices_path(WCHAR *out, int tmp)
{
    WCHAR dir[MAX_PATH];
    size_t i;
    if (!xbox_translate_path("U:\\custom_texture_choices.json", out, MAX_PATH)) return 0;
    if (tmp) wcscat_s(out, MAX_PATH, L".tmp");
    wcscpy_s(dir, MAX_PATH, out);              /* the folders, if there is no save yet */
    for (i = 3; dir[i]; i++)
        if (dir[i] == L'\\' || dir[i] == L'/') { WCHAR c = dir[i]; dir[i] = 0; CreateDirectoryW(dir, NULL); dir[i] = c; }
    return 1;
}

static int find_pkg(const char *folder)
{
    int i;
    for (i = 0; i < s_npkg; i++)
        if (!_stricmp(s_pkg[i].folder, folder)) return i;
    return -1;
}

static void choices_load(void)
{
    WCHAR path[MAX_PATH];
    char *text;
    Json root;
    int r, s, kind;
    for (r = 0; r < N_RIDERS; r++) {
        for (s = 0; s < N_OUTFITS; s++) s_skin[r][s] = -1;
        for (s = 0; s < N_BOARDS; s++) s_board[r][s] = -1;
    }
    if (!choices_path(path, 0) || !(text = read_file(path, 1u << 20, NULL))) return;
    if (json_parse(text, &root, 0) && root.type == 5) {
        for (kind = K_SKIN; kind <= K_BOARD; kind++) {
            const Json *o = json_get(&root, kind == K_SKIN ? "skins" : "boards");
            int i;
            for (i = 0; o && o->type == 5 && i < o->n; i++) {
                char name[32];
                int slot = 0, pkg;
                if (o->items[i].type != 3 || sscanf(o->keys[i], "%31s %d", name, &slot) != 2) continue;
                r = rider_index(name);
                pkg = find_pkg(o->items[i].str);
                if (r < 0 || pkg < 0 || !pkg_fits(pkg, kind, r, slot - 1)) continue;
                if (kind == K_SKIN && slot >= 1 && slot <= N_OUTFITS) s_skin[r][slot - 1] = pkg;
                if (kind == K_BOARD && slot >= 1 && slot <= N_BOARDS) s_board[r][slot - 1] = pkg;
            }
        }
    }
    json_free(&root);
    free(text);
}

static void json_put_str(FILE *f, const char *s)
{
    fputc('"', f);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') fputc('\\', f);
        if ((unsigned char)*s < 0x20) continue;
        fputc(*s, f);
    }
    fputc('"', f);
}

static void choices_save(void)
{
    WCHAR path[MAX_PATH], tmp[MAX_PATH];
    FILE *f;
    int r, s, kind, first;
    if (!choices_path(path, 0) || !choices_path(tmp, 1) || !(f = _wfopen(tmp, L"wb"))) return;
    fprintf(f, "{\n");
    for (kind = K_SKIN; kind <= K_BOARD; kind++) {
        fprintf(f, "  \"%s\": {", kind == K_SKIN ? "skins" : "boards");
        first = 1;
        for (r = 0; r < N_RIDERS; r++)
            for (s = 0; s < (kind == K_SKIN ? N_OUTFITS : N_BOARDS); s++) {
                int pkg = kind == K_SKIN ? s_skin[r][s] : s_board[r][s];
                if (pkg < 0) continue;
                fprintf(f, "%s\n    \"%s %d\": ", first ? "" : ",", k_riders[r], s + 1);
                json_put_str(f, s_pkg[pkg].folder);
                first = 0;
            }
        fprintf(f, "%s}%s\n", first ? "" : "\n  ", kind == K_SKIN ? "," : "");
    }
    fprintf(f, "}\n");
    if (fclose(f) == 0) MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
}

/* Every item that should be in use is, and no other: the UI ones, the ones
 * of the chosen packages for the outfits and boards they were chosen for,
 * and the one being tried in the list. */
static void want_slot(char *want, int pkg, int kind, int rider, int slot)
{
    int i;
    if (pkg < 0) return;
    for (i = s_pkg[pkg].first; i < s_pkg[pkg].first + s_pkg[pkg].nitem; i++)
        if (s_item[i].nfile && item_fits(&s_item[i], kind, rider, slot)) want[i] = 1;   /* pictures only */
}

/* A package with outfits or boards in it (not only UI pictures). */
static int pkg_has_slots(int pkg)
{
    int i;
    for (i = s_pkg[pkg].first; i < s_pkg[pkg].first + s_pkg[pkg].nitem; i++)
        if (s_item[i].kind != K_UI) return 1;
    return 0;
}

static void apply(void)
{
    int i, r, s, p, changed = 0;
    char *want, *chosen;
    if (!s_nitem || !(want = (char *)calloc((size_t)s_nitem, 1))) return;
    /* chosen[pkg * (N_RIDERS + 1) + rider]: the package is chosen for one of the
     * rider's outfits or boards; [.. + N_RIDERS]: for anyone's. */
    if (!(chosen = (char *)calloc((size_t)(s_npkg + 1) * (N_RIDERS + 1), 1))) { free(want); return; }
    for (r = 0; r < N_RIDERS; r++) {
        for (s = 0; s < N_OUTFITS; s++) {
            p = s_override == &s_skin[r][s] ? s_override_pkg : s_skin[r][s];
            want_slot(want, p, K_SKIN, r, s);
            if (p >= 0 && p < s_npkg) chosen[p * (N_RIDERS + 1) + r] = chosen[p * (N_RIDERS + 1) + N_RIDERS] = 1;
        }
        for (s = 0; s < N_BOARDS; s++) {
            p = s_override == &s_board[r][s] ? s_override_pkg : s_board[r][s];
            want_slot(want, p, K_BOARD, r, s);
            if (p >= 0 && p < s_npkg) chosen[p * (N_RIDERS + 1) + r] = chosen[p * (N_RIDERS + 1) + N_RIDERS] = 1;
        }
    }
    /* UI pictures: always, unless their package has outfits or boards too
     * (a character's banner in the menus): then while one of them is chosen,
     * for the item's "rider" if it names one (that rider's banner), else for
     * anyone. */
    for (i = 0; i < s_nitem; i++)
        if (s_item[i].kind == K_UI) {
            int r = s_item[i].rider >= 0 && s_item[i].rider < N_RIDERS ? s_item[i].rider : N_RIDERS;
            want[i] = !pkg_has_slots(s_item[i].pkg) || chosen[s_item[i].pkg * (N_RIDERS + 1) + r];
        }
    free(chosen);
    for (i = 0; i < s_nitem; i++) {
        if (want[i] == s_item[i].active) continue;
        if (want[i]) activate(i);
        else {
            modtex_drop((uint32_t)i + 1u);
            fprintf(stderr, "[CUSTOMTEX] \"%s\" %s no longer in use\n", s_pkg[s_item[i].pkg].title, s_item[i].name);
        }
        s_item[i].active = want[i];
        changed = 1;
    }
    free(want);
    if (changed) modtex_commit();
}

/* ---- Character and board models ---------------------------------------------- */

#define CHAR_DESC      0x494u    /* character: its record */
#define DESC_SIZE      0x98u
#define D_BOARD        0x60u
#define D_SUIT         0x64u
#define D_BODY         0x68u
#define D_HEADTEX      0x6Cu
#define D_HEAD         0x70u
#define MMM_SUIT       84u       /* mmm1_suit / mmm1_boot */
#define NAMES_BODY     0x1C1240u /* the model names: 13 bodies, 13 heads */
#define NAMES_HEAD     0x1C1274u
#define NAME_BOARD     0x1C181Cu /* board.mxf */
#define NAMES_SUIT     0x1C12A8u /* suit / boot pictures, two per +0x64 */
#define NAMES_FACE     0x1C1560u /* head / helmet pictures, two per +0x6C */
#define NAMES_PICTURE  0x1C15D0u /* board pictures, one per +0x60 */
#define LOAD_PICTURE   0x04u
#define LOAD_SUIT      0x08u
#define LOAD_WHAT      0xDu      /* 0x106C70's third argument, its second byte */
#define LOAD_MODELS    0x01u
#define LOAD_BOARD     0x02u
#define LOAD_HEAD      0x10u     /* (0x20: the outfit / board screen's reload, the rider kept;
                                  * it must stay: without it that screen shows no change) */

uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);   /* kernel: guest heap */
void sub_00106C70(void);

/* The item of the package chosen for a rider's outfit / board (from 0), or
 * of the one being tried in the list, that changes its model; NULL none. */
static const Item *slot_item(int kind, int rider, int slot)
{
    int *c = kind == K_SKIN ? &s_skin[rider][slot] : &s_board[rider][slot];
    int pkg = s_override == c ? s_override_pkg : *c, i;
    if (pkg < 0) return NULL;
    for (i = s_pkg[pkg].first; i < s_pkg[pkg].first + s_pkg[pkg].nitem; i++)
        if (item_fits(&s_item[i], kind, rider, slot) &&
            (kind == K_SKIN ? HAS_MODEL(&s_item[i]) : s_item[i].mf[MF_BOARD] >= 0))
            return &s_item[i];
    return NULL;
}

static int item_key(const Item *it) { return it ? (int)(it - s_item) : -1; }

/* The guest name of a model file's member, made on first use; 0 when the
 * file is not in its archive (the rider keeps the game's own model). */
static uint32_t mf_name(int id)
{
    ModelFile *m = &s_mf[id];
    char text[32];
    int k;
    if (!m->served) return 0;
    if (!m->gname && (m->gname = xbox_HeapAlloc(32, 16)) != 0) {
        _snprintf(text, sizeof text, m->board == ARC_TEX ? "|data/char/zzt%02d.xsh" : "|data/char/zzm%02d.mxf", id);
        text[sizeof text - 1] = 0;
        for (k = 0; k < 32; k++) MEM8(m->gname + (uint32_t)k) = (uint8_t)text[k];
    }
    return m->gname;
}

/* The characters wearing a model: the record the game gave them and ours
 * (a copy, for a character model), and what they wear (item_key). */
static struct { uint32_t ch, orig, copy, handle; int skin, board, pending, shown, want, loading, kicked, reanim; } s_worn[64];

/* When an outfit or board screen last ran its update (every frame while it is
 * up). No model loads while one is up: a model swapped under the outfit
 * screen's rider crashes its draw (0x1033D0), so the change waits for
 * character select (hook_feride_0007FA00). */
static ULONGLONG s_dressing_at;
static uint32_t s_dressing_screen;   /* the outfit / board screen while it is up (until its destructor) */
/* The outfit area (the outfit / board screens and their customize screens,
 * over the 3D scene with the riders on their platforms) has no room for a
 * model load: one there leaves the rider without parts. It counts as up from
 * the outfit / board screen's first update until the screen that was up
 * before it (character select) updates again. */
static int s_area;
static uint32_t s_area_home, s_last_vt;
/* Set when the menus' first loads are done (the game deletes its model
 * stream then). A model loaded in the menus after that comes out with no
 * parts (an invisible rider), wherever it is loaded, so after it a model
 * change waits for the race. */
static int s_menus_settled;
static int dressing(void)
{
    return s_menus_settled || s_area || s_dressing_screen || (s_dressing_at && GetTickCount64() - s_dressing_at < 300u);
}


/* 0x106C70 (thiscall, character at [esp + 4]): a rider is about to be put
 * together from [character + 0x494]. */
/* The loader's model stream works (a real object, its vtable in .rdata and its
 * "load" slot in .text). On the outfit / board screens it is not there: a model
 * asked for there never finishes, and the screen keeps polling it. */
static int stream_ok(uint32_t s)
{
    uint32_t v, f;
    if (s < 0x1000u) return 0;
    v = MEM32(s);
    /* 0x1A7368: the stream that loads models (character select, the game's
     * first load). The outfit screen's own (0x1A7328) takes the request but
     * never finishes it. */
    if (v != 0x001A7368u) return 0;
    f = MEM32(v + 0x3Cu);
    return f >= 0x00011000u && f < 0x00166F80u;
}

/* 0x106C70 (the front end's loads, put on later: 0x1073D0) and 0x107200
 * (the race's, at once) take the same arguments: the character, 0/1, the
 * flags (LOAD_WHAT). */
void sub_00107200(void);
void sub_00109AC0(void);
#define CHAR_MODELS 0x7CCu   /* the character's model arena: bump-allocated, reset by 0x109AC0 */
static void charload(void (*orig)(void), int sync)
{
    uint32_t ch = MEM32(g_esp + 4u), d, src, rec, suit, b, k, at_addr[MF_N], was[MF_N];
    const Item *skin = NULL, *board = NULL;
    int i, at = -1, free_at = -1, rider = -1, outfit = -1, n = 0, model, live, at_once = 0, same;

    if (!s_npkg || ch < 0x1000u || (d = MEM32(ch + CHAR_DESC)) < 0x1000u) { orig(); return; }
    for (i = 0; i < (int)(sizeof s_worn / sizeof s_worn[0]); i++) {
        if (s_worn[i].ch == ch) at = i;
        else if (!s_worn[i].ch && free_at < 0) free_at = i;
    }
    src = at >= 0 && s_worn[at].copy && d == s_worn[at].copy ? s_worn[at].orig : d;   /* loaded again with ours on */
    suit = MEM32(src + D_SUIT);
    if (suit < N_RIDERS * N_OUTFITS && MEM32(src + D_BODY) < N_RIDERS) {   /* not the cheat's Mix Master Mike */
        rider = (int)(suit / N_OUTFITS);
        outfit = (int)(suit % N_OUTFITS);
        skin = slot_item(K_SKIN, rider, outfit);
    }
    b = MEM32(src + D_BOARD);
    if (b < N_RIDERS * N_BOARDS) board = slot_item(K_BOARD, (int)(b / N_BOARDS), (int)(b % N_BOARDS));
    if (!skin && !board && at < 0) { orig(); return; }
    if (at < 0) {
        static int next;                 /* full (every race's riders are new): the oldest goes */
        at = free_at >= 0 ? free_at : next++ % (int)(sizeof s_worn / sizeof s_worn[0]);
        memset(&s_worn[at], 0, sizeof s_worn[at]);
        s_worn[at].ch = ch;
        s_worn[at].skin = s_worn[at].board = -1;
        s_worn[at].shown = -1;
    }
    live = sync || (stream_ok(MEM32(g_ecx + 8u)) && !dressing());
    /* In the menus, once their first loads are done, the front end's own
     * loads (0x106C70) give a model with no parts. A model change there is
     * put together at once instead, the way a race does it (0x107200: the
     * files read by name, the rider built, same arguments), and the front end
     * is told no load is pending (-1). */
    /* Any other load of a rider wearing a mod there (the board screen asks
     * twice for one board change, and needs the second, its own, to be a
     * real load) stays the front end's, with the package's files in the
     * game's names: without them it put the game's own board back on. */
    same = item_key(skin) == s_worn[at].skin && item_key(board) == s_worn[at].board && !s_worn[at].want;
    if (!sync && s_menus_settled && !same) {
        orig = sub_00107200;
        sync = 1;
        live = 1;
        at_once = 1;
    } else if (!sync && s_menus_settled && (skin || board)) {
        static int said;
        if (!said++) fprintf(stderr, "[CUSTOMTEX] character 0x%08X: menu load (flags 0x%02X) with a mod on: the front end's, with the package's files\n",
                             ch, MEM8(g_esp + LOAD_WHAT));
        live = 1;
    }

    /* A character model: a copy of the record with its numbers. */
    model = skin ? (OWN_CHARACTER(skin) ? MODEL_MMM : skin->model) : -1;   /* own: in Mix Master Mike's place */
    if (!live) model = s_worn[at].shown;     /* no model can load here: the one on show stays */
    if (model >= 0 && (s_worn[at].copy || (s_worn[at].copy = xbox_HeapAlloc(DESC_SIZE, 16)) != 0)) {
        for (k = 0; k < DESC_SIZE; k += 4) MEM32(s_worn[at].copy + k) = MEM32(src + k);
        s_worn[at].orig = src;
        MEM32(s_worn[at].copy + D_BODY) = (uint32_t)model;
        MEM32(s_worn[at].copy + D_HEAD) = (uint32_t)model;
        MEM32(s_worn[at].copy + D_HEADTEX) = (uint32_t)model;
        MEM32(s_worn[at].copy + D_SUIT) = model == MODEL_MMM ? MMM_SUIT : (uint32_t)(model * N_OUTFITS + outfit);
        MEM32(ch + CHAR_DESC) = s_worn[at].copy;
    } else if (s_worn[at].copy && d == s_worn[at].copy) {
        MEM32(ch + CHAR_DESC) = src;                                    /* the game's own record again */
    }
    rec = MEM32(ch + CHAR_DESC);

    /* What changed is loaded (the outfit screen asks only for the suit). */
    if (!live) {
        /* The outfit / board screen: the suit and pictures only. The change is
         * kept for the next load that can take models (character select, race). */
        if (item_key(skin) != s_worn[at].skin || item_key(board) != s_worn[at].board) {
            static int said;
            s_worn[at].want = 1;            /* loaded at character select (hook_feride_0007FA00) */
            s_worn[at].kicked = 0;
            if (!said++) fprintf(stderr, "[CUSTOMTEX] models can't load in the menus now: the model change shows in the race\n");
        }
        orig();
        return;
    }
    /* A change is loaded whole, and asked again until a load of it is put on:
     * the screen's own reload that follows cancels the one before it. */
    if (item_key(skin) != s_worn[at].skin || item_key(board) != s_worn[at].board) { s_worn[at].want = 1; s_worn[at].kicked = 0; }
    if (s_worn[at].want) {
        MEM8(g_esp + LOAD_WHAT) |= LOAD_MODELS | LOAD_HEAD | LOAD_BOARD | LOAD_SUIT | LOAD_PICTURE;
        s_worn[at].pending = !sync;
    }
    if (MEM8(g_esp + LOAD_WHAT) & LOAD_MODELS) {
        s_worn[at].loading = model;
        if (sync) { s_worn[at].shown = model; s_worn[at].want = 0; }
    }
    if (item_key(skin) != s_worn[at].skin) {
        if (skin)
            fprintf(stderr, "[CUSTOMTEX] %s outfit %d wears \"%s\"%s%s%s%s (character 0x%08X, record 0x%08X: "
                            "board %u suit %u body %u head %u/%u)\n", k_riders[rider], outfit + 1, s_pkg[skin->pkg].title,
                    model >= 0 ? ": model " : "", model >= 0 ? k_models[model] : "",
                    skin->mf[MF_BODY] >= 0 ? ", body file" : "", skin->mf[MF_HEAD] >= 0 ? ", head file" : "",
                    ch, src, b, suit, MEM32(src + D_BODY), MEM32(src + D_HEADTEX), MEM32(src + D_HEAD));
        else
            fprintf(stderr, "[CUSTOMTEX] character 0x%08X: the rider's own model again\n", ch);
    }
    if (item_key(board) != s_worn[at].board) {
        if (board)
            fprintf(stderr, "[CUSTOMTEX] %s board %u: the model of \"%s\" (character 0x%08X)\n",
                    k_riders[b / N_BOARDS], b % N_BOARDS + 1, s_pkg[board->pkg].title, ch);
        else
            fprintf(stderr, "[CUSTOMTEX] character 0x%08X: the game's own board model again\n", ch);
    }
    s_worn[at].skin = item_key(skin);
    s_worn[at].board = item_key(board);

    /* Package files: the names are the package's members while it loads. */
    {
        uint32_t ix[MF_N];
        int k;
        ix[MF_BODY] = NAMES_BODY + 4u * MEM32(rec + D_BODY);
        ix[MF_HEAD] = NAMES_HEAD + 4u * MEM32(rec + D_HEAD);
        ix[MF_BOARD] = NAME_BOARD;
        ix[MF_SUIT] = NAMES_SUIT + 8u * MEM32(rec + D_SUIT);
        ix[MF_BOOT] = ix[MF_SUIT] + 4u;
        ix[MF_FACE] = NAMES_FACE + 8u * MEM32(rec + D_HEADTEX);
        ix[MF_HELMET] = ix[MF_FACE] + 4u;
        ix[MF_PICTURE] = NAMES_PICTURE + 4u * MEM32(rec + D_BOARD);
        for (k = 0; k < MF_N; k++) {
            const Item *it = k_mf_board[k] ? board : skin;
            uint32_t g;
            if (!it || it->mf[k] < 0) continue;
            if ((k == MF_BODY || k == MF_HEAD) && MEM32(rec + (k == MF_BODY ? D_BODY : D_HEAD)) >= N_MODELS) continue;
            if ((k == MF_SUIT || k == MF_BOOT) && MEM32(rec + D_SUIT) > MMM_SUIT) continue;
            if ((k == MF_FACE || k == MF_HELMET) && MEM32(rec + D_HEADTEX) >= N_MODELS) continue;
            if (k == MF_PICTURE && MEM32(rec + D_BOARD) >= N_RIDERS * N_BOARDS + 2u) continue;
            if (!(g = mf_name(it->mf[k]))) continue;
            at_addr[n] = ix[k];
            was[n] = MEM32(ix[k]);
            MEM32(ix[k]) = g;
            n++;
        }
    }
    if (at_once) {
        /* The model is built from the start of the character's arena: a
         * build on top of the one there (the game only builds once per
         * character) runs past its end. 0x109AC0 frees the parts' vertex
         * buffers and resets it (thiscall, plain ret). */
        uint32_t esp0 = g_esp, ecx0 = g_ecx;
        g_ecx = ch + CHAR_MODELS;
        PUSH32(g_esp, 0);
        sub_00109AC0();
        g_esp = esp0;
        g_ecx = ecx0;
    }
    orig();
    for (i = n - 1; i >= 0; i--) MEM32(at_addr[i]) = was[i];
    if (at_once) {
        g_eax = 0xFFFFFFFFu;             /* 0x106C70's "no load": nothing for the front end to poll */
        s_worn[at].pending = 0;
        s_worn[at].reanim = 1;           /* the rebuild reset its animation: hook_feride_0007FA00 starts it again */
        fprintf(stderr, "[CUSTOMTEX] character 0x%08X: model put together at once in the menus (record 0x%08X: body %u head %u)\n",
                ch, rec, MEM32(rec + D_BODY), MEM32(rec + D_HEAD));
    } else if (s_worn[at].pending) {
        s_worn[at].handle = g_eax;
        fprintf(stderr, "[CUSTOMTEX] character 0x%08X: model change loading (load %d, record 0x%08X: body %u head %u)\n",
                ch, (int)g_eax, rec, MEM32(rec + D_BODY), MEM32(rec + D_HEAD));
    }
}

void hook_charload_00106C70(void);
void hook_charload_00106C70(void) { charload(sub_00106C70, 0); }

void hook_raceload_00107200(void);
void hook_raceload_00107200(void) { s_menus_settled = 0; s_area = 0; charload(sub_00107200, 1); }   /* the menus load afresh after the race */

/* 0x7FA00, a front-end rider's update (thiscall, each frame; reached only
 * through its vtable): a model change chosen on the outfit screen, where models
 * can't load, is loaded once the front end's loader takes models again
 * (character select) -- +0x148 set, the update reloads the rider at once. */
static int guest_ok(uint32_t a) { return (a >= 0x1000u && a < 0x08C00000u) || (a >= 0x80001000u && a < 0x88C00000u); }

/* 0x12A200, the model stream's deleting destructor (thiscall, its flags; ret 4;
 * reached only through its vtable). Opening the outfit / board screen deletes
 * the front-end loader's model streams (+8, +0xC), and character select does
 * not make them again: no model could load in the menus until a race. With
 * model mods they are kept (a few kilobytes), so the menus load models. */
void sub_0012A200(void);
void hook_streamdel_0012A200(void);
void hook_streamdel_0012A200(void)
{
    uint32_t obj = g_ecx, g, fe, L;
    if (s_nmf_kind[ARC_MDL] || s_nmf_kind[ARC_BRD]) {
        g = MEM32(GAME_GLOBALS);
        if (guest_ok(g) && guest_ok(fe = MEM32(g + 0x730u)) && guest_ok(L = MEM32(fe + 0x14u)) &&
            (obj == MEM32(L + 8u) || obj == MEM32(L + 0xCu))) {
            static int said;
            if (!said++) fprintf(stderr, "[CUSTOMTEX] the menus' model stream 0x%08X kept; from here model changes show in the race\n", obj);
            s_menus_settled = 1;
            g_eax = obj;
            g_esp += 8;                      /* ret 4 */
            return;
        }
    }
    g_ecx = obj;
    sub_0012A200();
}

/* 0x87B20 / 0x88CC0, the outfit / board screen's deleting destructors
 * (through its vtable only): the screen is gone, models may load again. */
static void screen_gone(uint32_t self)
{
    if (self && self == s_dressing_screen) {
        s_dressing_screen = 0;
        s_dressing_at = 0;
        if (s_nmf) fprintf(stderr, "[CUSTOMTEX] outfit / board screen closed: model changes load\n");
    }
}
void sub_00087B20(void);
void sub_00088CC0(void);
void hook_outfitdel_00087B20(void);
void hook_outfitdel_00087B20(void) { uint32_t self = g_ecx; screen_gone(self); g_ecx = self; sub_00087B20(); }
void hook_boarddel_00088CC0(void);
void hook_boarddel_00088CC0(void) { uint32_t self = g_ecx; screen_gone(self); g_ecx = self; sub_00088CC0(); }

void sub_0007FA00(void);
void hook_feride_0007FA00(void);
void hook_feride_0007FA00(void)
{
    uint32_t self = g_ecx, ch = self >= 0x1000u ? MEM32(self + 0x98u) : 0, g, fe, L;   /* +0x98: its character (0x106C70's) */
    int i;
    static int said;
    if (!said++) fprintf(stderr, "[CUSTOMTEX] front-end rider update reached (0x%08X, character 0x%08X)\n", self, ch);
    /* A model rebuilt at once in the menus starts with no animation (its
     * pose at rest: the rider sunk into the platform). +0x90 is the
     * animation state played, +0x91 the one wanted: a different +0x90 has
     * this update start the wanted one again. */
    for (i = 0; ch && i < (int)(sizeof s_worn / sizeof s_worn[0]); i++) {
        if (s_worn[i].ch != ch || !s_worn[i].reanim) continue;
        s_worn[i].reanim = 0;
        MEM8(self + 0x90u) = (uint8_t)(MEM8(self + 0x91u) ^ 0x80u);
    }
    for (i = 0; s_npkg && ch && i < (int)(sizeof s_worn / sizeof s_worn[0]); i++) {
        if (s_worn[i].ch != ch || !s_worn[i].want || s_worn[i].kicked) continue;
        if (dressing()) break;               /* back at character select first */
        g = MEM32(GAME_GLOBALS);
        if (guest_ok(g) && guest_ok(fe = MEM32(g + 0x730u)) && guest_ok(L = MEM32(fe + 0x14u)) &&
            guest_ok(MEM32(L + 8u)) && stream_ok(MEM32(L + 8u))) {
            s_worn[i].kicked = 1;
            MEM8(self + 0x148u) = 1;
            fprintf(stderr, "[CUSTOMTEX] character 0x%08X: reloaded for its model change\n", ch);
        }
        break;
    }
    g_ecx = self;
    sub_0007FA00();
}

/* 0x1073D0 (thiscall loader, the load): a load put on its rider -- the log
 * says when a model change gets there. */
void sub_001073D0(void);
void hook_apply_001073D0(void);
void hook_apply_001073D0(void)
{
    uint32_t h = MEM32(g_esp + 4u);
    int i;
    for (i = 0; i < (int)(sizeof s_worn / sizeof s_worn[0]); i++)
        if (s_worn[i].ch && s_worn[i].pending && s_worn[i].handle == h) {
            s_worn[i].pending = 0;
            s_worn[i].want = 0;
            s_worn[i].shown = s_worn[i].loading;
            fprintf(stderr, "[CUSTOMTEX] character 0x%08X: model change put on (load %d, record 0x%08X: body %u head %u)\n",
                    s_worn[i].ch, (int)h, MEM32(s_worn[i].ch + CHAR_DESC), MEM32(MEM32(s_worn[i].ch + CHAR_DESC) + D_BODY),
                    MEM32(MEM32(s_worn[i].ch + CHAR_DESC) + D_HEAD));
        }
    sub_001073D0();
}

/* The outfit / board screen's rider shows the focused entry's model: when
 * the choice changes (made, or tried in the list) the rider is put together
 * again (+0x148 the outfit, +0x147 the board: 0x7EB30 / 0x7EB10). */
static uint32_t screen_char(uint32_t self);

static void model_preview(uint32_t self, int kind, int rider, int slot)
{
    static struct { uint32_t ch; int key; } seen[2][4];
    int player = (int)(int8_t)MEM8(self + 0x27u), key;
    uint32_t ch = screen_char(self);
    if (player < 0 || player > 3 || rider < 0 || slot < 0 || ch < 0x1000u) return;
    key = item_key(slot_item(kind, rider, slot));
    if (seen[kind][player].ch == ch && seen[kind][player].key != key)
        MEM8(ch + (kind == K_SKIN ? 0x148u : 0x147u)) = 1;
    seen[kind][player].ch = ch;
    seen[kind][player].key = key;
}

/* ---- The archives, with the model files ------------------------------------------ */

static uint32_t rdbe(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | *p++; return v; }
static void wrbe(uint8_t *p, uint32_t v, int n) { while (n--) { p[n] = (uint8_t)v; v >>= 8; } }

static int ends_with_ci(const char *s, const char *tail)
{
    size_t a = strlen(s), b = strlen(tail), i;
    if (a < b) return 0;
    for (i = 0; i < b; i++) {
        char x = s[a - b + i], y = tail[i];
        if (x == '/') x = '\\';
        if ((x | 0x20) != (y | 0x20)) return 0;
    }
    return 1;
}

static int archive_match(const char *xbox_path)
{
    return (s_nmf_kind[ARC_MDL] && ends_with_ci(xbox_path, "\\data\\char\\mdlxbx.big")) ||
           (s_nmf_kind[ARC_BRD] && ends_with_ci(xbox_path, "\\data\\char\\brdxbx.big")) ||
           (s_nmf_kind[ARC_TEX] && ends_with_ci(xbox_path, "\\data\\char\\texxbx.big"));
}

/* The archive with the package files of its kind appended; NULL: the game's
 * own. mdlxbx.big and brdxbx.big are c0fb (24-bit offsets and sizes),
 * texxbx.big is BIGF ("BIGF", size, count, header size, then per member a
 * 32-bit offset and size and its name; all big-endian). Members are RefPack,
 * a file that is not is stored in RefPack's literal blocks; data at 128-byte
 * steps. */
static void *archive_rewrite(const char *xbox_path, const void *data, uint32_t size, uint32_t *out_size)
{
    const uint8_t *d = (const uint8_t *)data;
    int arc = ends_with_ci(xbox_path, "\\data\\char\\brdxbx.big") ? ARC_BRD
            : ends_with_ci(xbox_path, "\\data\\char\\texxbx.big") ? ARC_TEX : ARC_MDL;
    int bigf = arc == ARC_TEX, osz = bigf ? 4 : 3, n, m = 0, i, ids[MF_MAX];
    uint8_t *add[MF_MAX], *out = NULL;
    size_t addn[MF_MAX], hdr, pos, q, total;
    uint32_t *off, *len;
    const char **nm;
    char names[MF_MAX][24];

    if (bigf ? size < 16 || memcmp(d, "BIGF", 4) : size < 6 || d[0] != 0xC0 || d[1] != 0xFB) return NULL;
    n = bigf ? (int)rdbe(d + 8, 4) : (int)rdbe(d + 4, 2);
    if (n <= 0 || n > 4096) return NULL;
    off = (uint32_t *)malloc((size_t)n * sizeof *off);
    len = (uint32_t *)malloc((size_t)n * sizeof *len);
    nm = (const char **)malloc((size_t)n * sizeof *nm);
    if (!off || !len || !nm) goto fail;
    for (q = bigf ? 16 : 6, i = 0; i < n; i++) {                /* the game's members */
        if (q + 2 * (size_t)osz + 1 > size) goto fail;
        off[i] = rdbe(d + q, osz);
        len[i] = rdbe(d + q + osz, osz);
        nm[i] = (const char *)d + q + 2 * osz;
        q += 2 * (size_t)osz;
        while (q < size && d[q]) q++;
        if (++q > size || (uint64_t)off[i] + len[i] > size) goto fail;
    }
    for (i = 0; i < s_nmf; i++) {                               /* ours */
        size_t fl = 0, w, p;
        uint8_t *f;
        if (s_mf[i].board != arc) continue;
        if (!(f = (uint8_t *)read_file(s_mf[i].path, 15u << 20, &fl))) {
            fprintf(stderr, "[CUSTOMTEX] package file %ls could not be read\n", s_mf[i].path);
            continue;
        }
        if (fl > 5 && f[1] == 0xFB && (f[0] == 0x10 || f[0] == 0x11 || f[0] == 0x90 || f[0] == 0x91)) {
            add[m] = f;                                         /* RefPack already */
            addn[m] = fl;
        } else {                                                /* stored in literal blocks */
            uint8_t *r = (uint8_t *)malloc(5 + fl + fl / 112 + 8);
            if (!r) { free(f); continue; }
            r[0] = 0x10; r[1] = 0xFB;
            wrbe(r + 2, (uint32_t)fl, 3);
            for (w = 5, p = 0; fl - p >= 4; ) {
                size_t c = fl - p > 112 ? 112 : (fl - p) & ~(size_t)3;
                r[w++] = (uint8_t)(0xE0 | ((c - 4) >> 2));
                memcpy(r + w, f + p, c);
                w += c;
                p += c;
            }
            r[w++] = (uint8_t)(0xFC | (fl - p));
            memcpy(r + w, f + p, fl - p);
            w += fl - p;
            free(f);
            add[m] = r;
            addn[m] = w;
        }
        _snprintf(names[m], sizeof names[m], bigf ? "data/char/zzt%02d.xsh" : "data/char/zzm%02d.mxf", i);
        names[m][sizeof names[m] - 1] = 0;
        ids[m++] = i;
    }
    if (!m) goto fail;
    for (hdr = bigf ? 16 : 6, i = 0; i < n; i++) hdr += 2 * (size_t)osz + strlen(nm[i]) + 1;
    for (i = 0; i < m; i++) hdr += 2 * (size_t)osz + strlen(names[i]) + 1;
    total = pos = (hdr + 0x7F) & ~(size_t)0x7F;
    for (i = 0; i < n; i++) total = (total + len[i] + 0x7F) & ~(size_t)0x7F;
    for (i = 0; i < m; i++) total = (total + addn[i] + 0x7F) & ~(size_t)0x7F;
    if (total >= (bigf ? (32u << 20) : (1u << 24)) || !(out = (uint8_t *)calloc(1, total))) {
        fprintf(stderr, "[CUSTOMTEX] %s: the package files make it too big (%u bytes): the game's own\n", xbox_path, (unsigned)total);
        for (i = 0; i < m; i++) free(add[i]);
        goto fail;
    }
    *out_size = (uint32_t)total;
    if (bigf) {
        memcpy(out, "BIGF", 4);
        wrbe(out + 4, (uint32_t)total, 4);
        wrbe(out + 8, (uint32_t)(n + m), 4);
        wrbe(out + 12, (uint32_t)hdr, 4);
    } else {
        out[0] = 0xC0; out[1] = 0xFB;
        wrbe(out + 2, (uint32_t)(hdr - 4), 2);
        wrbe(out + 4, (uint32_t)(n + m), 2);
    }
    for (q = bigf ? 16 : 6, i = 0; i < n + m; i++) {
        const char *name = i < n ? nm[i] : names[i - n];
        size_t sz = i < n ? len[i] : addn[i - n];
        wrbe(out + q, (uint32_t)pos, osz);
        wrbe(out + q + osz, (uint32_t)sz, osz);
        memcpy(out + q + 2 * osz, name, strlen(name) + 1);
        q += 2 * (size_t)osz + strlen(name) + 1;
        memcpy(out + pos, i < n ? d + off[i] : add[i - n], sz);
        pos = (pos + sz + 0x7F) & ~(size_t)0x7F;
    }
    for (i = 0; i < m; i++) { free(add[i]); s_mf[ids[i]].served = 1; }
    {
        static int told[3];
        if (!told[arc]) {
            told[arc] = 1;
            fprintf(stderr, "[CUSTOMTEX] %s: %d package file%s added (%s%02d..)\n", xbox_path, m, m == 1 ? "" : "s",
                    bigf ? "zzt" : "zzm", ids[0]);
        }
    }
fail:
    free(off);
    free(len);
    free(nm);
    return out;
}

/* ---- Start --------------------------------------------------------------- */

void customtextures_init(void)
{
    static const struct { const char *dir; int kind; } k_dirs[] = {
        { "skins", K_SKIN }, { "boards", K_BOARD }, { "ui", K_UI }, { "packs", -1 }
    };
    WCHAR exe[MAX_PATH], dir[MAX_PATH], pat[MAX_PATH], *slash;
    WIN32_FIND_DATAW fd;
    HANDLE h;
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    size_t d;
    if (!n || n >= MAX_PATH || !(slash = wcsrchr(exe, L'\\'))) return;
    *slash = 0;
    for (d = 0; d < sizeof k_dirs / sizeof k_dirs[0]; d++) {
        _snwprintf(dir, MAX_PATH, L"%ls\\mods\\%hs", exe, k_dirs[d].dir);
        dir[MAX_PATH - 1] = 0;
        _snwprintf(pat, MAX_PATH, L"%ls\\*", dir);
        pat[MAX_PATH - 1] = 0;
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.')
                load_package(k_dirs[d].kind, k_dirs[d].dir, dir, fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!s_npkg) return;
    printf("Texture mods: %d packages (%d outfits, %d boards, %d ui)\n", s_npkg,
           s_nkind[K_SKIN], s_nkind[K_BOARD], s_nkind[K_UI]);
    choices_load();
    apply();
    if (s_nmf) {
        xbox_file_add_hook(archive_match, archive_rewrite);
        printf("Model mods: %d files (%d character models, %d board models, %d pictures)\n", s_nmf, s_nmf_kind[ARC_MDL], s_nmf_kind[ARC_BRD], s_nmf_kind[ARC_TEX]);
    }
}

int customtextures_count(void) { return s_npkg; }

/* ---- The outfit and board screens ------------------------------------------- */

static int screen_kind(uint32_t self)
{
    uint32_t vt;
    if (self < 0x1000u) return -1;
    vt = MEM32(self);
    return vt == OUTFIT_VTABLE ? K_SKIN : vt == BOARD_VTABLE ? K_BOARD : -1;
}

int customtextures_screen(uint32_t self)
{
    uint32_t vt = self >= 0x1000u ? MEM32(self) : 0;
    if (vt && vt != s_last_vt) {
        static uint32_t seen[32];
        static int nseen;
        int i;
        for (i = 0; i < nseen && seen[i] != vt; i++) ;
        if (i == nseen && nseen < 32) {
            seen[nseen++] = vt;
            if (s_nmf) fprintf(stderr, "[CUSTOMTEX] screen vtable 0x%08X first seen (0x%08X)\n", vt, self);
        }
        if (s_area && vt == s_area_home) {
            s_area = 0;
            if (s_nmf) fprintf(stderr, "[CUSTOMTEX] outfit area closed (screen vtable 0x%08X again): model changes load\n", vt);
        } else if (!s_area && screen_kind(self) >= 0 && s_last_vt) {
            s_area = 1;
            s_area_home = s_last_vt;
            if (s_nmf) fprintf(stderr, "[CUSTOMTEX] outfit area up (from screen vtable 0x%08X): model changes wait for it to close\n", s_area_home);
        }
        s_last_vt = vt;
    }
    if (screen_kind(self) < 0) return 0;
    s_dressing_at = GetTickCount64();
    if (s_dressing_screen != self) {
        s_dressing_screen = self;
        if (s_nmf) fprintf(stderr, "[CUSTOMTEX] %s screen up: model changes wait for character select\n",
                           screen_kind(self) == K_SKIN ? "outfit" : "board");
    }
    return s_npkg > 0;
}

static uint32_t screen_char(uint32_t self)
{
    uint32_t g = MEM32(GAME_GLOBALS), fe;
    int player, slot;
    if (g < 0x1000u || (fe = MEM32(g + 0x730u)) < 0x1000u) return 0;
    player = (int)(int8_t)MEM8(self + 0x27u);
    if (player < 0 || player > 3) return 0;
    slot = (int)(int8_t)MEM8(fe + 0x75u + 2u * (uint32_t)player) % 12;
    return slot < 0 ? 0 : MEM32(fe + 0x1Cu + 4u * (uint32_t)slot);
}

static int screen_rider(uint32_t self)
{
    uint32_t g = MEM32(GAME_GLOBALS), fe, ch, r;
    int player, slot;
    if (g < 0x1000u || (fe = MEM32(g + 0x730u)) < 0x1000u) return -1;
    player = (int)(int8_t)MEM8(self + 0x27u);
    if (player < 0 || player > 3) return -1;
    slot = (int)(int8_t)MEM8(fe + 0x75u + 2u * (uint32_t)player) % 12;
    if (slot < 0) return -1;
    ch = MEM32(fe + 0x1Cu + 4u * (uint32_t)slot);
    if (ch < 0x1000u) return -1;
    r = MEM32(ch + 0x9Cu);
    return r < N_RIDERS ? (int)r : -1;
}

static uint32_t focused_widget(uint32_t self)
{
    uint32_t list = MEM32(self + 0x34u);
    return list >= 0x1000u ? MEM32(list + 0x120u) : 0;
}

/* The entry (outfit / board, from 0) of the focused widget, -1 none. */
static int widget_slot(int kind, uint32_t w)
{
    uint32_t v;
    if (w < 0x1000u) return -1;
    v = MEM32(w + 4u) & 0xFFu;
    return v < (uint32_t)(kind == K_SKIN ? N_OUTFITS : N_BOARDS) ? (int)v : -1;
}

static int any_for_rider(int kind, int rider)
{
    int i;
    for (i = 0; i < s_nitem; i++)
        if (s_item[i].kind == kind && (s_item[i].rider == rider || s_item[i].rider == RIDER_ANY)) return 1;
    return 0;
}

static int *slot_choice(int kind, int rider, int slot)
{
    return kind == K_SKIN ? &s_skin[rider][slot] : &s_board[rider][slot];
}

/* ---- The chosen package's name on the screen --------------------------------
 *
 * The focused entry's text widget (the name at the top: "Bamboo Peace", "Now
 * and Zen") shows the chosen package's name for that outfit or board: its
 * text (vtable +0xA8 SetText; the pointer is kept, at +0x104) points at a
 * guest copy of the name, moved so that its middle is the game's name's
 * (+0x70 is its left edge), as custommaps.c does for Select Venue. Put back
 * when the entry loses the focus or the choice goes back to "Original";
 * forgotten, never written back, when another screen takes over. */
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);   /* kernel: guest heap */

static struct {
    uint32_t self, w, orig, x_layout, x_set;
    float w_orig;
    int pkg;
} s_name;
static uint32_t s_name_buf;

static float u2f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t f2u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static void name_forget(void) { memset(&s_name, 0, sizeof s_name); }

static void name_restore(void)
{
    uint32_t w = s_name.w;
    if (w >= 0x1000u) {
        if (MEM32(w + 0x104u) == s_name_buf && s_name.orig >= 0x1000u) r3menu_set_text(w, s_name.orig);
        if (MEM32(w + 0x70u) == s_name.x_set) MEM32(w + 0x70u) = s_name.x_layout;
    }
    name_forget();
}

static void name_centre(void)
{
    uint32_t w = s_name.w;
    float wm = r3menu_text_width(w, s_name_buf);
    if (wm <= 0.0f || s_name.w_orig <= 0.0f) { s_name.x_set = MEM32(w + 0x70u); return; }
    s_name.x_set = f2u(u2f(s_name.x_layout) + (s_name.w_orig - wm) * 0.5f);
    MEM32(w + 0x70u) = s_name.x_set;
}

static void name_update(uint32_t self, int kind)
{
    uint32_t w = focused_widget(self);
    int rider = screen_rider(self), slot = widget_slot(kind, w), pkg, i;
    const char *name;

    if (s_name.w && s_name.self != self) name_forget();      /* another screen: never write to it */
    pkg = rider >= 0 && slot >= 0 ? *slot_choice(kind, rider, slot) : -1;
    if (s_name.w && (s_name.w != w || s_name.pkg != pkg)) name_restore();
    if (pkg < 0 || w < 0x1000u) return;
    if (!s_name_buf && !(s_name_buf = xbox_HeapAlloc(64, 16))) return;

    if (s_name.w == w && MEM32(w + 0x104u) == s_name_buf) {
        if (MEM32(w + 0x70u) != s_name.x_set) {              /* laid out again */
            s_name.x_layout = MEM32(w + 0x70u);
            name_centre();
        }
        return;
    }
    /* (Re)shown: the first time, or the game set its own text again. */
    s_name.self = self;
    s_name.w = w;
    s_name.pkg = pkg;
    s_name.orig = MEM32(w + 0x104u);
    s_name.x_layout = MEM32(w + 0x70u);
    s_name.w_orig = r3menu_text_width(w, s_name.orig);
    name = pkg_name(pkg, kind, rider, slot);
    for (i = 0; name[i] && i < 63; i++) MEM8(s_name_buf + (uint32_t)i) = (uint8_t)name[i];
    MEM8(s_name_buf + (uint32_t)i) = 0;
    r3menu_set_text(w, s_name_buf);
    name_centre();
}

/* ---- The list ------------------------------------------------------------------ */

static struct {
    int open, block;
    uint32_t self, w;
    int kind, rider, slot;
    uint8_t player;
    int n, cursor, top;
    int items[256];            /* entry -> package, -1 "Original" */
    int was;                   /* the slot's choice when the list opened */
} s_list;
static R3Keys s_prev;
static int s_up_was, s_down_was;
static ULONGLONG s_up_next, s_down_next;

static const char *item_title(int i, void *ctx)
{
    (void)ctx;
    return s_list.items[i] < 0 ? "Original" : pkg_name(s_list.items[i], s_list.kind, s_list.rider, s_list.slot);
}

static int cmp_entry(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return _stricmp(pkg_name(x, s_list.kind, s_list.rider, s_list.slot),
                    pkg_name(y, s_list.kind, s_list.rider, s_list.slot));
}

static void try_cursor(void)
{
    s_override = slot_choice(s_list.kind, s_list.rider, s_list.slot);
    s_override_pkg = s_list.items[s_list.cursor];
    apply();
}

static void close_list(int keep)
{
    int *c = slot_choice(s_list.kind, s_list.rider, s_list.slot);
    if (keep) {
        *c = s_list.items[s_list.cursor];
        choices_save();
        fprintf(stderr, "[CUSTOMTEX] %s %s %d: \"%s\" chosen\n", k_riders[s_list.rider],
                s_list.kind == K_SKIN ? "outfit" : "board", s_list.slot + 1, item_title(s_list.cursor, NULL));
    }
    s_override = NULL;
    s_override_pkg = -1;
    apply();
    s_list.open = 0;
}

int customtextures_update(uint32_t self)
{
    R3Keys k;
    int l3e, ae, be, kind = screen_kind(self), rider, slot, i;
    uint32_t w;

    if (!s_npkg || kind < 0 || kind == K_UI) return 0;
    /* the list's slot while it is open, else the focused one */
    model_preview(self, kind, s_list.open && s_list.self == self ? s_list.rider : screen_rider(self),
                  s_list.open && s_list.self == self ? s_list.slot : widget_slot(kind, focused_widget(self)));
    r3menu_poll(&k);
    l3e = k.l3 && !s_prev.l3;
    ae = k.a && !s_prev.a;
    be = k.b && !s_prev.b;
    s_prev = k;

    if (s_list.open && s_list.self != self) return 0;        /* open on the other player's screen */
    if (!s_list.open) name_update(self, kind);
    if (s_list.block) {                     /* the press that closed the list */
        if (k.a || k.b || k.l3) return 1;
        s_list.block = 0;
    }
    if (!s_list.open) {
        if (!l3e) return 0;
        w = focused_widget(self);
        rider = screen_rider(self);
        slot = widget_slot(kind, w);
        if (rider < 0 || slot < 0) {
            fprintf(stderr, "[CUSTOMTEX] R3 on the %s screen: no rider or entry (rider %d, entry %d)\n",
                    kind == K_SKIN ? "outfit" : "board", rider, slot);
            return 0;
        }
        if (s_name.w) name_restore();       /* the list draws in its place; the game's name meanwhile */
        memset(&s_list, 0, sizeof s_list);
        s_list.self = self;
        s_list.player = MEM8(self + 0x27u);
        s_list.w = w;
        s_list.kind = kind;
        s_list.rider = rider;
        s_list.slot = slot;
        for (i = 0; i < s_npkg && s_list.n < (int)(sizeof s_list.items / sizeof s_list.items[0]); i++)
            if (pkg_fits(i, kind, rider, slot)) s_list.items[s_list.n++] = i;
        qsort(s_list.items, (size_t)s_list.n, sizeof s_list.items[0], cmp_entry);
        memmove(s_list.items + 1, s_list.items, (size_t)s_list.n * sizeof s_list.items[0]);
        s_list.items[0] = -1;
        s_list.n++;
        s_list.was = *slot_choice(kind, rider, slot);
        for (i = 0; i < s_list.n; i++)
            if (s_list.items[i] == s_list.was) s_list.cursor = i;
        s_list.open = 1;
        s_up_was = s_down_was = 1;          /* no move on the opening frame */
        fprintf(stderr, "[CUSTOMTEX] list opened: %s %s %d, %d packages\n", k_riders[rider],
                kind == K_SKIN ? "outfit" : "board", slot + 1, s_list.n - 1);
        r3menu_show_prompts(self, R3MENU_LIST_PROMPTS);
        return 1;
    }

    /* The list is open: the screen does not see the pad. */
    if (r3menu_repeat(k.up, &s_up_was, &s_up_next)) {
        if (s_list.n > 1) {
            s_list.cursor = (s_list.cursor + s_list.n - 1) % s_list.n;
            r3menu_move_sound(self);
            try_cursor();
        }
    } else if (r3menu_repeat(k.down, &s_down_was, &s_down_next)) {
        if (s_list.n > 1) {
            s_list.cursor = (s_list.cursor + 1) % s_list.n;
            r3menu_move_sound(self);
            try_cursor();
        }
    }
    if (ae || be || l3e) {
        close_list(ae);
        s_list.block = 1;
        r3menu_show_prompts(self, R3MENU_SCREEN_PROMPTS);
        name_update(self, kind);            /* the name of what is chosen now */
    }
    return 1;
}

void customtextures_mkprompts(uint32_t self, uint32_t mask_at)
{
    int kind = screen_kind(self);
    if (!s_npkg || kind < 0 || !s_nkind[kind]) return;
    if (MEM32(mask_at) == R3MENU_SCREEN_PROMPTS) MEM32(mask_at) = R3MENU_SCREEN_PROMPTS | R3MENU_PROMPT_BIT;
}

void customtextures_prompts(uint32_t self, uint32_t mask_at)
{
    int kind = screen_kind(self), rider;
    static uint32_t s_told;
    /* Another screen of the same player (or of none) took over: the list
     * closes and the slot's choice comes back; the name we showed belongs to
     * a screen that may be gone. */
    if (s_list.open && s_list.self != self &&
        (kind < 0 || MEM8(self + 0x27u) == s_list.player)) close_list(0);
    if (s_name.w && s_name.self != self) name_forget();
    if (!s_npkg || kind < 0) return;
    if (s_told != MEM32(mask_at) && MEM32(mask_at) != R3MENU_LIST_PROMPTS) {   /* the log only */
        s_told = MEM32(mask_at);
        fprintf(stderr, "[CUSTOMTEX] %s screen prompts 0x%X\n", kind == K_SKIN ? "outfit" : "board", s_told);
    }
    if (MEM32(mask_at) != R3MENU_SCREEN_PROMPTS) return;
    rider = screen_rider(self);
    if (rider < 0 || !any_for_rider(kind, rider)) return;
    if (r3menu_prompt(self, kind == K_SKIN ? "outfit mods" : "board mods"))
        MEM32(mask_at) |= R3MENU_PROMPT_BIT;
}

int customtextures_draw(uint32_t widget)
{
    uint32_t w = s_list.w;
    char foot1[128], foot2[128];
    float cx = 320.0f, tw;
    const Pkg *p;
    if (!s_list.open || widget != w || !MEM8(widget + 0x11u) || !r3menu_gbuf()) return 0;
    tw = r3menu_text_width(w, MEM32(w + 0x104u));           /* the list's middle: the entry's own text's */
    if (tw > 0.0f) cx = u2f(MEM32(w + 0x70u)) + tw * 0.5f;
    foot1[0] = foot2[0] = 0;
    if (s_list.n == 1) {
        _snprintf(foot1, sizeof foot1, "No %s for this %s yet", s_list.kind == K_SKIN ? "skins" : "boards",
                  s_list.kind == K_SKIN ? "outfit" : "board");
    } else if (s_list.items[s_list.cursor] >= 0) {
        const char *name = item_title(s_list.cursor, NULL);
        p = &s_pkg[s_list.items[s_list.cursor]];
        if (strcmp(name, p->title))                        /* a pack: its title, then what it says */
            _snprintf(foot1, sizeof foot1, "%s%s%s", p->title, p->desc[0] ? " - " : "", p->desc);
        else
            _snprintf(foot1, sizeof foot1, "%s", p->desc);
        _snprintf(foot2, sizeof foot2, "%s%s%s%s", p->author[0] ? "Author: " : "", p->author,
                  p->version[0] ? "   Version " : "", p->version);
    } else {
        _snprintf(foot1, sizeof foot1, "The game's own %s", s_list.kind == K_SKIN ? "outfit" : "board");
    }
    foot1[sizeof foot1 - 1] = foot2[sizeof foot2 - 1] = 0;
    r3menu_draw(w, s_list.n, item_title, NULL, s_list.cursor, &s_list.top, 5, cx,
                foot1[0] ? foot1 : NULL, foot2[0] ? foot2 : NULL);
    return 1;
}
