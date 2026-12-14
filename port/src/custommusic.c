/* custommusic -- custom music in place of the game's. See custommusic.h for
 * how it fits into the game; this file has three parts:
 *
 *   1. start-up: find the packs, read the choice, build the playlist
 *   2. the hooks into the game: whether the menus or a race are on, the
 *      race's countdown and finish, the pause menu's song row, and the
 *      game's music silenced while custom music plays
 *   3. the loudness thread: measure each song once, so all of them play at
 *      the same loudness (see music_loudness.h)
 *   4. the player thread: decode, limit, follow the game's music volume and
 *      feed the XAudio2 music voice
 *
 * The game thread and the player thread share only a few plain values (the
 * place, its generation counter, the saved music levels); each is written by
 * one side and read by the other, and a stale read for one pass of the
 * player loop (a few milliseconds) does no harm. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "recomp/recomp_types.h"
#include "apu/apu_xaudio2.h"

#include "custommusic.h"
#include "musicpacks.h"
#include "music_decoder.h"
#include "music_limiter.h"
#include "music_loudness.h"
#include "music_air.h"
#include "music_jukebox.h"

void sub_00110AA0(void);   /* audio.inf level reader (thiscall, 3 arguments, ret 0xC) */
void sub_000D2610(void);   /* the pause menu's sound options: the song row and the volumes */
void sub_0011B610(void);   /* starts a music stream (thiscall, 3 arguments, ret 0xC) */
void sub_0011B150(void);   /* hands the music player its volume (thiscall, no arguments) */
void sub_0011D230(void);   /* plays an item on a stream channel (thiscall, 4 arguments, ret 0x10) */
void sub_0011D290(void);   /* a stream channel's status (thiscall, 1 argument, ret 4) */
void sub_00115EE0(void);   /* the audio manager's update, once a frame (thiscall, 2 arguments, ret 8) */
void sub_000DCF20(void);   /* builds the pause menu's sound options rows (thiscall, no arguments) */
void sub_000C3110(void);   /* draws a text right-aligned (thiscall font: scale, x, y, text; ret 0x10) */
void sub_000C2700(void);   /* draws a text (cdecl: font, scale, x, y, format, ...) */
void sub_000C2B60(void);   /* measures a UTF-16 text (thiscall font: text, int box[4] or 0, scale); returns its width */
void sub_000CA6F0(void);   /* a menu's buttons pressed this frame (thiscall: -1; ret 4) */
void sub_000D06C0(void);   /* the pause menus' prompt / list box (cdecl, 12 arguments, below) */
void sub_000D1F60(void);   /* draws the pause menu's sound options (thiscall, no arguments) */
void sub_0010E920(void);   /* the menus' "accept" sound (thiscall audio manager) */
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);   /* kernel: guest heap */
void sub_0002CE53(void);   /* the race's state machine enters "Countdown" (state 3) */
void sub_0002CE6A(void);   /* the race's state machine enters "Race" (state 4) */
void sub_0002CE81(void);   /* the race's state machine enters "EndRace" (state 5) */
BOOL xbox_translate_path(const char *xbox_path, WCHAR *host_path_buf, DWORD buf_size);   /* kernel_path.c */

/* =========================================================================
 * The game's audio data (addresses in the Xbox executable)
 * ========================================================================= */

/* The levels read from audio.inf, as floats (100 in the file = 1.0). */
#define LEVEL_MUSIC          0x1C1C5Cu

/* The audio manager and its music fields. */
#define AUDIO_MANAGER_PTR    0x1F82F4u
#define MGR_MIX_STATE        0x3AACu   /* which mix: menus, race, pause... (0..5) */
#define MGR_STATE_FACTOR     0x3AC8u   /* the mix's music factor */
#define MGR_MUSIC_SLIDER     0x3B20u   /* the music's duck: dips to ~0.7 under the announcer */
#define MGR_SONG_COUNT       0x394Cu   /* the race's songs (musicmap.inf) */
#define MGR_SONG_INDEX       0x3954u   /* the one playing: the pause menu's song row */
#define MGR_SONG_ALLOWED     0x3958u   /* bit per song: the ones this course may play */
#define MGR_SONG_NAMES       0x154Cu   /* 32 names of 32 bytes: what the song row shows */
#define SONG_SLOTS           32
#define SONG_NAME_SIZE       32
#define MGR_MUSIC_STOPPED    0x3AA8u   /* byte: 1 while the game's music is stopped (pause) */
#define MGR_MUSIC_PLAYER     0x395Cu   /* the game's music player (Pathfinder) */
#define MGR_MUSIC_STATE      0x6E50u   /* the race music's own state (2..6, 0x112E70 / 0x115EE0) */
#define JUKEBOX_CHANNEL      2         /* the stream channel of jukebox.big: the game's other music */

/* The name 0x111CD0 passes to 0x11B610 for the menus' music. */
#define STREAM_MENU          0x1A5D14u  /* "MENU" */

/* =========================================================================
 * Settings
 * ========================================================================= */

/* Every song is turned up or down to this loudness before the game's own
 * music volume is applied. Modern releases sit near -8 LUFS; the game's
 * music is far quieter. "loudness" in custom_music_choices.json, or
 * XBOX_MUSIC_LOUDNESS, sets another value. */
#define DEFAULT_LOUDNESS_LUFS -24.0f   /* a step above the game's own sounds */
#define OLD_DEFAULT_LUFS      -27.0f   /* the default the Jukebox Editor once wrote: not a choice */
#define MAX_BOOST_DB          6.0f     /* a very quiet song is turned up at most this much */
#define UNMEASURED_LUFS       -8.0f    /* assumed until a song is measured: as loud as they come */
#define LIMITER_CEILING      0.944f    /* -0.5 dBFS */
#define LIMITER_LOOKAHEAD_MS 5.0f
#define LIMITER_RELEASE_MS   150.0f

#define CHUNK_FRAMES         1024      /* decoded per step: ~23 ms at 44.1 kHz */
#define QUEUED_CHUNKS        4         /* kept queued on the voice: ~93 ms */
#define FADE_SWITCH_SECONDS  0.25f     /* menus <-> race: the song fades out this fast */
#define FADE_FOLLOW_SECONDS  0.03f     /* following the game's volume changes */
#define FADE_JUKEBOX_SECONDS 0.75f     /* stepping aside for a jukebox song, and back */

/* =========================================================================
 * State shared with the game thread
 * ========================================================================= */

typedef enum { PLACE_NONE, PLACE_MENUS, PLACE_RACE } Place;

static volatile int   s_active;            /* a custom playlist is chosen and has songs */
static MusicLibrary   s_library;
static const MusicTrack **s_playlist;      /* the songs of the chosen playlist, in order */
static int           *s_playlist_track;    /* ...each one's track number (below) */
static int            s_playlist_count;
static volatile LONG  s_playlist_generation; /* +1 each time the playlist is made again */
static char           s_playlist_name[256];
static float          s_loudness = DEFAULT_LOUDNESS_LUFS;   /* the target, LUFS */
static int            s_loudness_chosen;      /* "loudness" was set in the choice file */
static float          s_air_strength = 1.0f;  /* the air effect: 0 off, 1 as designed, up to 2 */
static int            s_air_chosen;           /* "air_effect" was set in the choice file */
static int            s_skip_on_restart;      /* "skip song on restart" (off: the song carries on) */
static int            s_overlay_on = 1;       /* "song/artist overlay": "now playing" in races */
static int            s_overlay_row_current;  /* the pause menu's "song/artist overlay" row is current */
static volatile int   s_shuffle;              /* the playlist plays in a random order (the Jukebox Editor's Triangle) */

/* The Jukebox Editor's pages: page 0 is "SSX Tricky", the game's own songs
 * (from jukebox.big, described by the built-in ssx_tricky.json), page n the
 * pack n - 1. Every page's songs are numbered page after page (a song's
 * "track number"). The ticks are kept in custom_music_choices.json. */
#define GAME_PAGE 0
static MusicPack      s_game;              /* the game's own songs, as a pack */
static int            s_npages;
static const MusicPack **s_page;           /* by page */
static int           *s_page_first;        /* by page: its first song's track number */
static unsigned char *s_page_on;           /* by page: ticked (its ticked songs are in the playlist) */
static const MusicTrack **s_tracks;        /* by track number */
static int           *s_track_page;        /* by track number: its page */
static int            s_ntracks;
static unsigned char *s_track_on;          /* by track number: ticked */
static volatile float *s_track_lufs;       /* by track number: its loudness, 0 until measured */
static volatile unsigned char *s_track_measured;
static int            s_loudness_started;  /* the loudness thread runs */
static volatile LONG  s_player_running;    /* the player thread runs */
static volatile LONG  s_preview = -1;      /* the Jukebox Editor's preview: a track number, -1 none */
static int            s_preview_silenced;  /* the game's music is held at 0 for it (game thread) */

static volatile Place s_place = PLACE_NONE;
static volatile LONG  s_place_generation;  /* +1 at every menus / race start */
static volatile LONG  s_song_step;         /* set by the pause menu: +1 next song, -1 previous */
static volatile LONG  s_playlist_switched; /* the pause menu chose another playlist: the player moves to it */
static int            s_jukebox_page = -1; /* the pause menu's "jukebox playlist": a page, or -1 for all of them */
static CRITICAL_SECTION s_playlist_lock;   /* s_playlist and its count: the game thread and the player both read them */
static volatile LONG  s_current_song = -1; /* the playlist song playing now (set by the player) */
static volatile LONG  s_song_after = -1;   /* ...the one after it and the one before it, in the */
static volatile LONG  s_song_before = -1;  /*    order they play (set by the player) */
static volatile LONG  s_restarted;          /* the track was restarted: the player decides the song */
static int            s_countdowns;         /* countdowns since this race was loaded (game thread) */
static char          s_saved_names[SONG_SLOTS][SONG_NAME_SIZE];   /* the game's own row names */
static uint32_t       s_saved_slots;        /* bit per slot: its name is saved above (game thread) */

static void restore_song_names(void);
static volatile LONG  s_race_running;      /* from the countdown to the finish: custom music plays */
static volatile LONG  s_race_finished;     /* the finish was reached: "Race" again is the ride out */
static volatile LONG  s_jukebox_playing;   /* the game plays a jukebox song in the race: custom music steps aside */
static LONG           s_jukebox_started;   /* a jukebox song was started since the countdown (game thread) */
static float          s_held_music_level;  /* the game's MUSICLEVEL, held at 0 from the countdown to the finish */
static float          s_held_player_volume;/* the last volume the game meant for its music player */
static char           s_venue[32];         /* the race's venue section, e.g. "MESA" */
static volatile float s_music_level[3] = { 0.0f, 1.0f, 1.0f };   /* per Place: the MUSICLEVEL the game read */

/* =========================================================================
 * Small helpers
 * ========================================================================= */

/* A guest string (at most size-1 characters) into buf; "" for a null pointer. */
static void read_guest_string(uint32_t address, char *buf, size_t size)
{
    size_t i = 0;
    if (address >= 0x10000u) {
        for (; i + 1 < size; i++) {
            char c = (char)MEM8(address + (uint32_t)i);
            if (!c) break;
            buf[i] = c;
        }
    }
    buf[i] = 0;
}

static float clamp_volume(float v)
{
    if (!(v >= 0.0f)) return 0.0f;   /* also NaN */
    if (v > 2.0f) return 2.0f;
    return v;
}

static char *wide_to_utf8(const WCHAR *wide)
{
    int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    char *s;
    if (len <= 0) return NULL;
    s = (char *)malloc((size_t)len);
    if (s) WideCharToMultiByte(CP_UTF8, 0, wide, -1, s, len, NULL, NULL);
    return s;
}

/* "<folder of the executable>\mods\music", UTF-8 (malloc'd), or NULL. */
static char *music_folder(void)
{
    WCHAR exe[MAX_PATH], folder[MAX_PATH + 16];
    WCHAR *slash;
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return NULL;
    slash = wcsrchr(exe, L'\\');
    if (!slash) return NULL;
    *slash = 0;
    _snwprintf(folder, MAX_PATH + 16, L"%ls\\mods\\music", exe);
    folder[MAX_PATH + 15] = 0;
    return wide_to_utf8(folder);
}

/* =========================================================================
 * 1. Start-up
 * ========================================================================= */

/* A number value of `key` in a small JSON text, e.g. "loudness": -24.
 * Returns 1 and sets *out when there is one. */
static int json_number(const char *text, const char *key, float *out)
{
    char quoted[64];
    const char *at;
    char *end;
    float value;

    snprintf(quoted, sizeof quoted, "\"%s\"", key);
    at = strstr(text, quoted);
    if (!at) return 0;
    at += strlen(quoted);
    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') at++;
    if (*at++ != ':') return 0;
    while (*at == ' ' || *at == '\t' || *at == '"') at++;   /* "-24" is taken too */
    value = strtof(at, &end);
    if (end == at) return 0;
    *out = value;
    return 1;
}

/* A true / false value of `key` in a small JSON text ("key": true; 1 and 0
 * are taken too). Returns 1 and sets *out when there is one. */
static int json_bool(const char *text, const char *key, int *out)
{
    float number;
    char quoted[64];
    const char *at;

    if (json_number(text, key, &number)) {
        *out = number != 0.0f;
        return 1;
    }
    snprintf(quoted, sizeof quoted, "\"%s\"", key);
    at = strstr(text, quoted);
    if (!at) return 0;
    at += strlen(quoted);
    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') at++;
    if (*at++ != ':') return 0;
    while (*at == ' ' || *at == '\t') at++;
    if (strncmp(at, "true", 4) == 0) { *out = 1; return 1; }
    if (strncmp(at, "false", 5) == 0) { *out = 0; return 1; }
    return 0;
}

