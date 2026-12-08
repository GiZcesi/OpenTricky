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

void sub_00110AA0(void);   /* audio.inf level reader (thiscall, 3 arguments, ret 0xC) */
void sub_000D2610(void);   /* the pause menu's sound options: the song row and the volumes */
void sub_0011B610(void);   /* starts a music stream (thiscall, 3 arguments, ret 0xC) */
void sub_0011B150(void);   /* hands the music player its volume (thiscall, no arguments) */
void sub_0011D230(void);   /* plays an item on a stream channel (thiscall, 4 arguments, ret 0x10) */
void sub_0011D290(void);   /* a stream channel's status (thiscall, 1 argument, ret 4) */
void sub_00115EE0(void);   /* the audio manager's update, once a frame (thiscall, 2 arguments, ret 8) */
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
#define DEFAULT_LOUDNESS_LUFS -27.0f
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

static int            s_active;            /* a custom playlist is chosen and has songs */
static MusicLibrary   s_library;
static const MusicTrack **s_playlist;      /* the songs of the chosen playlist, in order */
static int            s_playlist_count;
static char           s_playlist_name[256];
static float          s_loudness = DEFAULT_LOUDNESS_LUFS;   /* the target, LUFS */
static float          s_air_strength = 1.0f;  /* the air effect: 0 off, 1 as designed, up to 2 */
static int            s_skip_on_restart;      /* "skip song on track restart" (off: the song carries on) */
static volatile float *s_song_lufs;        /* per playlist song: its loudness, 0 until measured */

static volatile Place s_place = PLACE_NONE;
static volatile LONG  s_place_generation;  /* +1 at every menus / race start */
static volatile LONG  s_song_step;         /* set by the pause menu: +1 next song, -1 previous */
static volatile LONG  s_current_song = -1; /* the playlist song playing now (set by the player) */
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

/* The chosen playlist: XBOX_MUSIC_PLAYLIST, else custom_music_choices.json
 * beside the saves, else "" (the game's own music). */
static void read_choice(char *out, size_t size)
{
    const char *env = getenv("XBOX_MUSIC_PLAYLIST");
    WCHAR path[MAX_PATH];
    char *path_utf8 = NULL;
    FILE *f = NULL;

    out[0] = 0;
    if (env && *env) {
        snprintf(out, size, "%s", env);
        fprintf(stderr, "[MUSIC] playlist \"%s\" (XBOX_MUSIC_PLAYLIST)\n", out);
        return;
    }
    if (xbox_translate_path("U:\\custom_music_choices.json", path, MAX_PATH))
        path_utf8 = wide_to_utf8(path);
    if (path_utf8) f = musicpacks_fopen(path_utf8);
    if (!f)
        fprintf(stderr, "[MUSIC] no choice file at %s -- the game's own music\n",
                path_utf8 ? path_utf8 : "(the save folder isn't known yet)");
    if (f) {
        char text[4096];
        size_t len = fread(text, 1, sizeof text - 1, f);
        char *playlist;
        fclose(f);
        text[len] = 0;
        playlist = musicpacks_json_string(text, "playlist");
        if (json_number(text, "loudness", &s_loudness))
            fprintf(stderr, "[MUSIC] loudness %.1f LUFS (custom_music_choices.json)\n", s_loudness);
        if (json_bool(text, "skip_song_on_restart", &s_skip_on_restart))
            fprintf(stderr, "[MUSIC] skip song on track restart: %s (custom_music_choices.json)\n",
                    s_skip_on_restart ? "on" : "off");
        if (json_number(text, "air_effect", &s_air_strength))
            fprintf(stderr, "[MUSIC] air effect %.2f (custom_music_choices.json)\n", s_air_strength);
        if (playlist) {
            snprintf(out, size, "%s", playlist);
            free(playlist);
        } else {
            fprintf(stderr, "[MUSIC] custom_music_choices.json has no \"playlist\" -- the game's own music\n");
        }
    }
    if (out[0]) fprintf(stderr, "[MUSIC] playlist \"%s\" (custom_music_choices.json)\n", out);
    free(path_utf8);
}

