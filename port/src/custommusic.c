/* custommusic -- custom music in place of the game's. See custommusic.h for
 * how it fits into the game; this file has three parts:
 *
 *   1. start-up: find the packs, read the choice, build the playlist
 *   2. the hook on the game's audio.inf reader: silence the game's music and
 *      note whether the menus or a race are starting
 *   3. the player thread: decode, limit, follow the game's music volume and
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
#include "bink_audio.h"
#include "music_limiter.h"

void sub_00110AA0(void);   /* audio.inf level reader (thiscall, 3 arguments, ret 0xC) */
BOOL xbox_translate_path(const char *xbox_path, WCHAR *host_path_buf, DWORD buf_size);   /* kernel_path.c */

/* =========================================================================
 * The game's audio data (addresses in the Xbox executable)
 * ========================================================================= */

/* The levels read from audio.inf, as floats (100 in the file = 1.0). */
#define LEVEL_MUSIC          0x1C1C5Cu
#define LEVEL_JUKEBOX        0x1C1C68u

/* The audio manager and its music fields. */
#define AUDIO_MANAGER_PTR    0x1F82F4u
#define MGR_MIX_STATE        0x3AACu   /* which mix: menus, race, pause... (0..5) */
#define MGR_STATE_FACTOR     0x3AC8u   /* the mix's music factor */
#define MGR_MUSIC_SLIDER     0x3B20u   /* the options' music volume */

/* =========================================================================
 * Settings
 * ========================================================================= */

#define DEFAULT_HEADROOM_DB  -3.0f
#define LIMITER_CEILING      0.944f    /* -0.5 dBFS */
#define LIMITER_LOOKAHEAD_MS 5.0f
#define LIMITER_RELEASE_MS   150.0f

#define CHUNK_FRAMES         1024      /* decoded per step: ~23 ms at 44.1 kHz */
#define QUEUED_CHUNKS        4         /* kept queued on the voice: ~93 ms */
#define FADE_SWITCH_SECONDS  0.25f     /* menus <-> race: the song fades out this fast */
#define FADE_FOLLOW_SECONDS  0.03f     /* following the game's volume changes */

/* =========================================================================
 * State shared with the game thread
 * ========================================================================= */

typedef enum { PLACE_NONE, PLACE_MENUS, PLACE_RACE } Place;

static int            s_active;            /* a custom playlist is chosen and has songs */
static MusicLibrary   s_library;
static const MusicTrack **s_playlist;      /* the songs of the chosen playlist, in order */
static int            s_playlist_count;
static char           s_playlist_name[256];
static float          s_headroom = 1.0f;   /* linear */