/* 1 when the list `key` of a small JSON text ("key": ["a", "b"]) holds the
 * string `value`. Pack folders and song keys are file names, which have no
 * quotes or backslashes, so they are written and compared as they are. */
static int json_list_has(const char *text, const char *key, const char *value)
{
    char quoted[64], item[600];
    const char *list, *end, *at;

    snprintf(quoted, sizeof quoted, "\"%s\"", key);
    list = strstr(text, quoted);
    if (!list) return 0;
    list = strchr(list + strlen(quoted), '[');
    if (!list) return 0;
    end = strchr(list, ']');
    if (!end) return 0;
    snprintf(item, sizeof item, "\"%s\"", value);
    at = strstr(list, item);
    return at != NULL && at < end;
}

/* custom_music_choices.json, beside the saves, as text (malloc'd); NULL when
 * there is none. */
static char *read_choice_file(void)
{
    WCHAR path[MAX_PATH];
    char *path_utf8 = NULL, *text = NULL;
    FILE *f = NULL;
    long size;

    if (xbox_translate_path("U:\\custom_music_choices.json", path, MAX_PATH))
        path_utf8 = wide_to_utf8(path);
    if (path_utf8) f = musicpacks_fopen(path_utf8);
    if (!f) {
        fprintf(stderr, "[MUSIC] no choice file at %s -- the game's own music\n",
                path_utf8 ? path_utf8 : "(the save folder isn't known yet)");
        free(path_utf8);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size >= 0 && size < 4L * 1024 * 1024) text = (char *)malloc((size_t)size + 1);
    if (text) text[fread(text, 1, (size_t)size, f)] = 0;
    fclose(f);
    free(path_utf8);
    return text;
}

/* The ticks and settings, from custom_music_choices.json (the Jukebox
 * Editor writes it):
 *   "playlist":   "Custom" (the "packs" listed), "<pack folder>" (one pack),
 *                 "Mixed" (every pack) or "SSX Tricky" (none)
 *   "packs":      the packs ticked, by folder
 *   "game_songs": "SSX Tricky" ticked (its songs join a playlist of packs)
 *   "songs_off":  the songs unticked, by key ("<pack folder>/<file name>",
 *                 "SSX Tricky/<file>" for the game's)
 *   "shuffle":    play the playlist in a random order
 *   "jukebox_playlist": the pause menu's choice: "Mixed" (every ticked page)
 *                 or one page's folder ("SSX Tricky" for the game's songs)
 *   "loudness", "skip_song_on_restart", "song_overlay", "air_effect": the settings.
 * XBOX_MUSIC_PLAYLIST, when set, wins over "playlist" (for testing). With no
 * file: "SSX Tricky" ticked, no pack, every song ticked -- the game's own music. */
static void read_choices(void)
{
    const char *env = getenv("XBOX_MUSIC_PLAYLIST");
    char *text = read_choice_file();
    char *playlist = NULL;
    int page, n;

    if (text) {
        float loudness;
        if (json_number(text, "loudness", &loudness) && loudness != OLD_DEFAULT_LUFS) {
            s_loudness = loudness;
            s_loudness_chosen = 1;
            fprintf(stderr, "[MUSIC] loudness %.1f LUFS (custom_music_choices.json)\n", s_loudness);
        }
        if (json_bool(text, "song_overlay", &s_overlay_on))
            fprintf(stderr, "[MUSIC] song/artist overlay: %s (custom_music_choices.json)\n",
                    s_overlay_on ? "on" : "off");
        if (json_bool(text, "skip_song_on_restart", &s_skip_on_restart))
            fprintf(stderr, "[MUSIC] skip song on restart: %s (custom_music_choices.json)\n",
                    s_skip_on_restart ? "on" : "off");
        {
            int shuffle = 0;
            if (json_bool(text, "shuffle", &shuffle)) s_shuffle = shuffle;
        }
        if (json_number(text, "air_effect", &s_air_strength)) {
            s_air_chosen = 1;
            fprintf(stderr, "[MUSIC] air effect %.2f (custom_music_choices.json)\n", s_air_strength);
        }
        playlist = musicpacks_json_string(text, "playlist");
    }
    if (env && *env) {
        free(playlist);
        playlist = _strdup(env);
        fprintf(stderr, "[MUSIC] playlist \"%s\" (XBOX_MUSIC_PLAYLIST)\n", env);
    } else if (playlist) {
        fprintf(stderr, "[MUSIC] playlist \"%s\" (custom_music_choices.json)\n", playlist);
    }

    for (page = 1; page < s_npages; page++) {
        const char *folder = s_page[page]->folder;
        if (!playlist)                              s_page_on[page] = 0;
        else if (_stricmp(playlist, "Mixed") == 0)  s_page_on[page] = 1;
        else if (_stricmp(playlist, "Custom") == 0) s_page_on[page] = text && json_list_has(text, "packs", folder);
        else                                        s_page_on[page] = _stricmp(playlist, folder) == 0;
    }
    {
        int game_on = !playlist || _stricmp(playlist, "SSX Tricky") == 0;
        if (text) json_bool(text, "game_songs", &game_on);
        s_page_on[GAME_PAGE] = (unsigned char)(game_on != 0);
    }
    for (n = 0; n < s_ntracks; n++)
        s_track_on[n] = !(text && json_list_has(text, "songs_off", s_tracks[n]->key));

    s_jukebox_page = -1;
    if (text) {
        char *jukebox = musicpacks_json_string(text, "jukebox_playlist");
        for (page = 0; jukebox && page < s_npages; page++)
            if (_stricmp(jukebox, s_page[page]->folder) == 0) s_jukebox_page = page;
        free(jukebox);
    }
    free(playlist);
    free(text);
}

/* Writes the ticks and settings to custom_music_choices.json (the format
 * read_choices reads). */
static void write_choices(void)
{
    WCHAR path[MAX_PATH];
    FILE *f;
    int page, n, first, any_pack = 0;

    if (!xbox_translate_path("U:\\custom_music_choices.json", path, MAX_PATH)) {
        fprintf(stderr, "[MUSIC] the save folder isn't known: the choices are not saved\n");
        return;
    }
    f = _wfopen(path, L"wb");
    if (!f) {
        fprintf(stderr, "[MUSIC] custom_music_choices.json can't be written: the choices are not saved\n");
        return;
    }
    for (page = 1; page < s_npages; page++) any_pack |= s_page_on[page];

    fprintf(f, "{\n  \"playlist\": \"%s\",\n  \"packs\": [", any_pack ? "Custom" : "SSX Tricky");
    for (page = 1, first = 1; page < s_npages; page++) {
        if (!s_page_on[page]) continue;
        fprintf(f, "%s\"%s\"", first ? "" : ", ", s_page[page]->folder);
        first = 0;
    }
    fprintf(f, "],\n  \"game_songs\": %s,\n  \"songs_off\": [", s_page_on[GAME_PAGE] ? "true" : "false");
    for (n = 0, first = 1; n < s_ntracks; n++) {
        if (s_track_on[n]) continue;
        fprintf(f, "%s\n    \"%s\"", first ? "" : ",", s_tracks[n]->key);
        first = 0;
    }
    fprintf(f, "%s],\n", first ? "" : "\n  ");
    if (s_loudness_chosen) fprintf(f, "  \"loudness\": %.1f,\n", s_loudness);
    if (s_air_chosen) fprintf(f, "  \"air_effect\": %.2f,\n", s_air_strength);
    fprintf(f, "  \"shuffle\": %s,\n", s_shuffle ? "true" : "false");
    fprintf(f, "  \"jukebox_playlist\": \"%s\",\n",
            s_jukebox_page >= 0 ? s_page[s_jukebox_page]->folder : "Mixed");
    fprintf(f, "  \"song_overlay\": %s,\n", s_overlay_on ? "true" : "false");
    fprintf(f, "  \"skip_song_on_restart\": %s\n}\n", s_skip_on_restart ? "true" : "false");
    fclose(f);
    fprintf(stderr, "[MUSIC] choices saved to custom_music_choices.json\n");
}

/* A page's songs are in the playlist: the page is ticked, has a ticked song,
 * and (for "SSX Tricky") a pack is ticked too -- "SSX Tricky" alone is the
 * game's own music, played by the game as shipped. */
static int page_plays(int page)
{
    int any_pack = 0, p, j;
    if (page < 0 || page >= s_npages || !s_page_on[page]) return 0;
    for (p = 1; p < s_npages; p++) any_pack |= s_page_on[p];
    if (!any_pack) return 0;
    for (j = 0; j < s_page[page]->ntracks; j++)
        if (s_track_on[s_page_first[page] + j]) return 1;
    return 0;
}

/* The playlists the pause menu offers: -1 ("Mixed", every page that plays)
 * when more than one page plays, then each page that plays. Returns how many. */
static int jukebox_playlists(int *out, int max)
{
    int count = 0, plays = 0, page;
    for (page = 0; page < s_npages; page++) plays += page_plays(page);
    if (plays > 1 && count < max) out[count++] = -1;
    for (page = 0; page < s_npages && count < max; page++)
        if (page_plays(page)) out[count++] = page;
    return count;
}

/* The playlist: the ticked songs of the pages that play (page_plays), page
 * after page -- "SSX Tricky" first -- or of the one page the pause menu
 * chose. Made at start-up, when the Jukebox Editor closes and when the pause
 * menu picks another playlist (in a race: under s_playlist_lock, which the
 * player thread and the song row take to read it). */
static void build_playlist(void)
{
    const MusicTrack **list = NULL, **old_list;
    int *numbers = NULL, *old_numbers;
    int count = 0, pages = 0, last_page = -1, page, j;

    if (!page_plays(s_jukebox_page)) s_jukebox_page = -1;   /* that page no longer plays: all of them */
    if (s_ntracks > 0) {
        list = (const MusicTrack **)malloc(sizeof *list * (size_t)s_ntracks);
        numbers = (int *)malloc(sizeof *numbers * (size_t)s_ntracks);
        if (!list || !numbers) {
            free((void *)list);
            free(numbers);
            list = NULL;
            numbers = NULL;
        }
    }
    for (page = 0; list && page < s_npages; page++) {
        int added = 0;
        if (!page_plays(page)) continue;
        if (s_jukebox_page >= 0 && page != s_jukebox_page) continue;
        for (j = 0; j < s_page[page]->ntracks; j++) {
            int n = s_page_first[page] + j;
            if (!s_track_on[n]) continue;
            list[count] = s_tracks[n];
            numbers[count] = n;
            count++;
            added = 1;
        }
        if (added) {
            pages++;
            last_page = page;
        }
    }

    EnterCriticalSection(&s_playlist_lock);
    if (pages == 1) snprintf(s_playlist_name, sizeof s_playlist_name, "%s", s_page[last_page]->name);
    else snprintf(s_playlist_name, sizeof s_playlist_name, "Mixed");
    old_list = s_playlist;
    old_numbers = s_playlist_track;
    s_playlist = list;
    s_playlist_track = numbers;
    s_playlist_count = count;
    InterlockedExchange(&s_current_song, -1);
    InterlockedExchange(&s_song_after, -1);
    InterlockedExchange(&s_song_before, -1);
    InterlockedIncrement(&s_playlist_generation);
    LeaveCriticalSection(&s_playlist_lock);
    free((void *)old_list);
    free(old_numbers);
}

static DWORD WINAPI loudness_thread(void *unused);
static DWORD WINAPI player_thread(void *unused);

/* -------------------------------------------------------------------------
 * The loudness cache: custom_music_loudness.txt beside the saves, one line a
 * song: "<LUFS> <file size> <song key>". A song is measured once (about half
 * a second of decoding, in the background) and read from here after that,
 * so starting the game doesn't decode every song again. A song whose file
 * size changed is measured again.
 * ------------------------------------------------------------------------- */

static WCHAR s_cache_path[MAX_PATH];
static long  *s_track_size;                /* by track number: its file's size, 0 unknown */

static long file_size(const char *path)
{
    FILE *f = musicpacks_fopen(path);
    long size = 0;
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
    fclose(f);
    return size > 0 ? size : 0;
}

static void read_loudness_cache(void)
{
    FILE *f;
    char line[1024];
    int n, found = 0;

    if (!xbox_translate_path("U:\\custom_music_loudness.txt", s_cache_path, MAX_PATH)) {
        s_cache_path[0] = 0;
        return;
    }
    f = _wfopen(s_cache_path, L"rb");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        float lufs;
        long size;
        int key_at = 0;
        char *end;
        if (sscanf(line, "%f %ld %n", &lufs, &size, &key_at) < 2 || key_at <= 0) continue;
        for (end = line + key_at; *end && *end != '\r' && *end != '\n'; end++) {}
        *end = 0;
        for (n = 0; n < s_ntracks; n++) {
            if (s_track_measured[n] || strcmp(s_tracks[n]->key, line + key_at) != 0) continue;
            if (!s_track_size[n]) s_track_size[n] = file_size(s_tracks[n]->path);
            if (s_track_size[n] != size) break;    /* the file changed: measure it again */
            s_track_lufs[n] = lufs;
            s_track_measured[n] = 1;
            found++;
            break;
        }
    }
    fclose(f);
    fprintf(stderr, "[MUSIC] loudness of %d songs from custom_music_loudness.txt\n", found);
}

/* Adds a measured song to the cache (loudness thread). */
static void add_to_loudness_cache(int track, float lufs)
{
    FILE *f;
    if (!s_cache_path[0] || !s_track_size || s_tracks[track]->format == MUSIC_GAME_SONG) return;
    if (!s_track_size[track]) s_track_size[track] = file_size(s_tracks[track]->path);
    f = _wfopen(s_cache_path, L"ab");
    if (!f) return;
    fprintf(f, "%.2f %ld %s\n", lufs, s_track_size[track], s_tracks[track]->key);
    fclose(f);
}

