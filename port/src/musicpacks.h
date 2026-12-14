/* musicpacks -- the music packs in mods\music: what custommusic.c plays.
 *
 * A pack is a folder mods\music\<pack>\ with its songs and a description:
 *
 *   pack.ini   (the Rethawed layout)
 *       [PackInfo]
 *       Name=Kill Bill Vol. 1 Original Soundtrack
 *       Author=SlawPro
 *       Version=1.0
 *       Description=Released in 2003
 *       [KB1 - Twisted Nerve]           <- the song's file name, no extension
 *       band=Bernard Herrmann
 *       track_title=Twisted Nerve
 *       genre=Classical Film Score
 *       album=Kill Bill Vol. 1 Original Soundtrack
 *       album_art=cover                 (kept, not used yet)
 *       game_logo=gamelogo_rethawed     (kept, not used yet)
 *
 *   or pack.json, the same in JSON:
 *       { "name": ..., "author": ..., "version": ..., "description": ...,
 *         "tracks": [ { "file": "KB1 - Twisted Nerve", "band": ...,
 *                       "track_title": ..., "genre": ..., "album": ... } ] }
 *     ("artist" / "title" are taken for "band" / "track_title" too)
 *
 *   songs: .bik (Bink audio, as Rethawed), .ogg, .mp3, .flac, .wav
 *
 * Songs play in the order the description lists them; songs it doesn't list
 * come after, by file name, titled with it. A listed song whose file is
 * missing, or a .bik with no audio in it, is left out with a line in the log.
 * A folder with no playable song is not a pack. Without pack.ini / pack.json
 * a folder of songs is still a pack, named after the folder.
 *
 * Text is UTF-8 (a file that isn't is read as Latin-1). Portable C99: the
 * game (Windows, wide paths) and the host test (musicpacks_test) both use it. */
#ifndef MUSICPACKS_H
#define MUSICPACKS_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MUSIC_BIK, MUSIC_OGG, MUSIC_MP3, MUSIC_FLAC, MUSIC_WAV, MUSIC_N_FORMATS,
    MUSIC_GAME_SONG = MUSIC_N_FORMATS   /* not a file: one of the game's own songs (music_jukebox.h) */
} MusicFormat;

typedef struct MusicTrack {
    char *path;          /* the song's file, full path (UTF-8) */
    char *key;           /* "<pack folder>/<file name without extension>": the
                            track's name in the saved choices */
    char *title;         /* track_title, else the file name */
    char *artist;        /* band ("" if none) */
    char *genre;
    char *album;
    char *album_art;     /* kept for later */
    char *game_logo;     /* kept for later */
    MusicFormat format;
    int listed;          /* 1: in pack.ini / pack.json, 0: found in the folder */
    float loudness;      /* LUFS, from the description's "loudness" (pack.ini
                            loudness=, pack.json number); 0: not given, measured */
} MusicTrack;

typedef struct MusicPack {
    char *folder;        /* the folder's name (the pack's name in the saved choices) */
    char *dir;           /* full path */
    char *name;          /* [PackInfo] Name, else the folder's name */
    char *author, *version, *description;
    const char *source;  /* "pack.ini", "pack.json" or "" */
    MusicTrack *tracks;
    int ntracks;
} MusicPack;

typedef struct MusicLibrary {
    MusicPack *packs;    /* by folder name */
    int npacks;
    int skipped;         /* songs left out (missing, no audio) */
} MusicLibrary;

/* Every pack in `root` (e.g. "<game>\mods\music"); a missing root is an
 * empty library. Returns the number of packs. Logs to stderr ("[MUSIC] ..."). */
int  musicpacks_scan(MusicLibrary *library, const char *root);
void musicpacks_free(MusicLibrary *library);

const char *musicpacks_format_name(MusicFormat format);

/* The game's own songs as a pack (custommusic.c), from a pack.json text whose
 * "file"s are the songs' names in jukebox.big ("adamsrevenge"): each track's
 * path is "data\audio\<file>", its format MUSIC_GAME_SONG, its key
 * "<folder>/<file>". Returns 1 if it has songs. Free with musicpacks_free_pack. */
int  musicpacks_game_pack(MusicPack *pack, const char *folder, const char *json_text);
void musicpacks_free_pack(MusicPack *pack);

/* Opens a file for reading by its UTF-8 path (on Windows through the wide
 * API, so accented and non-Latin names work). NULL if it can't be opened. */
#include <stdio.h>
FILE *musicpacks_fopen(const char *path);

/* The string value of "key" at the top level of a JSON object, malloc'd
 * (UTF-8), or NULL if the text isn't JSON or has no such string. */
char *musicpacks_json_string(const char *json_text, const char *key);

#ifdef __cplusplus
}
#endif
#endif