static volatile Place s_place = PLACE_NONE;
static volatile LONG  s_place_generation;  /* +1 at every menus / race start */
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
    if (f) {
        char text[4096];
        size_t len = fread(text, 1, sizeof text - 1, f);
        char *playlist;
        fclose(f);
        text[len] = 0;
        playlist = musicpacks_json_string(text, "playlist");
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

static DWORD WINAPI player_thread(void *unused);

void custommusic_init(void)
{
    char choice[256];
    char *folder = music_folder();
    const char *headroom_env;
    HANDLE thread;

    if (!folder) return;
    musicpacks_scan(&s_library, folder);
    free(folder);
    if (s_library.npacks == 0) return;          /* no pack: nothing to do */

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

    headroom_env = getenv("XBOX_MUSIC_HEADROOM");
    {
        float db = headroom_env && *headroom_env ? (float)atof(headroom_env) : DEFAULT_HEADROOM_DB;
        if (db > 0.0f) db = 0.0f;
        if (db < -24.0f) db = -24.0f;
        s_headroom = powf(10.0f, db / 20.0f);
        printf("Custom music: \"%s\", %d songs (headroom %.1f dB)\n", s_playlist_name, s_playlist_count, db);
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

    /* keep the game's music level for custom music, then silence the game's */
    s_music_level[place] = clamp_volume(MEMF(LEVEL_MUSIC));
    MEMF(LEVEL_MUSIC) = 0.0f;
    MEMF(LEVEL_JUKEBOX) = 0.0f;

    if (place == PLACE_RACE) snprintf(s_venue, sizeof s_venue, "%s", sub_section);
    s_place = place;
    InterlockedIncrement(&s_place_generation);
    if (place == PLACE_RACE)
        fprintf(stderr, "[MUSIC] race at %s: the game's music silenced (its level %.2f kept for custom music)\n",
                s_venue, s_music_level[place]);
    else
        fprintf(stderr, "[MUSIC] menus: the game's music silenced (its level %.2f kept for custom music)\n",
                s_music_level[place]);
}

void (*custommusic_lookup(unsigned int xbox_va))(void)
{
    /* always handed out: the regen routes the direct calls here, and the hook
     * passes the call straight through when custom music is off */
    if (xbox_va == 0x00110AA0u) return hook_levels_00110AA0;
    return 0;
}

/* =========================================================================
 * 3. The player thread
 * ========================================================================= */

typedef struct {
    /* the song */
    FILE *file;
    BinkIO io;
    BinkAudio *bink;
    int song_rate, song_channels;
    int next_song;                 /* index in s_playlist of the song after this one */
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
    uint32_t logged_state;
    float logged_factor, logged_slider;
} Player;

static void close_song(Player *p)
{
    if (p->bink) bink_audio_close(p->bink);
    if (p->file) fclose(p->file);
    p->bink = NULL;
    p->file = NULL;
    p->draining = 0;
}

/* Opens the next playable song of the playlist. 1 if one is open. */
static int open_next_song(Player *p)
{
    int tries;
    close_song(p);
    for (tries = 0; tries < s_playlist_count; tries++) {
        const MusicTrack *track = s_playlist[p->next_song];
        int r;
        p->next_song = (p->next_song + 1) % s_playlist_count;

        if (track->format != MUSIC_BIK) {
            fprintf(stderr, "[MUSIC] %s: .%s songs can't be played yet -- skipped\n",
                    track->title, musicpacks_format_name(track->format));
            continue;
        }
        p->file = musicpacks_fopen(track->path);
        if (!p->file) {
            fprintf(stderr, "[MUSIC] %s: the file can't be opened -- skipped\n", track->title);
            continue;
        }
        bink_io_from_stdio(&p->io, p->file);
        r = bink_audio_open(&p->bink, &p->io, 0);
        if (r != BINK_OK) {
            fprintf(stderr, "[MUSIC] %s: not playable (Bink error %d) -- skipped\n", track->title, r);
            fclose(p->file);
            p->file = NULL;
            continue;
        }
        p->song_rate = bink_audio_sample_rate(p->bink);
        p->song_channels = bink_audio_channels(p->bink);
        limiter_init(&p->limiter, p->song_rate, 2, LIMITER_CEILING, LIMITER_LOOKAHEAD_MS, LIMITER_RELEASE_MS);
        fprintf(stderr, "[MUSIC] now playing: %s%s%s (%d Hz)\n", track->title,
                track->artist[0] ? " - " : "", track->artist, p->song_rate);
        return 1;
    }
    fprintf(stderr, "[MUSIC] no song of \"%s\" can be played\n", s_playlist_name);
    return 0;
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

/* Decodes one chunk of the song into `stereo` (headroom, limiter). Returns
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

    frames = bink_audio_read(p->bink, stereo, CHUNK_FRAMES);
    if (frames <= 0) {
        if (frames < 0) fprintf(stderr, "[MUSIC] read error -- next song\n");
        p->draining = 1;
        return decode_chunk(p, stereo);
    }
    if (p->song_channels == 1) {                 /* mono: the same on both sides */
        for (i = frames - 1; i >= 0; i--) {
            stereo[2 * i] = stereo[i];
            stereo[2 * i + 1] = stereo[i];
        }
    }
    for (i = 0; i < 2 * frames; i++) stereo[i] *= s_headroom;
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

        /* menus <-> race: fade out, then the next song for the new place */
        if (generation != p->generation && p->bink && !p->switching) p->switching = 1;
        if (p->switching && p->gain <= 0.0f) {
            close_song(p);
            xa2_music_flush();
            p->switching = 0;
        }
        if (!p->bink && !p->switching) {
            p->generation = generation;
            if (place != PLACE_NONE && !open_next_song(p)) {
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

        target = p->switching ? 0.0f : game_music_volume(p, place);

        /* keep a few chunks queued; nothing to do while silent at 0 (paused) */
        while (p->bink && voice_ready_for_song(p) && xa2_music_queued() < QUEUED_CHUNKS) {
            int frames;
            if (target <= 0.0f && p->gain <= 0.0f && !p->switching) break;
            frames = decode_chunk(p, chunk);
            if (frames <= 0) break;                 /* the song ended: the next one above */
            apply_gain_ramp(p, chunk, frames, target,
                            p->switching ? FADE_SWITCH_SECONDS : FADE_FOLLOW_SECONDS);
            /* a chunk is never more than one voice buffer (CHUNK_FRAMES + the limiter's tail) */
            if (!submit_chunk(p, chunk, frames)) break;
            if (!p->bink) break;                    /* that was the song's last chunk */
        }
        /* the song ended during a fade-out: nothing left to fade */
        if (p->switching && !p->bink) p->gain = 0.0f;

        Sleep(5);
    }
}