/* The loudness thread (once) and the player thread (when it isn't running). */
static void start_threads(void)
{
    HANDLE thread;

    if (!s_loudness_started) {
        s_loudness_started = 1;
        thread = CreateThread(NULL, 0, loudness_thread, NULL, 0, NULL);
        if (thread) {
            SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
            CloseHandle(thread);
        }
    }
    if (!s_player_running) {
        s_player_running = 1;
        thread = CreateThread(NULL, 0, player_thread, NULL, 0, NULL);
        if (!thread) {
            fprintf(stderr, "[MUSIC] the player thread could not start -- the game's own music\n");
            s_player_running = 0;
            return;
        }
        SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
        CloseHandle(thread);
    }
}

/* The playlist from the ticks; custom music plays when it has songs. */
static void apply_playlist(void)
{
    const char *loudness_env = getenv("XBOX_MUSIC_LOUDNESS");

    build_playlist();
    if (s_playlist_count == 0) {
        printf("Custom music: %d packs installed, none ticked; playing the game's own music\n",
               s_library.npacks);
        s_active = 0;
        return;
    }
    if (loudness_env && *loudness_env) s_loudness = (float)atof(loudness_env);
    if (s_loudness > -6.0f) s_loudness = -6.0f;
    if (s_loudness < -40.0f) s_loudness = -40.0f;
    printf("Custom music: \"%s\", %d songs (played at %.1f LUFS)\n", s_playlist_name, s_playlist_count, s_loudness);
    /* The player and loudness threads start when the first race loads (or a
     * preview plays): nothing of custom music runs while the game boots. */
    s_active = 1;
}

/* The game's own songs as page 0, described by ssx_tricky.json (built into
 * the exe: resource SSX_TRICKY_SONGS) and played from jukebox.big. */
static void load_game_songs(void)
{
    HRSRC resource = FindResourceA(NULL, "SSX_TRICKY_SONGS", MAKEINTRESOURCEA(10) /* RT_RCDATA */);
    HGLOBAL loaded = resource ? LoadResource(NULL, resource) : NULL;
    const char *data = loaded ? (const char *)LockResource(loaded) : NULL;
    DWORD size = resource ? SizeofResource(NULL, resource) : 0;
    char *text;

    music_jukebox_load();
    if (!data || size == 0) {
        fprintf(stderr, "[MUSIC] the game's song list (SSX_TRICKY_SONGS) isn't in the exe\n");
    } else if ((text = (char *)malloc((size_t)size + 1)) != NULL) {
        memcpy(text, data, size);
        text[size] = 0;
        if (!musicpacks_game_pack(&s_game, "SSX Tricky", text))
            fprintf(stderr, "[MUSIC] the game's song list isn't valid JSON\n");
        free(text);
    }
    if (!s_game.name) {                                 /* an empty page, still called SSX Tricky */
        memset(&s_game, 0, sizeof s_game);
        s_game.folder = _strdup("SSX Tricky");
        s_game.name = _strdup("SSX Tricky");
    }
}

void custommusic_init(void)
{
    char *folder = music_folder();
    int page, j, total = 0;
    size_t slots;

    InitializeCriticalSection(&s_playlist_lock);

    if (folder) {
        musicpacks_scan(&s_library, folder);
        if (s_library.npacks == 0)
            fprintf(stderr, "[MUSIC] no music packs in %s -- the game's own music\n", folder);
        free(folder);
    }
    load_game_songs();

    s_npages = 1 + s_library.npacks;
    s_page = (const MusicPack **)calloc((size_t)s_npages, sizeof *s_page);
    s_page_first = (int *)calloc((size_t)s_npages, sizeof *s_page_first);
    s_page_on = (unsigned char *)calloc((size_t)s_npages, 1);
    if (!s_page || !s_page_first || !s_page_on) goto out_of_memory;
    s_page[GAME_PAGE] = &s_game;
    for (page = 1; page < s_npages; page++) s_page[page] = &s_library.packs[page - 1];
    for (page = 0; page < s_npages; page++) total += s_page[page]->ntracks;

    slots = total > 0 ? (size_t)total : 1;
    s_tracks = (const MusicTrack **)calloc(slots, sizeof *s_tracks);
    s_track_page = (int *)calloc(slots, sizeof *s_track_page);
    s_track_on = (unsigned char *)calloc(slots, 1);
    s_track_lufs = (volatile float *)calloc(slots, sizeof(float));
    s_track_measured = (volatile unsigned char *)calloc(slots, 1);
    if (!s_tracks || !s_track_page || !s_track_on || !s_track_lufs || !s_track_measured) goto out_of_memory;
    for (page = 0; page < s_npages; page++) {
        s_page_first[page] = s_ntracks;
        for (j = 0; j < s_page[page]->ntracks; j++) {
            const MusicTrack *track = &s_page[page]->tracks[j];
            if (track->loudness < 0.0f) {          /* given by the description: not measured */
                s_track_lufs[s_ntracks] = track->loudness;
                s_track_measured[s_ntracks] = 1;
            }
            s_track_page[s_ntracks] = page;
            s_tracks[s_ntracks++] = track;
        }
    }

    s_track_size = (long *)calloc(slots, sizeof *s_track_size);
    if (s_track_size) read_loudness_cache();
    read_choices();
    apply_playlist();
    return;

out_of_memory:
    fprintf(stderr, "[MUSIC] out of memory -- the game's own music\n");
    s_npages = 0;
    s_ntracks = 0;
}

/* =========================================================================
 * 2. The hook on the audio.inf reader (game thread)
 * ========================================================================= */

/* 0x110AA0(file, level section, sub-section): reads [FELEVELSCALING] then
 * [FE] for the menus, or [IGLEVELSCALING] then the venue's section for a
 * race, into the levels at 0x1C1C58. */
void hook_levels_00110AA0(void);
void hook_levels_00110AA0(void)
{
    uint32_t self = g_ecx;                 /* the reader's object (thiscall) */
    char level_section[24];
    char sub_section[32];
    Place place;

    if (!s_active) {
        sub_00110AA0();
        return;
    }

    /* the arguments, before the call takes them off the stack:
     * [esp] return address, [esp+4] file, [esp+8] level section, [esp+12] sub-section */
    read_guest_string(MEM32(g_esp + 8u), level_section, sizeof level_section);
    read_guest_string(MEM32(g_esp + 12u), sub_section, sizeof sub_section);

    g_ecx = self;
    sub_00110AA0();

    if (strcmp(level_section, "FELEVELSCALING") == 0)      place = PLACE_MENUS;
    else if (strcmp(level_section, "IGLEVELSCALING") == 0) place = PLACE_RACE;
    else return;                                         /* some other read: leave it */

    /* The menus (and the boot, intros included) stay exactly as shipped: the
     * game's own music, its levels untouched. Custom music stops here. */
    restore_song_names();                          /* if a race was left part way */
    InterlockedExchange(&s_race_running, 0);       /* until this race's countdown */
    InterlockedExchange(&s_race_finished, 0);
    InterlockedExchange(&s_current_song, -1);
    s_countdowns = 0;
    if (place == PLACE_MENUS) {
        s_place = place;
        InterlockedIncrement(&s_place_generation);
        fprintf(stderr, "[MUSIC] menus: the game's own music\n");
        return;
    }

    /* the first race: the player and loudness threads start (apply_playlist) */
    start_threads();
    if (!s_player_running) {
        s_active = 0;
        return;
    }

    /* a race: keep the game's music level for custom music. The game's own
     * music plays on through the course preview and the tips; it is
     * silenced from the countdown to the finish (0x11B150 below). */
    s_music_level[place] = clamp_volume(MEMF(LEVEL_MUSIC));

    if (place == PLACE_RACE) snprintf(s_venue, sizeof s_venue, "%s", sub_section);
    s_place = place;
    InterlockedIncrement(&s_place_generation);
    fprintf(stderr, "[MUSIC] race at %s: the game's music until the countdown (its level %.2f kept for custom music)\n",
            s_venue, s_music_level[place]);
}

/* 0x11B610(name, id, volume): starts one of the game's music streams (the
 * race song while the race loads, a new one from the song row). Only
 * logged, with the time, to line it up with the rest of the log. */
void hook_music_start_0011B610(void);
void hook_music_start_0011B610(void)
{
    /* the arguments, before the call takes them off the stack:
     * [esp] return address, [esp+4] name, [esp+8] id, [esp+12] volume */
    uint32_t name = MEM32(g_esp + 4u);
    uint32_t id = MEM32(g_esp + 8u);

    sub_0011B610();

    if (s_active && s_place == PLACE_RACE)
        fprintf(stderr, "[MUSIC] the game starts a music stream (%08X, %08X) at %lu ms\n",
                name, id, (unsigned long)GetTickCount());
}

/* =========================================================================
 * The pause menu's song row shows the custom song
 * ========================================================================= */

/* The row (0xD1F60) shows the name in the manager's song table at the
 * current index. Those names are only shown, never played by (the game picks
 * its stream by position), so while custom music plays the slot of the
 * current index holds the custom song's name; the game's own names are
 * put back at the finish and when the race is left. */

/* A playlist song's name for the row: "Title - Artist", plain ASCII (the
 * game's font has no accents: they lose them), at most 31 characters. */
static void row_name(int song, char *out)
{
    /* U+00C0..U+00FF without their accents */
    static const char latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    const MusicTrack *track = s_playlist[song];
    char text[256];
    const unsigned char *in;
    int n = 0;

    if (track->artist[0]) snprintf(text, sizeof text, "%s - %s", track->title, track->artist);
    else snprintf(text, sizeof text, "%s", track->title);

    for (in = (const unsigned char *)text; *in && n < SONG_NAME_SIZE - 1; in++) {
        if (*in < 0x80) {
            if (*in >= 0x20) out[n++] = (char)*in;
        } else if ((*in & 0xE0) == 0xC0 && in[1]) {            /* two-byte UTF-8 */
            unsigned code = ((unsigned)(*in & 0x1F) << 6) | (in[1] & 0x3F);
            out[n++] = code >= 0xC0 && code <= 0xFF ? latin1[code - 0xC0] : '?';
            in++;
        } else if ((*in & 0xC0) != 0x80) {                    /* anything longer */
            out[n++] = '?';
        }
    }
    out[n] = 0;
}

/* Puts a playlist song's name into a slot of the row's table, keeping the
 * game's own name the first time. Game thread. */
static void show_song_in_slot(uint32_t mgr, int slot, int song)
{
    char name[SONG_NAME_SIZE];
    uint32_t address = mgr + MGR_SONG_NAMES + (uint32_t)slot * SONG_NAME_SIZE;
    int i;

    if (slot < 0 || slot >= SONG_SLOTS) return;
    EnterCriticalSection(&s_playlist_lock);
    if (song < 0 || song >= s_playlist_count) {
        LeaveCriticalSection(&s_playlist_lock);
        return;
    }
    row_name(song, name);
    LeaveCriticalSection(&s_playlist_lock);
    if (!(s_saved_slots & (1u << slot))) {
        for (i = 0; i < SONG_NAME_SIZE; i++) s_saved_names[slot][i] = (char)MEM8(address + i);
        s_saved_slots |= 1u << slot;
    }
    for (i = 0; i < SONG_NAME_SIZE; i++) MEM8(address + i) = (uint8_t)(i < (int)strlen(name) ? name[i] : 0);
}

/* The game's own names back in every slot that was changed. Game thread. */
static void restore_song_names(void)
{
    uint32_t mgr = MEM32(AUDIO_MANAGER_PTR);
    int slot, i;
    if (mgr < 0x10000u || !s_saved_slots) return;
    for (slot = 0; slot < SONG_SLOTS; slot++) {
        if (!(s_saved_slots & (1u << slot))) continue;
        for (i = 0; i < SONG_NAME_SIZE; i++)
            MEM8(mgr + MGR_SONG_NAMES + (uint32_t)slot * SONG_NAME_SIZE + i) = (uint8_t)s_saved_names[slot][i];
    }
    s_saved_slots = 0;
}

/* Keeps the current slot showing the custom song (once a frame, from the
 * audio update). */
static void sync_song_row(uint32_t mgr)
{
    static int shown_slot = -1, shown_song = -1;
    int slot, song = (int)s_current_song;

    if (!s_race_running || song < 0) {
        if (s_saved_slots) restore_song_names();
        shown_slot = shown_song = -1;
        return;
    }
    slot = (int)MEM32(mgr + MGR_SONG_INDEX);
    if (slot == shown_slot && song == shown_song && (s_saved_slots & (1u << slot))) return;
    show_song_in_slot(mgr, slot, song);
    shown_slot = slot;
    shown_song = song;
}

/* 0x11B150: the audio manager hands its music player the volume the player
 * points at (+0xC, the manager's +0x3AD0). From the countdown to the finish
 * that volume is set to 0 and left there: the player reads it again by
 * itself (in the air, for one), so putting the game's value back after the
 * call let the game's song through. The game's value is kept for the finish.
 * MUSICLEVEL (0x1C1C5C), which the player also multiplies in (0x11ACE4), is
 * held at 0 for the same time. */
void hook_music_volume_0011B150(void);
void hook_music_volume_0011B150(void)
{
    uint32_t mgr = g_ecx, player, volume_ptr = 0;

    if (((s_active && s_race_running) || s_preview_silenced) && mgr >= 0x10000u) {
        player = MEM32(mgr + MGR_MUSIC_PLAYER);
        if (player >= 0x10000u) volume_ptr = MEM32(player + 0xC);
        if (volume_ptr >= 0x10000u) {
            if (MEMF(volume_ptr) > 0.0f) s_held_player_volume = MEMF(volume_ptr);
            MEMF(volume_ptr) = 0.0f;
        }
    }
    g_ecx = mgr;
    sub_0011B150();
}

/* The finish (or leaving the race): the game's music gets its level and
 * volume back. */