/* The playlist's songs: one pack's, or every pack's for "Mixed". */
static void build_playlist(const char *choice)
{
    int total = 0, i, j;
    int mixed = (_stricmp(choice, "Mixed") == 0);

    for (i = 0; i < s_library.npacks; i++) {
        if (mixed || _stricmp(s_library.packs[i].folder, choice) == 0)
            total += s_library.packs[i].ntracks;
    }
    if (total == 0) return;
    s_playlist = (const MusicTrack **)malloc(sizeof(MusicTrack *) * (size_t)total);
    if (!s_playlist) return;

    for (i = 0; i < s_library.npacks; i++) {
        const MusicPack *pack = &s_library.packs[i];
        if (!mixed && _stricmp(pack->folder, choice) != 0) continue;
        for (j = 0; j < pack->ntracks; j++) s_playlist[s_playlist_count++] = &pack->tracks[j];
        if (!mixed) snprintf(s_playlist_name, sizeof s_playlist_name, "%s", pack->name);
    }
    if (mixed) snprintf(s_playlist_name, sizeof s_playlist_name, "Mixed");
}

static DWORD WINAPI loudness_thread(void *unused);
static DWORD WINAPI player_thread(void *unused);

void custommusic_init(void)
{
    char choice[256];
    char *folder = music_folder();
    const char *loudness_env;
    HANDLE thread;

    if (!folder) return;
    musicpacks_scan(&s_library, folder);
    if (s_library.npacks == 0) {                /* no pack: nothing to do */
        fprintf(stderr, "[MUSIC] no music packs in %s -- the game's own music\n", folder);
        free(folder);
        return;
    }
    free(folder);

    read_choice(choice, sizeof choice);
    if (!choice[0] || _stricmp(choice, "SSX Tricky") == 0) {
        printf("Custom music: %d packs installed; playing the game's own music\n", s_library.npacks);
        return;
    }
    build_playlist(choice);
    if (s_playlist_count == 0) {
        fprintf(stderr, "[MUSIC] no installed pack is called \"%s\" -- the game's own music\n", choice);
        return;
    }

    loudness_env = getenv("XBOX_MUSIC_LOUDNESS");
    if (loudness_env && *loudness_env) s_loudness = (float)atof(loudness_env);
    if (s_loudness > -6.0f) s_loudness = -6.0f;
    if (s_loudness < -40.0f) s_loudness = -40.0f;
    printf("Custom music: \"%s\", %d songs (played at %.1f LUFS)\n", s_playlist_name, s_playlist_count, s_loudness);

    s_song_lufs = (volatile float *)calloc((size_t)s_playlist_count, sizeof(float));
    if (s_song_lufs) {
        thread = CreateThread(NULL, 0, loudness_thread, NULL, 0, NULL);
        if (thread) {
            SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
            CloseHandle(thread);
        }
    }

    s_active = 1;
    thread = CreateThread(NULL, 0, player_thread, NULL, 0, NULL);
    if (!thread) {
        fprintf(stderr, "[MUSIC] the player thread could not start -- the game's own music\n");
        s_active = 0;
        return;
    }
    SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
    CloseHandle(thread);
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

    if (slot < 0 || slot >= SONG_SLOTS || song < 0 || song >= s_playlist_count) return;
    if (!(s_saved_slots & (1u << slot))) {
        for (i = 0; i < SONG_NAME_SIZE; i++) s_saved_names[slot][i] = (char)MEM8(address + i);
        s_saved_slots |= 1u << slot;
    }
    row_name(song, name);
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

    if (s_active && s_race_running && mgr >= 0x10000u) {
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

/* 0xD2610: the pause menu's sound options, called through the menu's table.
 * Left / right on the song row steps the game's song (0x11A5D0 previous,
 * 0x11A600 next) and restarts its music (0x10F020). The game's music is
 * silent in a race, so the same step is passed on to custom music. */
void hook_pause_sound_000D2610(void);
void hook_pause_sound_000D2610(void)
{
    uint32_t mgr = MEM32(AUDIO_MANAGER_PTR);
    int count, before, after, forward;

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
    if (s_current_song >= 0) {
        int song = (int)s_current_song + (forward ? 1 : -1);
        song = (song + s_playlist_count) % s_playlist_count;
        show_song_in_slot(mgr, after, song);
    }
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

/* Measures every song of the playlist once, in playlist order, so the first
 * songs are ready long before the first race. */
static DWORD WINAPI loudness_thread(void *unused)
{
    int i;
    (void)unused;
    for (i = 0; i < s_playlist_count; i++) {
        const MusicTrack *track = s_playlist[i];
        float lufs = measure_song(track);
        s_song_lufs[i] = lufs;
        if (lufs < 0.0f)
            fprintf(stderr, "[MUSIC] loudness %.1f LUFS: %s\n", lufs, track->title);
    }
    return 0;
}

/* The gain that brings playlist song `index` to the target loudness. */
static float song_gain(int index)
{
    float lufs = s_song_lufs ? s_song_lufs[index] : 0.0f;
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
    int current_song;              /* index in s_playlist of the song playing */
    int next_song;                 /* index in s_playlist of the song after this one */
    float song_gain;               /* brings this song to the target loudness */
    MusicAir air;                  /* the in-the-air filter */
    float air_amount;              /* how far into the air the rider is, 0..1 */
    int failed_in_a_row;           /* songs that could not be opened, one after another */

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

/* Opens the next playable song of the playlist. 1 if one is open. */
static int open_next_song(Player *p)
{
    int tries;
    close_song(p);
    for (tries = 0; tries < s_playlist_count; tries++) {
        int index = p->next_song;
        const MusicTrack *track = s_playlist[index];
        p->next_song = (p->next_song + 1) % s_playlist_count;

        p->song = music_decoder_open(track->path, track->format);
        if (!p->song) {                               /* the reason is in the log */
            fprintf(stderr, "[MUSIC] %s -- skipped\n", track->title);
            continue;
        }
        p->song_rate = music_decoder_sample_rate(p->song);
        p->song_gain = song_gain(index);
        p->current_song = index;
        InterlockedExchange(&s_current_song, index);
        music_air_init(&p->air, p->song_rate, s_air_strength);
        limiter_init(&p->limiter, p->song_rate, 2, LIMITER_CEILING, LIMITER_LOOKAHEAD_MS, LIMITER_RELEASE_MS);
        fprintf(stderr, "[MUSIC] now playing: %s%s%s (.%s, %d Hz, %+.1f dB to %.0f LUFS)\n", track->title,
                track->artist[0] ? " - " : "", track->artist,
                musicpacks_format_name(track->format), p->song_rate,
                20.0f * log10f(p->song_gain), s_loudness);
        return 1;
    }
    fprintf(stderr, "[MUSIC] no song of \"%s\" can be played\n", s_playlist_name);
    return 0;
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

    for (;;) {
        Place place = s_place;
        LONG generation = s_place_generation;
        float target;

        /* menus <-> race, or the finish: fade out (then the next song, once
         * the next race counts down) */
        if ((generation != p->generation || !s_race_running) && p->song && !p->switching)
            p->switching = 1;

        /* a restart: "skip song on track restart" moves on to the next song;
         * without it, a song still playing carries on, and one stopped at
         * the finish starts again from its beginning */
        if (InterlockedExchange(&s_restarted, 0)) {
            if (s_skip_on_restart) {
                if (p->song) p->switching = 1;        /* fade out; the next one follows */
            } else if (!p->song && p->current_song >= 0) {
                p->next_song = p->current_song;
            }
        }

        /* the pause menu's song row: fade out, then the next or previous song */
        {
            LONG step = InterlockedExchange(&s_song_step, 0);
            if (step && p->song && place == PLACE_RACE) {
                if (step < 0)
                    p->next_song = (p->current_song - 1 + s_playlist_count) % s_playlist_count;
                p->switching = 1;
                p->play_in_pause = 1;             /* the new song plays, paused or not */
            }
        }
        if (p->switching && p->gain <= 0.0f) {
            close_song(p);
            xa2_music_flush();
            p->switching = 0;
        }
        if (!p->song && !p->switching) {
            p->generation = generation;
            /* songs play in races only, from the countdown on: the menus and
             * the course preview keep the game's own sound */
            if (place != PLACE_RACE || !s_race_running) {
                Sleep(5);
                continue;
            }
            if (!open_next_song(p)) {
                if (++p->failed_in_a_row >= 2) {
                    fprintf(stderr, "[MUSIC] giving up: nothing in the playlist plays\n");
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