static void push_music_volume(void);
static void restore_game_music(void)
{
    uint32_t mgr = MEM32(AUDIO_MANAGER_PTR), player, volume_ptr;
    MEMF(LEVEL_MUSIC) = s_held_music_level;
    if (mgr >= 0x10000u) {
        player = MEM32(mgr + MGR_MUSIC_PLAYER);
        volume_ptr = player >= 0x10000u ? MEM32(player + 0xC) : 0;
        if (volume_ptr >= 0x10000u) MEMF(volume_ptr) = s_held_player_volume;
    }
    push_music_volume();
}

/* Hands the music player its volume now (the countdown silences the game's
 * music, the finish brings it back). Called on the game thread, from a hook. */
static void push_music_volume(void)
{
    uint32_t mgr = MEM32(AUDIO_MANAGER_PTR);
    uint32_t saved_eax = g_eax, saved_ecx = g_ecx, saved_edx = g_edx, saved_esp = g_esp;
    if (mgr < 0x10000u) return;
    g_esp -= 4;
    MEM32(g_esp) = 0;                    /* the return address the call takes off */
    g_ecx = mgr;
    hook_music_volume_0011B150();
    g_esp = saved_esp;
    g_eax = saved_eax;
    g_ecx = saved_ecx;
    g_edx = saved_edx;
}

/* 0x11D230(channel, 0, item, 0): plays an item of a stream channel. On the
 * jukebox channel in a race, that is the game's other music (from
 * jukebox.big) -- custom music steps aside for it, as the game's own song
 * does. Logged, with the race music's state, to tell the moments apart. */
void hook_stream_play_0011D230(void);
void hook_stream_play_0011D230(void)
{
    uint32_t mgr = g_ecx;
    uint32_t channel = MEM32(g_esp + 4u), item = MEM32(g_esp + 12u);

    sub_0011D230();

    if (!s_active || s_place != PLACE_RACE) return;
    fprintf(stderr, "[MUSIC] the game plays stream item %u on channel %u at %lu ms (race music state %u)\n",
            item, channel, (unsigned long)GetTickCount(),
            mgr >= 0x10000u ? MEM32(mgr + MGR_MUSIC_STATE) : 0u);
    if (channel == JUKEBOX_CHANNEL && s_race_running) s_jukebox_started = 1;
}

/* A stream channel's status (0x11D290): 0 or 1 idle or done, 2 and up busy
 * (the game starts its next item once it drops to 1 or below). */
static uint32_t stream_status(uint32_t mgr, uint32_t channel)
{
    uint32_t saved_eax = g_eax, saved_ecx = g_ecx, saved_edx = g_edx, saved_esp = g_esp, status;
    g_esp -= 4;
    MEM32(g_esp) = channel;
    g_esp -= 4;
    MEM32(g_esp) = 0;                    /* the return address the call takes off */
    g_ecx = mgr;
    sub_0011D290();
    status = g_eax;
    g_esp = saved_esp;
    g_eax = saved_eax;
    g_ecx = saved_ecx;
    g_edx = saved_edx;
    return status;
}

/* 0x115EE0(dt, flag): the audio manager's update, once a frame. Afterwards:
 * is a jukebox song playing in this race? */
void hook_audio_update_00115EE0(void);
void hook_audio_update_00115EE0(void)
{
    static uint32_t last_status = 0xFFFFFFFFu, last_state = 0xFFFFFFFFu;
    uint32_t mgr = g_ecx, status, state;
    LONG playing;

    sub_00115EE0();

    if (!s_active || s_place != PLACE_RACE || mgr < 0x10000u) {
        InterlockedExchange(&s_jukebox_playing, 0);
        return;
    }
    sync_song_row(mgr);
    status = stream_status(mgr, JUKEBOX_CHANNEL);
    state = MEM32(mgr + MGR_MUSIC_STATE);
    if (status != last_status || state != last_state) {
        fprintf(stderr, "[MUSIC] jukebox channel status %u, race music state %u at %lu ms\n",
                status, state, (unsigned long)GetTickCount());
        last_status = status;
        last_state = state;
    }
    playing = s_race_running && s_jukebox_started && status >= 2;
    if (InterlockedExchange(&s_jukebox_playing, playing) != playing)
        fprintf(stderr, "[MUSIC] %s\n", playing ? "a jukebox song plays: custom music steps aside"
                                                  : "the jukebox song is over: custom music again");
}

/* The race's state machine (the state number at +0x1C, its name at +0x68):
 * 1 PreRace, 2 StartRace, 3 Countdown, 4 Race, 5 EndRace. The course
 * preview and the tips come before the countdown; custom music starts when
 * the countdown does (5, 4, 3, 2, 1, go), or when the race does for an
 * event without one. Each entry function is called through the state's
 * table, so these hooks need no translation. */
static void race_music_starts(const char *state)
{
    if (!s_active || s_place != PLACE_RACE) return;
    if (s_race_finished && strcmp(state, "the race") == 0) return;   /* riding out after the finish */
    if (InterlockedExchange(&s_race_running, 1) == 0) {
        fprintf(stderr, "[MUSIC] %s at %lu ms: custom music starts\n", state,
                (unsigned long)GetTickCount());
        s_held_music_level = MEMF(LEVEL_MUSIC);
        MEMF(LEVEL_MUSIC) = 0.0f;
        s_jukebox_started = 0;
        push_music_volume();                       /* the game's song goes quiet */
    }
}

void hook_countdown_0002CE53(void);
void hook_countdown_0002CE53(void)
{
    sub_0002CE53();
    InterlockedExchange(&s_race_finished, 0);      /* a new start (or a restart) */
    if (s_active && s_place == PLACE_RACE && ++s_countdowns > 1) {
        InterlockedExchange(&s_restarted, 1);
        fprintf(stderr, "[MUSIC] the track was restarted: %s\n",
                s_skip_on_restart ? "the next song" : "the same song");
    }
    race_music_starts("the countdown");
}

void hook_race_0002CE6A(void);
void hook_race_0002CE6A(void)
{
    sub_0002CE6A();
    race_music_starts("the race");
}

/* The finish: custom music fades out; the next race (or a restart, through
 * the countdown again) starts the next song. */
void hook_end_race_0002CE81(void);
void hook_end_race_0002CE81(void)
{
    sub_0002CE81();
    InterlockedExchange(&s_race_finished, 1);
    if (s_active && InterlockedExchange(&s_race_running, 0) != 0) {
        fprintf(stderr, "[MUSIC] the race is over at %lu ms: custom music stops\n",
                (unsigned long)GetTickCount());
        restore_game_music();                      /* the game's own music again */
        restore_song_names();
    }
}

/* =========================================================================
 * The pause menu's sound options: "jukebox playlist" and "skip song on
 * track restart"
 * ========================================================================= */

/* The sound options screen (built by 0xDCF20) keeps its rows in a table at
 * +0x1004, 24 bytes a row:
 *   +0 type, +8 value, +0xC number of values, +0x10 wraps, +0x14 label (UTF-16)
 * with the number of rows at +0x1000 and room for 10. Left / right on a
 * row with values is handled for every row alike (0xD2610); the type only
 * decides what else happens and what is drawn after the label (0xD1F60).
 * Our rows have types of their own, so the game does nothing more with them;
 * their values are drawn by the label hook below, in the value column, as
 * the game draws its own list values.
 *
 * With custom music on, the game's "song" row becomes "jukebox playlist":
 * left / right picks the playlist, and the playlist's name and the song
 * playing are shown smaller, centred between the row's gold arrows. On that
 * row A (Cross) skips to the next song, and an "accept" prompt shows above
 * "back": white on the playlist row, dimmed on the others (where A does
 * nothing). "skip song on restart" goes right under the playlist row (if
 * there is room: two-player races already fill the ten rows). */
#define OPTIONS_ROWS          0x1004u
#define OPTIONS_ROW_COUNT     0x1000u
#define OPTIONS_CURRENT_ROW   0xFFCu
#define OPTIONS_ROW_SIZE      24u
#define OPTIONS_MAX_ROWS      10
#define ROW_TYPE_SKIP_SONG    0x40u       /* not one of the game's (8 .. 0x15) */
#define ROW_TYPE_PLAYLIST     0x41u
#define MAX_PLAYLISTS         64

/* The playlist row's texts, between the gold arrows 0xD1F60 draws on the
 * current row: the left one at the value column - 23, the right one at the
 * value column + 140 (the width of a slider, 135, + 5: our rows have no
 * value the game measures). */
#define PLAYLIST_TEXT_LEFT    296.0f      /* just right of the left arrow */
#define PLAYLIST_TEXT_RIGHT   443.0f      /* just left of the right arrow */
#define PLAYLIST_NAME_SCALE   0.8f        /* the name: this much of the row's text size */
#define PLAYLIST_NAME_RAISE   3.0f        /* ...this far above the row's text */
#define SONG_LINE_BELOW       9.0f        /* the song: this far under the row's text */
#define SONG_LINE_SCALE       0.55f       /* ...this much of the row's text size */
#define SONG_LINE_BRIGHTNESS  0.75f

/* The "accept" prompt: drawn as the game draws "back" (0xD06C0), a line above. */
#define BUTTONS_ACCEPT        0x880u      /* A or Start, in a menu's pressed buttons (0xCA6F0) */
#define SHAPE_PROMPT_ACCEPT   0x61u       /* the A glyph */
#define ACCEPT_LINE_ABOVE     16.0f
#define VALUE_COLUMN_X        0x19BF7Cu   /* the float x the game draws values at */
#define TEXT_COLOUR           0x1BAF70u   /* the text colour: alpha, red, green, blue floats */

static uint32_t s_row_texts;              /* guest UTF-16 texts of our rows, at these offsets: */
#define ROW_LABEL            0u           /* "skip song on restart" */
#define ROW_OFF             64u
#define ROW_ON              80u
#define ROW_PLAYLIST_LABEL  96u           /* "jukebox playlist" */
#define ROW_PLAYLIST_NAME  144u           /* the playlist's name (at most 39 letters) */
#define ROW_SONG           240u           /* the song playing (at most 59 letters) */
#define ROW_ACCEPT         368u           /* "accept" */
#define ROW_ACCEPT_LIST    384u           /* the prompt box's list of texts: one pointer, to "accept" */
#define ROW_ACCEPT_ENABLED 388u           /* ...and of "enabled" bytes: 0 draws it dimmed */
#define ROW_NOW_LABEL      400u           /* "now playing" */
#define ROW_NOW_SONG       432u           /* the race banner's song (at most 89 letters) */
#define NOW_SONG_LETTERS    89u
#define ROW_OVERLAY_LABEL  624u           /* "song/artist overlay" */
#define ROW_TEXTS_SIZE     672u

/* Plain ASCII into guest UTF-16 (at most `max` letters): accents dropped as
 * the game's font has none, and no '%' (the text is drawn as a format). */
static void put_utf16(uint32_t at, const char *text, uint32_t max)
{
    static const char latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    const unsigned char *in;
    uint32_t n = 0;
    for (in = (const unsigned char *)text; *in && n < max; in++) {
        int c;
        if (*in < 0x80) c = *in;
        else if ((*in & 0xE0) == 0xC0 && in[1]) {
            unsigned code = ((unsigned)(*in & 0x1F) << 6) | (in[1] & 0x3F);
            c = code >= 0xC0 && code <= 0xFF ? latin1[code - 0xC0] : '?';
            in++;
        } else if ((*in & 0xC0) == 0x80) continue;
        else c = '?';
        if (c < 0x20 || c == '%') continue;
        MEM16(at + 2u * n++) = (uint16_t)c;
    }
    MEM16(at + 2u * n) = 0;
}

static int row_texts_ready(void)
{
    if (!s_row_texts) {
        s_row_texts = xbox_HeapAlloc(ROW_TEXTS_SIZE, 16);
        if (!s_row_texts) return 0;
        put_utf16(s_row_texts + ROW_LABEL, "skip song on restart", 31);
        put_utf16(s_row_texts + ROW_OFF, "off", 7);
        put_utf16(s_row_texts + ROW_ON, "on", 7);
        put_utf16(s_row_texts + ROW_PLAYLIST_LABEL, "jukebox playlist", 23);
        put_utf16(s_row_texts + ROW_PLAYLIST_NAME, "", 39);
        put_utf16(s_row_texts + ROW_SONG, "", 59);
        put_utf16(s_row_texts + ROW_ACCEPT, "accept", 7);
        MEM32(s_row_texts + ROW_ACCEPT_LIST) = s_row_texts + ROW_ACCEPT;
        MEM8(s_row_texts + ROW_ACCEPT_ENABLED) = 0;
        put_utf16(s_row_texts + ROW_NOW_LABEL, "now playing", 15);
        put_utf16(s_row_texts + ROW_NOW_SONG, "", NOW_SONG_LETTERS);
        put_utf16(s_row_texts + ROW_OVERLAY_LABEL, "song/artist overlay", 23);
    }
    return 1;
}

/* A guest UTF-16 label reads `text` (ASCII, case not minded). */
static int label_is(uint32_t label, const char *text)
{
    uint32_t i;
    if (label < 0x10000u) return 0;
    for (i = 0; text[i]; i++) {
        uint16_t c = MEM16(label + 2u * i);
        if (c >= 'A' && c <= 'Z') c = (uint16_t)(c + 'a' - 'A');
        if (c != (uint8_t)text[i]) return 0;
    }
    return MEM16(label + 2u * i) == 0;
}

/* The playlist's name and the song playing, into the row's texts. */
static void update_playlist_texts(void)
{
    char song[256];
    int current;

    song[0] = 0;
    EnterCriticalSection(&s_playlist_lock);
    put_utf16(s_row_texts + ROW_PLAYLIST_NAME, s_playlist_name, 39);
    current = (int)s_current_song;
    if (current >= 0 && current < s_playlist_count) {
        const MusicTrack *track = s_playlist[current];
        if (track->artist[0]) snprintf(song, sizeof song, "%s - %s", track->title, track->artist);
        else snprintf(song, sizeof song, "%s", track->title);
    }
    LeaveCriticalSection(&s_playlist_lock);
    put_utf16(s_row_texts + ROW_SONG, song, 59);
}

/* The playlist row's value: the pause menu's choice among jukebox_playlists. */
static uint32_t playlist_row_value(const int *playlists, int count)
{
    int i;
    for (i = 0; i < count; i++)
        if (playlists[i] == s_jukebox_page) return (uint32_t)i;
    return 0;
}

/* The pause menu's "skip song on restart" row changed: saved with the
 * rest of the choices. */
static void save_skip_on_restart(void)
{
    write_choices();
}

/* Copies the sound options' row `from` over row `to`. */
static void copy_row(uint32_t screen, uint32_t from, uint32_t to)
{
    uint32_t b;
    for (b = 0; b < OPTIONS_ROW_SIZE; b += 4)
        MEM32(screen + OPTIONS_ROWS + to * OPTIONS_ROW_SIZE + b) =
            MEM32(screen + OPTIONS_ROWS + from * OPTIONS_ROW_SIZE + b);
}

/* The rows in this order: the game's rows as they were, then "jukebox
 * playlist" and "skip song on restart" at the bottom. */
static void put_our_rows_last(uint32_t screen, uint32_t count)
{
    uint8_t saved[OPTIONS_MAX_ROWS][OPTIONS_ROW_SIZE];
    uint32_t order[OPTIONS_MAX_ROWS], type[OPTIONS_MAX_ROWS], n = 0, i, b;

    for (i = 0; i < count; i++) {
        for (b = 0; b < OPTIONS_ROW_SIZE; b++)
            saved[i][b] = MEM8(screen + OPTIONS_ROWS + i * OPTIONS_ROW_SIZE + b);
        type[i] = MEM32(screen + OPTIONS_ROWS + i * OPTIONS_ROW_SIZE);
    }
    for (i = 0; i < count; i++)
        if (type[i] != ROW_TYPE_PLAYLIST && type[i] != ROW_TYPE_SKIP_SONG) order[n++] = i;
    for (i = 0; i < count; i++) if (type[i] == ROW_TYPE_PLAYLIST) order[n++] = i;
    for (i = 0; i < count; i++) if (type[i] == ROW_TYPE_SKIP_SONG) order[n++] = i;

    for (i = 0; i < n; i++)
        for (b = 0; b < OPTIONS_ROW_SIZE; b++)
            MEM8(screen + OPTIONS_ROWS + i * OPTIONS_ROW_SIZE + b) = saved[order[i]][b];
}

/* 0xDCF20: builds the pause menu's sound options. Afterwards, with custom
 * music on, the "song" row becomes "jukebox playlist" and our row goes
 * right under it (if there is room: two-player races already fill the ten
 * rows), and the two go to the bottom. */
void hook_sound_options_000DCF20(void);
void hook_sound_options_000DCF20(void)
{
    uint32_t screen = g_ecx, count, row, i, skip_at;

    sub_000DCF20();

    if (!s_active || screen < 0x10000u || !row_texts_ready()) return;
    s_overlay_row_current = 0;
    count = MEM32(screen + OPTIONS_ROW_COUNT);
    if (count > OPTIONS_MAX_ROWS) return;
    skip_at = count;                               /* no playlist row: at the end */

    /* the game's "song" row: "jukebox playlist" */
    {
        int playlists[MAX_PLAYLISTS], n = jukebox_playlists(playlists, MAX_PLAYLISTS);
        for (i = 0; i < count && n > 0; i++) {
            row = screen + OPTIONS_ROWS + i * OPTIONS_ROW_SIZE;
            if (!label_is(MEM32(row + 0x14), "song")) continue;
            MEM32(row + 0x0) = ROW_TYPE_PLAYLIST;
            MEM32(row + 0x4) = 0;
            MEM32(row + 0x8) = playlist_row_value(playlists, n);
            MEM32(row + 0xC) = (uint32_t)n;
            MEM8(row + 0x10) = 1;                  /* wraps: no slider is drawn */
            MEM32(row + 0x14) = s_row_texts + ROW_PLAYLIST_LABEL;
            update_playlist_texts();
            skip_at = i + 1;
            break;
        }
    }

    if (count < OPTIONS_MAX_ROWS) {
        /* the rows from skip_at on move down one */
        for (i = count; i > skip_at; i--) copy_row(screen, i - 1, i);
        row = screen + OPTIONS_ROWS + skip_at * OPTIONS_ROW_SIZE;
        MEM32(row + 0x0) = ROW_TYPE_SKIP_SONG;
        MEM32(row + 0x4) = 0;
        MEM32(row + 0x8) = s_skip_on_restart ? 1u : 0u;
        MEM32(row + 0xC) = 2;                      /* off, on */
        MEM32(row + 0x10) = 0;
        MEM8(row + 0x10) = 1;                      /* wraps: no slider is drawn */
        MEM32(row + 0x14) = s_row_texts + ROW_LABEL;
        MEM32(screen + OPTIONS_ROW_COUNT) = ++count;
    }
    put_our_rows_last(screen, count);
}

/* The screen's current row is the playlist row. */
static int on_playlist_row(uint32_t screen)
{
    uint32_t current = MEM32(screen + OPTIONS_CURRENT_ROW);
    if (current >= OPTIONS_MAX_ROWS || current >= MEM32(screen + OPTIONS_ROW_COUNT)) return 0;
    return MEM32(screen + OPTIONS_ROWS + current * OPTIONS_ROW_SIZE) == ROW_TYPE_PLAYLIST;
}

/* The screen has a playlist row. */
static int has_playlist_row(uint32_t screen)
{
    uint32_t i, count = MEM32(screen + OPTIONS_ROW_COUNT);
    for (i = 0; i < count && i < OPTIONS_MAX_ROWS; i++)
        if (MEM32(screen + OPTIONS_ROWS + i * OPTIONS_ROW_SIZE) == ROW_TYPE_PLAYLIST) return 1;
    return 0;
}

/* Calls a guest function: `self` in ecx (any value for cdecl), `n` arguments.
 * The registers and the stack are put back afterwards. Returns eax. */
static uint32_t guest_call(void (*fn)(void), uint32_t self, int n, const uint32_t *args)
{
    uint32_t saved_eax = g_eax, saved_ecx = g_ecx, saved_edx = g_edx, saved_esp = g_esp, result;
    int i;
    for (i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;                  /* the return address the call takes off */
    g_ecx = self;
    fn();
    result = g_eax;
    g_esp = saved_esp; g_eax = saved_eax; g_ecx = saved_ecx; g_edx = saved_edx;
    return result;
}

static uint32_t float_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float bits_float(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

/* Draws guest UTF-16 `text` at x, y in grey `brightness` (1 is white), at
 * `scale`, with the label's font (0xC2700, cdecl: font, scale, x, y, format). */
static void draw_text_at(uint32_t font, float scale, float x, float y, uint32_t text, float brightness)
{
    uint32_t colour[4], args[5];
    int i;

    for (i = 0; i < 4; i++) colour[i] = MEM32(TEXT_COLOUR + 4u * i);
    for (i = 1; i < 4; i++) MEMF(TEXT_COLOUR + 4u * i) = brightness;
    args[0] = font; args[1] = float_bits(scale); args[2] = float_bits(x); args[3] = float_bits(y);
    args[4] = text;
    guest_call(sub_000C2700, font, 5, args);
    for (i = 0; i < 4; i++) MEM32(TEXT_COLOUR + 4u * i) = colour[i];
}

/* The width of guest UTF-16 `text` at `scale` (0xC2B60). */
static float text_width(uint32_t font, float scale, uint32_t text)
{
    uint32_t args[3];
    int32_t width;
    args[0] = text; args[1] = 0; args[2] = float_bits(scale);
    width = (int32_t)guest_call(sub_000C2B60, font, 3, args);
    return width > 0 && width < 4000 ? (float)width : 0.0f;
}

/* Text centred between the playlist row's arrows, made smaller to fit. */
static void draw_between_arrows(uint32_t font, float scale, float y, uint32_t text, float brightness)
{
    const float room = PLAYLIST_TEXT_RIGHT - PLAYLIST_TEXT_LEFT;
    float width = text_width(font, scale, text);
    if (width > room) {
        scale *= room / width;
        width = text_width(font, scale, text);
    }
    draw_text_at(font, scale, (PLAYLIST_TEXT_LEFT + PLAYLIST_TEXT_RIGHT - width) * 0.5f, y, text,
                 brightness);
}

/* =========================================================================
 * The pause menu's "song/artist overlay" row
 * ========================================================================= */

/* The sound options' table has room for ten rows, and with "jukebox
 * playlist" and "skip song on restart" all ten are taken. "song/artist
 * overlay" is an eleventh row of our own, not in the table: drawn under the
 * last row (after that row's label, 0xC3110), with the whole list moved up
 * half a row so the eleven stay centred (0xD1F60 centres the rows on
 * LIST_MIDDLE_Y, which is lowered while it draws). While it is the current
 * row the screen's current row is set past the last (no row of the game's
 * is gold), and its buttons are handled here instead of by 0xD2610: up /
 * down move off it (wrapping round as the game's rows do), left / right
 * turn the overlay on or off, back goes back from the last row. */
#define LIST_MIDDLE_Y         0x198EF8u   /* float: the rows are centred on it */
#define ROW_PITCH_SCALE       0x19BE98u   /* float: the font's height times this ... */
#define ROW_PITCH_ADD         0x19BF18u   /* float: ... plus this, a row's height */
#define LABEL_COLON_X         0x19BF80u   /* float: the labels' ':' */
#define LABEL_COLON           0x19CB8Cu   /* UTF-16 ":" */
#define SHAPE_ARROW_LEFT      0x2Bu       /* the gold arrows of the current row */
#define SHAPE_ARROW_RIGHT     0x2Cu
#define ARROW_LEFT_X          (-23.0f)    /* from the value column */
#define ARROW_RIGHT_X         140.0f
#define ARROW_SIZE            0.8f        /* of the shape's own size */
#define BUTTONS_UP            0x20001u    /* in a menu's pressed buttons (0xCA6F0) */
#define BUTTONS_DOWN          0x40002u
#define BUTTONS_LEFT_RIGHT    0x18000Cu
#define BUTTONS_BACK          0x140u
#define GOLD_R                0.9530f     /* the current row's gold (0xD1F60) */
#define GOLD_G                0.7290f
#define GOLD_B                0.1061f

void sub_000C30C0(void);   /* draws a text left-aligned (thiscall font: scale, x, y, text; ret 0x10) */
void sub_000F24E0(void);   /* a shape of the menus' atlas (thiscall atlas: number; ret 4) */
void sub_000F4380(void);   /* draws a shape (thiscall shape: x, y, width, height, 0; ret 0x14) */
void sub_0010E9D0(void);   /* the menus' "move" sound (thiscall audio manager) */

static uint32_t s_sound_screen_drawing;   /* the sound options screen 0xD1F60 is drawing */

/* The screen's font (its labels') and the menus' atlas. */
static uint32_t screen_font(uint32_t screen)
{
    uint32_t menu = MEM32(screen + 0xE78);
    return menu >= 0x10000u ? MEM32(MEM32(menu + 4) + screen + 0xE80) : 0;
}

static uint32_t screen_atlas(uint32_t screen)
{
    uint32_t menu = MEM32(screen + 0xE78);
    return menu >= 0x10000u ? MEM32(MEM32(menu + 4) + screen + 0xE7C) : 0;
}

/* A row's height on this screen, as 0xD1F60 works it out. */
static float row_pitch(uint32_t screen)
{
    uint32_t font = screen_font(screen);
    if (font < 0x10000u) return 0.0f;
    return (float)(int32_t)MEM32(font + 0xC) * MEMF(ROW_PITCH_SCALE) + MEMF(ROW_PITCH_ADD);
}

/* The buttons pressed this frame, read as the screen reads them (0xCA6F0).
 * The read marks them taken (in the pad's +8, the pad kept at
 * LAST_MENU_PAD); `give_back` hands them back for the screen's own read. */
#define LAST_MENU_PAD         0x1E9414u
static uint32_t read_buttons(uint32_t screen, int give_back)
{
    uint32_t menu = MEM32(screen + 0xE78), arg = 0xFFFFFFFFu, buttons, pad_before, pad;
    if (menu < 0x10000u) return 0;
    pad_before = MEM32(LAST_MENU_PAD);
    buttons = guest_call(sub_000CA6F0, MEM32(menu + 4) + screen + 0xE78, 1, &arg);
    pad = MEM32(LAST_MENU_PAD);
    if (give_back && buttons && pad >= 0x10000u) MEM32(pad + 8) &= ~buttons;
    MEM32(LAST_MENU_PAD) = pad_before;
    return buttons;
}

static void move_sound(void)
{
    guest_call(sub_0010E9D0, MEM32(AUDIO_MANAGER_PTR), 0, 0);
}

/* The buttons, for our eleventh row: 1 when they were handled here (the
 * screen's 0xD2610 is then not called), 0 to leave them to the screen.
 * Buttons handled here are read a second time without giving them back, so
 * they count as taken. */
static int overlay_row_buttons(uint32_t screen)
{
    uint32_t count = MEM32(screen + OPTIONS_ROW_COUNT);
    uint32_t current = MEM32(screen + OPTIONS_CURRENT_ROW);
    uint32_t buttons = read_buttons(screen, 1);

    if (count == 0 || count > OPTIONS_MAX_ROWS) return 0;
    if (s_overlay_row_current) {
        if (buttons & BUTTONS_BACK) {             /* back, as from the last row */
            s_overlay_row_current = 0;
            MEM32(screen + OPTIONS_CURRENT_ROW) = count - 1;
            return 0;
        }
        if (buttons) read_buttons(screen, 0);
        if (buttons & BUTTONS_UP) {
            s_overlay_row_current = 0;
            MEM32(screen + OPTIONS_CURRENT_ROW) = count - 1;
            move_sound();
        } else if (buttons & BUTTONS_DOWN) {
            s_overlay_row_current = 0;
            MEM32(screen + OPTIONS_CURRENT_ROW) = 0;
            move_sound();
        } else if (buttons & BUTTONS_LEFT_RIGHT) {
            s_overlay_on = !s_overlay_on;
            move_sound();
            fprintf(stderr, "[MUSIC] pause menu: song/artist overlay %s\n", s_overlay_on ? "on" : "off");
            write_choices();
        } else {
            MEM32(screen + OPTIONS_CURRENT_ROW) = count;   /* past the last: no row of the game's is gold */
        }
        return 1;
    }
    if (((buttons & BUTTONS_DOWN) && current == count - 1) || ((buttons & BUTTONS_UP) && current == 0)) {
        read_buttons(screen, 0);
        s_overlay_row_current = 1;
        MEM32(screen + OPTIONS_CURRENT_ROW) = count;
        move_sound();
        return 1;
    }
    return 0;
}

/* Draws a shape of the menus' atlas at x, y, at ARROW_SIZE. */
static void draw_arrow(uint32_t atlas, uint32_t number, float x, float y)
{
    uint32_t shape, args[5];
    shape = guest_call(sub_000F24E0, atlas, 1, &number);
    if (shape < 0x10000u) return;
    args[0] = float_bits(x);
    args[1] = float_bits(y);
    args[2] = float_bits(MEMF(shape + 4) * ARROW_SIZE);
    args[3] = float_bits(MEMF(shape + 8) * ARROW_SIZE);
    args[4] = 0;
    guest_call(sub_000F4380, shape, 5, args);
}

/* Our eleventh row, a row under the last one drawn at y (its label at
 * label_x, right-aligned, as the game draws its labels). */
static void draw_overlay_row(uint32_t screen, uint32_t font, float scale, float label_x, float y)
{
    uint32_t colour[4], args[4];
    float red = 1.0f, green = 1.0f, blue = 1.0f;
    int i;

    y += row_pitch(screen);
    for (i = 0; i < 4; i++) colour[i] = MEM32(TEXT_COLOUR + 4u * i);
    if (s_overlay_row_current) { red = GOLD_R; green = GOLD_G; blue = GOLD_B; }
    MEMF(TEXT_COLOUR + 4u) = red;
    MEMF(TEXT_COLOUR + 8u) = green;
    MEMF(TEXT_COLOUR + 12u) = blue;
    args[0] = float_bits(scale); args[1] = float_bits(label_x); args[2] = float_bits(y);
    args[3] = s_row_texts + ROW_OVERLAY_LABEL;
    guest_call(sub_000C3110, font, 4, args);
    args[1] = MEM32(LABEL_COLON_X); args[3] = LABEL_COLON;
    guest_call(sub_000C30C0, font, 4, args);
    if (s_overlay_row_current) {
        uint32_t atlas = screen_atlas(screen);
        if (atlas >= 0x10000u) {
            draw_arrow(atlas, SHAPE_ARROW_LEFT, MEMF(VALUE_COLUMN_X) + ARROW_LEFT_X, y + 1.0f);
            draw_arrow(atlas, SHAPE_ARROW_RIGHT, MEMF(VALUE_COLUMN_X) + ARROW_RIGHT_X, y + 1.0f);
        }
    }
    for (i = 0; i < 4; i++) MEM32(TEXT_COLOUR + 4u * i) = colour[i];
    draw_text_at(font, scale, MEMF(VALUE_COLUMN_X), y,
                 s_row_texts + (s_overlay_on ? ROW_ON : ROW_OFF), 1.0f);
}

/* 0xC3110: draws a label, right-aligned. After one of our rows' labels, its
 * value: "on" / "off" in the value column, white like the game's own
 * values, or the playlist's name with the song playing under it, smaller,
 * between the arrows. After the last row's label, our eleventh row. */
void hook_draw_label_000C3110(void);
void hook_draw_label_000C3110(void)
{
    uint32_t font = g_ecx;
    float scale = bits_float(MEM32(g_esp + 4u)), x = bits_float(MEM32(g_esp + 8u));
    float y = bits_float(MEM32(g_esp + 12u));
    uint32_t text = MEM32(g_esp + 16u), screen = s_sound_screen_drawing;

    sub_000C3110();

    if (!s_row_texts) return;
    if (screen) {                                  /* the last row's label: our eleventh row under it */
        uint32_t count = MEM32(screen + OPTIONS_ROW_COUNT);
        if (count > 0 && count <= OPTIONS_MAX_ROWS &&
            text == MEM32(screen + OPTIONS_ROWS + (count - 1) * OPTIONS_ROW_SIZE + 0x14))
            draw_overlay_row(screen, font, scale, x, y);
    }
    if (text == s_row_texts + ROW_LABEL) {
        draw_text_at(font, scale, MEMF(VALUE_COLUMN_X), y,
                     s_row_texts + (s_skip_on_restart ? ROW_ON : ROW_OFF), 1.0f);
    } else if (text == s_row_texts + ROW_PLAYLIST_LABEL) {
        update_playlist_texts();
        draw_between_arrows(font, scale * PLAYLIST_NAME_SCALE, y - PLAYLIST_NAME_RAISE,
                            s_row_texts + ROW_PLAYLIST_NAME, 1.0f);
        if (MEM16(s_row_texts + ROW_SONG))
            draw_between_arrows(font, scale * SONG_LINE_SCALE, y + SONG_LINE_BELOW,
                                s_row_texts + ROW_SONG, SONG_LINE_BRIGHTNESS);
    }
}

/* The sound options screen drawn last, and when (GetTickCount): its "back"
 * prompt is drawn around it (0xD14F0). */
static uint32_t s_drawing_screen;
static DWORD    s_drawing_time;

/* 0xD1F60: draws the pause menu's sound options. */
void hook_sound_draw_000D1F60(void);
void hook_sound_draw_000D1F60(void)
{
    uint32_t screen = g_ecx, middle = MEM32(LIST_MIDDLE_Y);
    int ours = s_active && s_row_texts && screen >= 0x10000u && has_playlist_row(screen);

    if (ours) {                                    /* eleven rows: up half a row */
        s_sound_screen_drawing = screen;
        MEMF(LIST_MIDDLE_Y) = bits_float(middle) - row_pitch(screen) * 0.5f;
    }
    sub_000D1F60();
    MEM32(LIST_MIDDLE_Y) = middle;
    s_sound_screen_drawing = 0;
    if (ours) {
        s_drawing_screen = screen;
        s_drawing_time = GetTickCount();
    }
}

/* 0xD06C0: a pause menu's prompt or list box (ecx: the box, its +8 the font,
 * +0x68 its alpha; arguments taken off by the caller):
 *   x, y, flags, title, texts[], count, current (gold, -1 none),
 *   glyph shape (-1 none), scale, ?, ?, enabled[] (0: dimmed)
 * After the sound options' "back", "accept" with the A glyph a line above
 * it: white on the playlist row, dimmed on the others. */
void hook_prompt_box_000D06C0(void);
void hook_prompt_box_000D06C0(void)
{
    uint32_t args[12], screen = s_drawing_screen, box = g_ecx;
    int i, is_back;

    for (i = 0; i < 12; i++) args[i] = MEM32(g_esp + 4u + 4u * i);
    sub_000D06C0();

    if (!screen || !s_row_texts || GetTickCount() - s_drawing_time > 200) return;
    is_back = args[5] == 1 && args[4] >= 0x10000u && label_is(MEM32(args[4]), "back");
    if (!is_back) return;
    MEM8(s_row_texts + ROW_ACCEPT_ENABLED) = on_playlist_row(screen) ? 1 : 0;
    args[1] = float_bits(bits_float(args[1]) - ACCEPT_LINE_ABOVE);
    args[4] = s_row_texts + ROW_ACCEPT_LIST;
    args[7] = SHAPE_PROMPT_ACCEPT;
    args[11] = s_row_texts + ROW_ACCEPT_ENABLED;
    guest_call(sub_000D06C0, box, 12, args);
}

/* On the playlist row, A (Cross) skips to the next song (in a race). */
static void skip_song_on_accept(uint32_t screen)
{
    if (s_place != PLACE_RACE || !(read_buttons(screen, 1) & BUTTONS_ACCEPT)) return;
    guest_call(sub_0010E920, MEM32(AUDIO_MANAGER_PTR), 0, 0);
    InterlockedExchange(&s_song_step, 1);
    fprintf(stderr, "[MUSIC] pause menu: skip song\n");
}

/* 0xD2610: the pause menu's sound options, called through the menu's table.
 * Left / right on the song row steps the game's song (0x11A5D0 previous,
 * 0x11A600 next) and restarts its music (0x10F020). The game's music is
 * silent in a race, so the same step is passed on to custom music. */
void hook_pause_sound_000D2610(void);
void hook_pause_sound_000D2610(void)
{
    uint32_t mgr = MEM32(AUDIO_MANAGER_PTR);
    int count, before, after, forward;

    uint32_t screen = g_ecx;
    if (s_active && screen >= 0x10000u && s_row_texts && has_playlist_row(screen) &&
        overlay_row_buttons(screen)) {
        g_esp += 4;                                /* our eleventh row's buttons: 0xD2610 is not
                                                      called, so its plain ret is done here */
        return;
    }
    if (s_active && screen >= 0x10000u && s_row_texts) {
        /* our row: the game moves its value; the setting follows and is saved */
        uint32_t current = MEM32(screen + OPTIONS_CURRENT_ROW), row;
        if (current < OPTIONS_MAX_ROWS) {
            row = screen + OPTIONS_ROWS + current * OPTIONS_ROW_SIZE;
            if (MEM32(row) == ROW_TYPE_PLAYLIST) {
                uint32_t value_before = MEM32(row + 0x8);
                skip_song_on_accept(screen);
                sub_000D2610();
                if (MEM32(row) == ROW_TYPE_PLAYLIST && MEM32(row + 0x8) != value_before) {
                    int playlists[MAX_PLAYLISTS], n = jukebox_playlists(playlists, MAX_PLAYLISTS);
                    uint32_t value = MEM32(row + 0x8);
                    if (value < (uint32_t)n) {
                        s_jukebox_page = playlists[value];
                        build_playlist();
                        update_playlist_texts();
                        InterlockedExchange(&s_playlist_switched, 1);
                        fprintf(stderr, "[MUSIC] pause menu: jukebox playlist \"%s\", %d songs\n",
                                s_playlist_name, s_playlist_count);
                        write_choices();
                    }
                }
                return;
            }
            if (MEM32(row) == ROW_TYPE_SKIP_SONG) {
                uint32_t value_before = MEM32(row + 0x8);
                sub_000D2610();
                if (MEM32(row) == ROW_TYPE_SKIP_SONG && MEM32(row + 0x8) != value_before) {
                    s_skip_on_restart = MEM32(row + 0x8) != 0;
                    save_skip_on_restart();
                }
                return;
            }
        }
    }
    if (!s_active || s_place != PLACE_RACE || mgr < 0x10000u) {
        sub_000D2610();
        return;
    }
    before = (int)MEM32(mgr + MGR_SONG_INDEX);
    sub_000D2610();
    after = (int)MEM32(mgr + MGR_SONG_INDEX);
    count = (int)MEM32(mgr + MGR_SONG_COUNT);
    if (after == before || count <= 0 || count > SONG_SLOTS) return;   /* another row changed */
    if (before < 0 || before >= count || after < 0 || after >= count) return;

    /* The row steps over the songs this course allows, wrapping around:
     * whichever way round is shorter is the way it went. */
    {
        uint32_t allowed = MEM32(mgr + MGR_SONG_ALLOWED);
        int ahead = 0, behind = 0, i;
        for (i = before; i != after; i = (i + 1) % count) if (allowed & (1u << ((i + 1) % count))) ahead++;
        for (i = before; i != after; i = (i - 1 + count) % count) if (allowed & (1u << ((i - 1 + count) % count))) behind++;
        forward = ahead <= behind;
    }
    InterlockedExchange(&s_song_step, forward ? 1 : -1);
    fprintf(stderr, "[MUSIC] pause menu: %s song\n", forward ? "next" : "previous");

    /* the row shows the song it is going to, at once */
    {
        int song = (int)(forward ? s_song_after : s_song_before);
        if (song >= 0 && song < s_playlist_count) show_song_in_slot(mgr, after, song);
    }
}

/* =========================================================================
 * "Now playing": the song's name at the top of the race screen
 * ========================================================================= */

/* When a song starts in a race (the first one at the countdown, the next
 * ones as they come, a skip in the pause menu), its name shows at the top
 * of the player's view for a few seconds: "now playing" small and gold,
 * then "Title - Artist" in white under it, in the race HUD's own font (the
 * one 0xC6730 draws "1st" with: the app's +0x5C), fading in and out.
 * Drawn after the race HUD (hud_anchor.c calls custommusic_now_playing
 * after 0xC6730). The time counts only while it is drawn, so a pause holds
 * it where it was. */
#define APP_PTR               0x1E3C7Cu
#define APP_HUD_FONT          0x5Cu
#define NOW_LABEL_SCALE       0.55f
#define NOW_SONG_SCALE        0.8f
#define NOW_TOP               14.0f       /* from the top of the player's view */
#define NOW_LINE_GAP          19.0f       /* the song's line under the label's */
#define NOW_MAX_WIDTH         560.0f      /* longer names are made smaller */
#define NOW_FADE_IN_MS        300
#define NOW_HOLD_MS           4500
#define NOW_FADE_OUT_MS       700
#define NOW_LONGEST_FRAME_MS  100         /* a longer gap between draws (a pause) counts as this */
#define NOW_GOLD_R            0.953f      /* the HUD's gold ("1st") */
#define NOW_GOLD_G            0.730f
#define NOW_GOLD_B            0.106f

static int      s_now_song = -1;          /* the song shown (or last shown) */
static uint32_t s_now_shown_ms;           /* how long it has been drawn */
static DWORD    s_now_last_draw;

/* Draws guest UTF-16 `text` at x, y in a colour with alpha (0xC2700). */
static void draw_text_coloured(uint32_t font, float scale, float x, float y, uint32_t text,
                               float alpha, float red, float green, float blue)
{
    uint32_t colour[4], args[5];
    int i;

    for (i = 0; i < 4; i++) colour[i] = MEM32(TEXT_COLOUR + 4u * i);
    MEMF(TEXT_COLOUR + 0u) = alpha;
    MEMF(TEXT_COLOUR + 4u) = red;
    MEMF(TEXT_COLOUR + 8u) = green;
    MEMF(TEXT_COLOUR + 12u) = blue;
    args[0] = font; args[1] = float_bits(scale); args[2] = float_bits(x); args[3] = float_bits(y);
    args[4] = text;
    guest_call(sub_000C2700, font, 5, args);
    for (i = 0; i < 4; i++) MEM32(TEXT_COLOUR + 4u * i) = colour[i];
}

/* Text centred on x, made smaller to fit NOW_MAX_WIDTH. */
static void draw_centred(uint32_t font, float scale, float x, float y, uint32_t text,
                         float alpha, float red, float green, float blue)
{
    float width = text_width(font, scale, text);
    if (width > NOW_MAX_WIDTH) {
        scale *= NOW_MAX_WIDTH / width;
        width = text_width(font, scale, text);
    }
    draw_text_coloured(font, scale, x - width * 0.5f, y, text, alpha, red, green, blue);
}

/* The song's line, "Title - Artist", into the banner's text ('&' becomes
 * "and": the game's fonts have no '&'). */
static void put_now_playing_text(int song)
{
    char text[256], plain[256];
    size_t i, n = 0;

    text[0] = 0;
    EnterCriticalSection(&s_playlist_lock);
    if (song >= 0 && song < s_playlist_count) {
        const MusicTrack *track = s_playlist[song];
        if (track->artist[0]) snprintf(text, sizeof text, "%s - %s", track->title, track->artist);
        else snprintf(text, sizeof text, "%s", track->title);
    }
    LeaveCriticalSection(&s_playlist_lock);
    for (i = 0; text[i] && n + 4 < sizeof plain; i++) {
        if (text[i] == '&') { memcpy(plain + n, "and", 3); n += 3; }
        else plain[n++] = text[i];
    }
    plain[n] = 0;
    put_utf16(s_row_texts + ROW_NOW_SONG, plain, NOW_SONG_LETTERS);
}

/* Called after the race HUD is drawn for a player (hud_anchor.c): the
 * player's view at x, y in 640 x 480, `width` wide. Game thread. */
void custommusic_now_playing(unsigned int player, float x, float y, float width)
{
    int song = (int)s_current_song;
    uint32_t shown, app = MEM32(APP_PTR), font = app >= 0x10000u ? MEM32(app + APP_HUD_FONT) : 0;
    DWORD now, step;
    float alpha;

    if (!s_active || !s_overlay_on || !s_race_running || song < 0 || font < 0x10000u || player != 0)
        return;
    if (!row_texts_ready()) return;

    now = GetTickCount();
    if (song != s_now_song) {                      /* a new song: from the start */
        s_now_song = song;
        s_now_shown_ms = 0;
        s_now_last_draw = now;
        put_now_playing_text(song);
    }
    step = now - s_now_last_draw;
    s_now_last_draw = now;
    s_now_shown_ms += step > NOW_LONGEST_FRAME_MS ? NOW_LONGEST_FRAME_MS : step;
    shown = s_now_shown_ms;
    if (shown >= NOW_FADE_IN_MS + NOW_HOLD_MS + NOW_FADE_OUT_MS) return;

    if (shown < NOW_FADE_IN_MS) alpha = (float)shown / NOW_FADE_IN_MS;
    else if (shown < NOW_FADE_IN_MS + NOW_HOLD_MS) alpha = 1.0f;
    else alpha = 1.0f - (float)(shown - NOW_FADE_IN_MS - NOW_HOLD_MS) / NOW_FADE_OUT_MS;

    x += width * 0.5f;
    draw_centred(font, NOW_LABEL_SCALE, x, y + NOW_TOP, s_row_texts + ROW_NOW_LABEL,
                 alpha, NOW_GOLD_R, NOW_GOLD_G, NOW_GOLD_B);
    draw_centred(font, NOW_SONG_SCALE, x, y + NOW_TOP + NOW_LINE_GAP, s_row_texts + ROW_NOW_SONG,
                 alpha, 1.0f, 1.0f, 1.0f);
}

void (*custommusic_lookup(unsigned int xbox_va))(void)
{
    /* always handed out: the regen routes the direct calls here, and the hook
     * passes the call straight through when custom music is off */
    if (xbox_va == 0x00110AA0u) return hook_levels_00110AA0;
    if (xbox_va == 0x000D2610u) return hook_pause_sound_000D2610;   /* indirect only */
    if (xbox_va == 0x0011B610u) return hook_music_start_0011B610;
    if (xbox_va == 0x0011B150u) return hook_music_volume_0011B150;
    if (xbox_va == 0x0011D230u) return hook_stream_play_0011D230;
    if (xbox_va == 0x00115EE0u) return hook_audio_update_00115EE0;
    if (xbox_va == 0x000DCF20u) return hook_sound_options_000DCF20;
    if (xbox_va == 0x000C3110u) return hook_draw_label_000C3110;
    if (xbox_va == 0x000D1F60u) return hook_sound_draw_000D1F60;    /* indirect only */
    if (xbox_va == 0x000D06C0u) return hook_prompt_box_000D06C0;
    if (xbox_va == 0x0002CE53u) return hook_countdown_0002CE53;      /* indirect only */
    if (xbox_va == 0x0002CE6Au) return hook_race_0002CE6A;           /* indirect only */
    if (xbox_va == 0x0002CE81u) return hook_end_race_0002CE81;       /* indirect only */
    return 0;
}

/* =========================================================================
 * 3. The loudness thread
 * ========================================================================= */

/* The loudness of a song in LUFS, from its first 90 seconds; 0 if it can't be
 * read. About half a second of work per song, which is why it has a thread. */
static float measure_song(const MusicTrack *track)
{
    static float chunk[4096 * 2];
    static LoudnessMeter meter;    /* only this thread measures */
    MusicDecoder *song = music_decoder_open(track->path, track->format);
    int frames;
    float lufs;

    if (!song) return 0.0f;
    loudness_init(&meter, music_decoder_sample_rate(song));
    while ((frames = music_decoder_read(song, chunk, 4096)) > 0)
        if (!loudness_add(&meter, chunk, frames)) break;
    lufs = loudness_lufs(&meter);
    music_decoder_close(song);
    return lufs < -69.0f ? 0.0f : lufs;              /* silent: leave it at the default */
}

/* Measures the songs that may play, once each: a song the Jukebox Editor
 * previews first, then (with a custom playlist) the ticked songs of the
 * ticked pages in playlist order, so the first songs are ready long before the first race. The
 * ticks can change (the editor), so it looks again every half second. */
static DWORD WINAPI loudness_thread(void *unused)
{
    (void)unused;
    while (s_ntracks > 0) {
        LONG preview = s_preview;
        int next = -1, n;
        float lufs;

        if (preview >= 0 && preview < s_ntracks && !s_track_measured[preview]) next = (int)preview;
        for (n = 0; next < 0 && n < s_ntracks; n++)
            if (s_active && !s_track_measured[n] && s_track_on[n] && s_page_on[s_track_page[n]]) next = n;
        if (next < 0) {
            Sleep(500);
            continue;
        }
        lufs = measure_song(s_tracks[next]);
        s_track_lufs[next] = lufs;
        s_track_measured[next] = 1;
        if (lufs < 0.0f) {
            fprintf(stderr, "[MUSIC] loudness %.1f LUFS: %s\n", lufs, s_tracks[next]->title);
            add_to_loudness_cache(next, lufs);
        }
    }
    return 0;
}

/* The gain that brings song `track` (a track number) to the target loudness. */
static float track_gain(int track)
{
    float lufs = track >= 0 && track < s_ntracks ? s_track_lufs[track] : 0.0f;
    float db;
    if (lufs >= 0.0f) lufs = UNMEASURED_LUFS;        /* not measured (yet) */
    db = s_loudness - lufs;
    if (db > MAX_BOOST_DB) db = MAX_BOOST_DB;
    return powf(10.0f, db / 20.0f);
}

/* =========================================================================
 * 4. The player thread
 * ========================================================================= */

typedef struct {
    /* the song */
    MusicDecoder *song;            /* the song playing (any format), or NULL */
    int song_rate;
    int *order;                    /* the playlist's songs (indices in s_playlist) in the order they play */
    int order_count;
    int order_shuffled;            /* the order is a random one */
    uint32_t random;               /* for shuffling */
    int current_song;              /* position in `order` of the song playing */
    int next_song;                 /* position in `order` of the song after this one */
    float song_gain;               /* brings this song to the target loudness */
    MusicAir air;                  /* the in-the-air filter */
    float air_amount;              /* how far into the air the rider is, 0..1 */
    int failed_in_a_row;           /* songs that could not be opened, one after another */
    LONG playlist_generation;      /* the playlist next_song counts in */
    int previewing;                /* the Jukebox Editor's preview playing (a track number), -1 none */

    /* the voice */
    int voice_open;
    int voice_rate;

    /* volume and processing */
    MusicLimiter limiter;
    float gain;                    /* the gain applied now (ramps toward the target) */
    int draining;                  /* the song ended: the limiter's last few ms are going out */

    /* the place this song belongs to */
    LONG generation;
    int switching;                 /* fading out to start a song for a new place */

    /* what was last logged about the game's volume */
    int paused;                    /* the game's pause menu is up */
    int play_in_pause;             /* a song was picked in the pause menu: it plays */
    int jukebox_fade;              /* fading out for, or back from, a jukebox song */
    uint32_t logged_state;
    float logged_factor, logged_slider;
} Player;

static void close_song(Player *p)
{
    music_decoder_close(p->song);
    p->song = NULL;
    p->draining = 0;
}

/* Opens song `track` (a track number) and sets up its gain and filters.
 * 1 if it is open. */
static int open_song(Player *p, int track)
{
    const MusicTrack *song = s_tracks[track];

    close_song(p);
    p->song = music_decoder_open(song->path, song->format);
    if (!p->song) {                                   /* the reason is in the log */
        fprintf(stderr, "[MUSIC] %s -- can't be played\n", song->title);
        return 0;
    }
    p->song_rate = music_decoder_sample_rate(p->song);
    p->song_gain = track_gain(track);
    music_air_init(&p->air, p->song_rate, s_air_strength);
    limiter_init(&p->limiter, p->song_rate, 2, LIMITER_CEILING, LIMITER_LOOKAHEAD_MS, LIMITER_RELEASE_MS);
    fprintf(stderr, "[MUSIC] %s: %s%s%s (.%s, %d Hz, %+.1f dB to %.0f LUFS)\n",
            p->previewing >= 0 ? "preview" : "now playing", song->title,
            song->artist[0] ? " - " : "", song->artist,
            musicpacks_format_name(song->format), p->song_rate,
            20.0f * log10f(p->song_gain), s_loudness);
    return 1;
}

/* A random number below n (xorshift; n > 0). */
static int random_below(Player *p, int n)
{
    p->random ^= p->random << 13;
    p->random ^= p->random >> 17;
    p->random ^= p->random << 5;
    return (int)(p->random % (uint32_t)n);
}

/* The order the playlist plays in: as listed, or shuffled ("shuffle"). A new
 * shuffle doesn't start with the song that just played. */
static void make_order(Player *p, int last_played)
{
    int i;
    free(p->order);
    p->order = (int *)malloc(sizeof *p->order * (size_t)(s_playlist_count > 0 ? s_playlist_count : 1));
    p->order_count = p->order ? s_playlist_count : 0;
    for (i = 0; i < p->order_count; i++) p->order[i] = i;
    p->order_shuffled = s_shuffle;
    if (!s_shuffle) return;
    for (i = p->order_count - 1; i > 0; i--) {
        int j = random_below(p, i + 1), t = p->order[i];
        p->order[i] = p->order[j];
        p->order[j] = t;
    }
    if (p->order_count > 1 && p->order[0] == last_played) {
        p->order[0] = p->order[1];
        p->order[1] = last_played;
    }
}

/* Opens the next playable song of the playlist. 1 if one is open. */
static int open_next_song_locked(Player *p)
{
    int tries, n;
    if (p->playlist_generation != s_playlist_generation || p->order_shuffled != s_shuffle) {
        /* a new playlist (the editor, the pause menu), or the order changed */
        p->playlist_generation = s_playlist_generation;
        make_order(p, -1);
        p->next_song = 0;
        p->current_song = -1;
    }
    n = p->order_count;
    for (tries = 0; tries < n; tries++) {
        int position = p->next_song;
        if (position == 0 && p->current_song >= 0 && p->order_shuffled)   /* round again: a new shuffle */
            make_order(p, p->order[p->current_song]);
        p->next_song = (position + 1) % n;
        if (!open_song(p, s_playlist_track[p->order[position]])) continue;
        p->current_song = position;
        InterlockedExchange(&s_current_song, p->order[position]);
        InterlockedExchange(&s_song_after, p->order[(position + 1) % n]);
        InterlockedExchange(&s_song_before, p->order[(position - 1 + n) % n]);
        return 1;
    }
    fprintf(stderr, "[MUSIC] no song of \"%s\" can be played\n", s_playlist_name);
    return 0;
}

static int open_next_song(Player *p)
{
    int opened;
    EnterCriticalSection(&s_playlist_lock);
    opened = s_playlist_count > 0 && open_next_song_locked(p);
    LeaveCriticalSection(&s_playlist_lock);
    return opened;
}

/* How far into the air the rider is, 0..1, from the music player's own
 * scale (+0x10): 127 on the ground, gliding to about 16 in the air and back
 * on landing. Custom music thins out with it (music_air.h). */
#define AIR_SCALE_GROUND 127
#define AIR_SCALE_FULL   16
static float game_air_amount(void)
{
    uint32_t mgr = MEM32(AUDIO_MANAGER_PTR), player;
    int scale;
    if (mgr < 0x10000u) return 0.0f;
    player = MEM32(mgr + MGR_MUSIC_PLAYER);
    if (player < 0x10000u) return 0.0f;
    scale = (int)(int8_t)MEM8(player + 0x10);
    if (scale >= AIR_SCALE_GROUND) return 0.0f;
    if (scale <= AIR_SCALE_FULL) return 1.0f;
    return (float)(AIR_SCALE_GROUND - scale) / (float)(AIR_SCALE_GROUND - AIR_SCALE_FULL);
}

/* The volume the game wants for its music now, applied to custom music. */
static float game_music_volume(Player *p, Place place)
{
    uint32_t mgr = MEM32(AUDIO_MANAGER_PTR);
    uint32_t state;
    float factor, slider;

    if (place == PLACE_NONE || mgr < 0x10000u) return 0.0f;
    state = MEM32(mgr + MGR_MIX_STATE);
    factor = clamp_volume(MEMF(mgr + MGR_STATE_FACTOR));
    slider = clamp_volume(MEMF(mgr + MGR_MUSIC_SLIDER));

    /* every change goes to the log: it tells which mix state is which */
    if (state != p->logged_state || fabsf(factor - p->logged_factor) > 0.001f ||
        fabsf(slider - p->logged_slider) > 0.001f) {
        fprintf(stderr, "[MUSIC] mix state %u: music factor %.3f, slider %.3f -> custom music at %.3f\n",
                state, factor, slider, factor * slider * s_music_level[place]);
        p->logged_state = state;
        p->logged_factor = factor;
        p->logged_slider = slider;
    }
    return factor * slider * s_music_level[place];
}

/* Moves the gain toward `target` over one chunk: at most `seconds` from 0 to 1. */
static void apply_gain_ramp(Player *p, float *stereo, int frames, float target, float seconds)
{
    float max_step = (float)frames / (float)p->song_rate / seconds;
    float start = p->gain, end, step;
    int i;

    end = target;
    if (end > start + max_step) end = start + max_step;
    if (end < start - max_step) end = start - max_step;
    step = (end - start) / (float)frames;
    for (i = 0; i < frames; i++) {
        float g = start + step * (float)(i + 1);
        stereo[2 * i] *= g;
        stereo[2 * i + 1] *= g;
    }
    p->gain = end;
}

/* Decodes one chunk of the song into `stereo` (loudness, limiter). Returns
 * the frames made; 0 when the song (and the limiter's tail) has ended. */
static int decode_chunk(Player *p, float *stereo)
{
    int frames, i;

    if (p->draining) {
        /* the song is over: push the limiter's held frames out with silence */
        frames = limiter_latency(&p->limiter);
        if (frames <= 0) return 0;
        memset(stereo, 0, sizeof(float) * 2 * (size_t)frames);
        limiter_process(&p->limiter, stereo, frames);
        p->draining = 0;
        close_song(p);
        return frames;
    }

    frames = music_decoder_read(p->song, stereo, CHUNK_FRAMES);
    if (frames <= 0) {
        if (frames < 0) fprintf(stderr, "[MUSIC] read error -- next song\n");
        p->draining = 1;
        return decode_chunk(p, stereo);
    }
    for (i = 0; i < 2 * frames; i++) stereo[i] *= p->song_gain;
    music_air_process(&p->air, stereo, frames, p->air_amount);
    limiter_process(&p->limiter, stereo, frames);
    return frames;
}

/* The voice at the song's rate. XAudio2 changes it only with nothing queued,
 * so between songs of different rates this waits for the last one to finish
 * (returns 0 until then). */
static int voice_ready_for_song(Player *p)
{
    if (!p->voice_open) {
        p->voice_open = xa2_music_open(p->song_rate);   /* 0 until XAudio2 is up */
        p->voice_rate = p->song_rate;
        return p->voice_open;
    }
    if (p->voice_rate == p->song_rate) return 1;
    if (xa2_music_queued() > 0) return 0;
    if (!xa2_music_set_rate(p->song_rate)) {
        fprintf(stderr, "[MUSIC] the voice can't change to %d Hz\n", p->song_rate);
        return 0;
    }
    p->voice_rate = p->song_rate;
    return 1;
}

/* Hands a chunk to the voice, waiting while all its buffers are queued. If
 * the voice stops taking chunks for a second, it has been closed (the game is
 * shutting down): 0, and the voice is opened again if XAudio2 comes back. */
static int submit_chunk(Player *p, const float *stereo, int frames)
{
    int waited_ms = 0;
    while (!xa2_music_submit(stereo, frames)) {
        if (waited_ms >= 1000) {
            p->voice_open = 0;
            return 0;
        }
        Sleep(2);
        waited_ms += 2;
    }
    return 1;
}

static DWORD WINAPI player_thread(void *unused)
{
    static float chunk[(CHUNK_FRAMES + LIMITER_MAX_LOOKAHEAD) * 2];
    Player player;
    Player *p = &player;
    (void)unused;

    memset(p, 0, sizeof *p);
    p->logged_state = 0xFFFFFFFFu;
    p->current_song = -1;
    p->previewing = -1;
    p->random = (uint32_t)GetTickCount() | 1u;

    for (;;) {
        Place place = s_place;
        LONG generation = s_place_generation;
        float target;

        /* menus <-> race, or the finish: fade out (then the next song, once
         * the next race counts down) */
        if ((generation != p->generation || !s_race_running) && p->song && !p->switching &&
            p->previewing < 0)
            p->switching = 1;

        /* the Jukebox Editor's preview stopped or changed: fade it out */
        if (p->previewing >= 0 && s_preview != p->previewing && p->song && !p->switching)
            p->switching = 1;

        /* a restart: "skip song on restart" moves on to the next song;
         * without it, a song still playing carries on, and one stopped at
         * the finish starts again from its beginning */
        if (InterlockedExchange(&s_restarted, 0)) {
            if (s_skip_on_restart) {
                if (p->song) p->switching = 1;        /* fade out; the next one follows */
            } else if (!p->song && p->current_song >= 0) {
                p->next_song = p->current_song;
            }
        }

        /* the pause menu's "jukebox playlist": fade out, then the new playlist's first song */
        if (InterlockedExchange(&s_playlist_switched, 0) && p->song && place == PLACE_RACE) {
            p->switching = 1;
            p->play_in_pause = 1;                 /* it plays, paused or not */
        }

        /* the pause menu's song row: fade out, then the next or previous song */
        {
            LONG step = InterlockedExchange(&s_song_step, 0);
            if (step && p->song && place == PLACE_RACE) {
                if (step < 0)
                    p->next_song = (p->current_song - 1 + p->order_count) % p->order_count;
                p->switching = 1;
                p->play_in_pause = 1;             /* the new song plays, paused or not */
            }
        }
        if (p->switching && p->gain <= 0.0f) {
            close_song(p);
            xa2_music_flush();
            p->switching = 0;
        }
        if (!p->song && !p->switching && p->previewing >= 0) {
            /* the preview has ended (played to its end, or faded out) */
            InterlockedCompareExchange(&s_preview, -1, p->previewing);
            p->previewing = -1;
        }
        if (!p->song && !p->switching && s_preview >= 0 && !s_race_running) {
            /* the Jukebox Editor's preview (custommusic_preview), in the menus */
            p->previewing = (int)s_preview;
            if (!open_song(p, p->previewing)) {
                InterlockedCompareExchange(&s_preview, -1, p->previewing);
                p->previewing = -1;
                Sleep(5);
                continue;
            }
            p->gain = 0.0f;
        }
        if (!p->song && !p->switching) {
            p->generation = generation;
            /* songs play in races only, from the countdown on: the menus and
             * the course preview keep the game's own sound */
            if (!s_active || s_playlist_count == 0 || place != PLACE_RACE || !s_race_running) {
                Sleep(5);
                continue;
            }
            if (!open_next_song(p)) {
                if (++p->failed_in_a_row >= 2) {
                    fprintf(stderr, "[MUSIC] giving up: nothing in the playlist plays\n");
                    s_active = 0;
                    s_player_running = 0;
                    return 0;
                }
                Sleep(1000);
                continue;
            }
            p->failed_in_a_row = 0;
            p->gain = 0.0f;                       /* each song fades in from silence */
        }

        /* the pause menu: the game stops its music, custom music pauses where
         * it is -- until a song is picked on the song row */
        {
            uint32_t mgr = MEM32(AUDIO_MANAGER_PTR);
            int paused = place == PLACE_RACE && mgr >= 0x10000u && MEM8(mgr + MGR_MUSIC_STOPPED) != 0;
            if (paused != p->paused) {
                fprintf(stderr, "[MUSIC] %s at %lu ms\n", paused ? "paused" : "playing again",
                        (unsigned long)GetTickCount());
                p->paused = paused;
                p->play_in_pause = 0;
            }
        }

        p->air_amount = place == PLACE_RACE && s_race_running ? game_air_amount() : 0.0f;
        if (p->previewing >= 0)                   /* the preview: at the menus' music volume */
            target = p->switching ? 0.0f : game_music_volume(p, PLACE_MENUS);
        else
            target = p->switching ? 0.0f : game_music_volume(p, place);
        if (p->paused && !p->play_in_pause) target = 0.0f;
        if (s_jukebox_playing) target = 0.0f;      /* the game's other music is on */
        /* a slow fade while going to or coming back from a jukebox song */
        if (s_jukebox_playing) p->jukebox_fade = 1;
        else if (p->gain >= target - 0.001f) p->jukebox_fade = 0;

        /* keep a few chunks queued; nothing to do while silent at 0 (paused) */
        while (p->song && voice_ready_for_song(p) && xa2_music_queued() < QUEUED_CHUNKS) {
            int frames;
            if (target <= 0.0f && p->gain <= 0.0f && !p->switching) break;
            frames = decode_chunk(p, chunk);
            if (frames <= 0) break;                 /* the song ended: the next one above */
            apply_gain_ramp(p, chunk, frames, target,
                            p->switching ? FADE_SWITCH_SECONDS :
                            p->jukebox_fade ? FADE_JUKEBOX_SECONDS : FADE_FOLLOW_SECONDS);
            /* a chunk is never more than one voice buffer (CHUNK_FRAMES + the limiter's tail) */
            if (!submit_chunk(p, chunk, frames)) break;
            if (!p->song) break;                    /* that was the song's last chunk */
        }
        /* the song ended during a fade-out: nothing left to fade */
        if (p->switching && !p->song) p->gain = 0.0f;

        Sleep(5);
    }
}

/* =========================================================================
 * 5. The Jukebox Editor's ticks and preview (custommusic.h; game thread)
 * ========================================================================= */

int custommusic_page_count(void) { return s_npages; }

const MusicPack *custommusic_page(int page)
{
    return page >= 0 && page < s_npages ? s_page[page] : NULL;
}

static int song_number(int page, int song)
{
    if (page < 0 || page >= s_npages || song < 0 || song >= s_page[page]->ntracks) return -1;
    return s_page_first[page] + song;
}

int custommusic_page_ticked(int page)
{
    return page >= 0 && page < s_npages && s_page_on[page];
}

void custommusic_tick_page(int page, int on)
{
    if (page >= 0 && page < s_npages) s_page_on[page] = (unsigned char)(on != 0);
}

int custommusic_song_ticked(int page, int song)
{
    int n = song_number(page, song);
    return n >= 0 && s_track_on[n];
}

void custommusic_tick_song(int page, int song, int on)
{
    int n = song_number(page, song);
    if (n >= 0) s_track_on[n] = (unsigned char)(on != 0);
}

int custommusic_shuffle(void) { return s_shuffle; }
void custommusic_set_shuffle(int on) { s_shuffle = on != 0; }

int custommusic_skip_on_restart(void) { return s_skip_on_restart; }
void custommusic_set_skip_on_restart(int on) { s_skip_on_restart = on != 0; }

void custommusic_save_choices(void)
{
    apply_playlist();
    write_choices();
}

/* The game's music steps aside while a preview plays: held at 0 as in a
 * race (MUSICLEVEL and the music player's volume), given back after. */
void custommusic_preview(int page, int song)
{
    int n = song_number(page, song);

    if (n >= 0) {
        start_threads();
        if (!s_preview_silenced) {
            s_music_level[PLACE_MENUS] = clamp_volume(MEMF(LEVEL_MUSIC));
            s_held_music_level = MEMF(LEVEL_MUSIC);
            MEMF(LEVEL_MUSIC) = 0.0f;
            s_preview_silenced = 1;
            push_music_volume();
        }
    } else if (s_preview_silenced) {
        s_preview_silenced = 0;
        restore_game_music();
    }
    InterlockedExchange(&s_preview, n);
}

int custommusic_preview_playing(int page, int song)
{
    LONG now = s_preview;
    if (page < 0) return now >= 0;
    return now >= 0 && now == song_number(page, song);
}
