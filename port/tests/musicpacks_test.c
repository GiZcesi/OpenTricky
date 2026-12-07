/* musicpacks_test -- tests the music pack scanner (musicpacks.c) without the game.
 *
 *   musicpacks_test                  builds test packs in a temporary folder
 *                                    and checks what the scanner makes of them
 *   musicpacks_test <mods\music>     the same, then lists a real folder's packs
 *
 * Exit code 0 when every check passes. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "musicpacks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#define make_folder(path) _mkdir(path)
#define SEP "\\"
#else
#include <sys/stat.h>
#define make_folder(path) mkdir(path, 0755)
#define SEP "/"
#endif

static int g_failures;

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
            g_failures++;                                                         \
        }                                                                         \
    } while (0)

/* ---- building test packs -------------------------------------------------- */

static char g_root[512];   /* the temporary "mods\music" folder */

static void write_bytes(const char *relative_path, const void *data, size_t size)
{
    char path[1024];
    FILE *f;
    snprintf(path, sizeof path, "%s" SEP "%s", g_root, relative_path);
    f = fopen(path, "wb");
    if (!f) {
        perror(path);
        exit(2);
    }
    fwrite(data, 1, size, f);
    fclose(f);
}

static void write_text(const char *relative_path, const char *text)
{
    write_bytes(relative_path, text, strlen(text));
}

static void add_folder(const char *relative_path)
{
    char path[1024];
    snprintf(path, sizeof path, "%s" SEP "%s", g_root, relative_path);
    make_folder(path);
}

/* The start of a Bink 1 file, with `audio_tracks` audio tracks. The scanner
 * only reads the header, so this is enough to look like a real song. */
static void write_bik(const char *relative_path, int audio_tracks)
{
    unsigned char header[64] = { 'B', 'I', 'K', 'i' };
    header[40] = (unsigned char)audio_tracks;
    write_bytes(relative_path, header, sizeof header);
}

static const MusicPack *find_pack(const MusicLibrary *library, const char *folder)
{
    int i;
    for (i = 0; i < library->npacks; i++) {
        if (strcmp(library->packs[i].folder, folder) == 0) return &library->packs[i];
    }
    return NULL;
}

static int same(const char *a, const char *b) { return strcmp(a, b) == 0; }

/* ---- the test packs ------------------------------------------------------- */

/* A Rethawed-style pack with every awkward case at once: a UTF-8 BOM, CRLF
 * line ends, a comment, a listed song with no file, a .bik with no audio, a
 * song in two formats, an unlisted song and a picture. */
static void make_rethawed_pack(void)
{
    add_folder("Kill Bill");
    write_text("Kill Bill" SEP "pack.ini",
               "\xEF\xBB\xBF[PackInfo]\r\n"
               "Name=Kill Bill Vol. 1\r\n"
               "Author=SlawPro\r\n"
               "Version=1.0\r\n"
               "Description=Released in 2003\r\n"
               "; a comment\r\n"
               "[KB1 - Twisted Nerve]\r\n"
               "band=Bernard Herrmann\r\n"
               "track_title=Twisted Nerve\r\n"
               "genre=Classical Film Score\r\n"
               "album_art=cover\r\n"
               "[KB1 - Bang Bang]\r\n"
               "band = Nancy Sinatra \r\n"
               "track_title=Bang Bang, My Baby Shot Me Down\r\n"
               "[KB1 - Gone]\r\n"
               "band=Nobody\r\n"
               "[KB1 - Silent]\r\n"
               "band=Picture\r\n");
    write_bik("Kill Bill" SEP "KB1 - Twisted Nerve.bik", 1);
    write_bik("Kill Bill" SEP "KB1 - Bang Bang.BIK", 1);
    write_text("Kill Bill" SEP "KB1 - Bang Bang.ogg", "OggS");   /* same song, second format */
    write_bik("Kill Bill" SEP "KB1 - Silent.bik", 0);             /* no audio */
    write_bik("Kill Bill" SEP "Axe Throws.bik", 1);               /* not in pack.ini */
    write_text("Kill Bill" SEP "cover.png", "png");
}

/* pack.json: \u escapes (an accent and an emoji), a file named with its
 * extension, "artist" / "title" for "band" / "track_title", a number. */
static void make_json_pack(void)
{
    add_folder("Json Pack");
    write_text("Json Pack" SEP "pack.json",
               "{\n"
               "  \"name\": \"Caf\\u00e9 \\ud83c\\udfb5\",\n"
               "  \"author\": \"A\",\n"
               "  \"version\": 2,\n"
               "  \"tracks\": [\n"
               "    { \"file\": \"b.mp3\", \"artist\": \"B\", \"title\": \"Bee\" },\n"
               "    { \"file\": \"a\", \"band\": \"A\" }\n"
               "  ]\n"
               "}\n");
    write_text("Json Pack" SEP "a.flac", "fLaC");
    write_text("Json Pack" SEP "b.mp3", "ID3");
}

static void make_other_folders(void)
{
    /* songs with no description at all */
    add_folder("Loose Songs");
    write_text("Loose Songs" SEP "zeta.wav", "RIFF");
    write_text("Loose Songs" SEP "Alpha.ogg", "OggS");
    write_text("Loose Songs" SEP "notes.txt", "x");

    /* a pack.ini saved as Latin-1 by an old Windows editor */
    add_folder("Latin");
    write_text("Latin" SEP "pack.ini", "[PackInfo]\nName=Beyonc\xE9\n[s]\nband=Mot\xF6rhead\n");
    write_text("Latin" SEP "s.ogg", "OggS");

    /* not packs */
    add_folder("Empty");
    add_folder("Pictures");
    write_text("Pictures" SEP "cover.png", "png");
    add_folder("Broken");
    write_text("Broken" SEP "pack.json", "{ \"name\": ");

    /* broken JSON but a song: a pack, songs by file name */
    add_folder("Broken Json Songs");
    write_text("Broken Json Songs" SEP "pack.json", "{ oops");
    write_text("Broken Json Songs" SEP "x.ogg", "OggS");
}

/* ---- the checks ------------------------------------------------------------- */

static void check_rethawed_pack(const MusicLibrary *library)
{
    const MusicPack *pack = find_pack(library, "Kill Bill");
    CHECK(pack != NULL);
    if (!pack) return;

    CHECK(same(pack->name, "Kill Bill Vol. 1"));
    CHECK(same(pack->author, "SlawPro"));
    CHECK(same(pack->description, "Released in 2003"));
    CHECK(same(pack->source, "pack.ini"));

    /* Twisted Nerve, Bang Bang (once), then the unlisted Axe Throws.
     * Gone (no file) and Silent (no audio) are left out. */
    CHECK(pack->ntracks == 3);
    if (pack->ntracks != 3) return;

    CHECK(same(pack->tracks[0].title, "Twisted Nerve"));
    CHECK(pack->tracks[0].listed);
    CHECK(same(pack->tracks[0].genre, "Classical Film Score"));
    CHECK(same(pack->tracks[0].album_art, "cover"));
    CHECK(same(pack->tracks[0].key, "Kill Bill/KB1 - Twisted Nerve"));

    CHECK(same(pack->tracks[1].artist, "Nancy Sinatra"));          /* spaces trimmed */
    CHECK(pack->tracks[1].format == MUSIC_BIK);                    /* .BIK chosen over .ogg */

    CHECK(same(pack->tracks[2].title, "Axe Throws"));              /* titled by file name */
    CHECK(!pack->tracks[2].listed);
    CHECK(same(pack->tracks[2].artist, ""));
}

static void check_json_pack(const MusicLibrary *library)
{
    const MusicPack *pack = find_pack(library, "Json Pack");
    CHECK(pack != NULL);
    if (!pack) return;

    CHECK(same(pack->name, "Caf\xC3\xA9 \xF0\x9F\x8E\xB5"));       /* "Café 🎵" in UTF-8 */
    CHECK(same(pack->version, ""));                                 /* a number isn't text */
    CHECK(pack->ntracks == 2);
    if (pack->ntracks != 2) return;

    CHECK(same(pack->tracks[0].title, "Bee"));
    CHECK(same(pack->tracks[0].artist, "B"));
    CHECK(pack->tracks[0].format == MUSIC_MP3);
    CHECK(same(pack->tracks[1].title, "a"));
    CHECK(pack->tracks[1].format == MUSIC_FLAC);
}

static void check_other_folders(const MusicLibrary *library)
{
    const MusicPack *loose = find_pack(library, "Loose Songs");
    const MusicPack *latin = find_pack(library, "Latin");
    const MusicPack *broken_json = find_pack(library, "Broken Json Songs");

    CHECK(loose != NULL);
    if (loose) {
        CHECK(same(loose->name, "Loose Songs"));                    /* the folder's name */
        CHECK(same(loose->source, ""));
        CHECK(loose->ntracks == 2);                                 /* notes.txt isn't a song */
        if (loose->ntracks == 2) {
            CHECK(same(loose->tracks[0].title, "Alpha"));           /* by name, any case */
            CHECK(same(loose->tracks[1].title, "zeta"));
        }
    }

    CHECK(latin != NULL);
    if (latin) {
        CHECK(same(latin->name, "Beyonc\xC3\xA9"));
        if (latin->ntracks > 0) CHECK(same(latin->tracks[0].artist, "Mot\xC3\xB6rhead"));
    }

    CHECK(broken_json != NULL);
    if (broken_json) {
        CHECK(broken_json->ntracks == 1);
        CHECK(same(broken_json->name, "Broken Json Songs"));
    }

    CHECK(find_pack(library, "Empty") == NULL);
    CHECK(find_pack(library, "Pictures") == NULL);
    CHECK(find_pack(library, "Broken") == NULL);
}

static void run_built_in_tests(void)
{
    MusicLibrary library;
    const char *temp = getenv("TEMP");
    if (!temp) temp = getenv("TMPDIR");
#ifndef _WIN32
    if (!temp) temp = "/tmp";
#endif
    if (!temp) temp = ".";
    snprintf(g_root, sizeof g_root, "%s" SEP "musicpacks_test_%lu", temp, (unsigned long)time(NULL));
    make_folder(g_root);

    make_rethawed_pack();
    make_json_pack();
    make_other_folders();

    CHECK(musicpacks_scan(&library, g_root) == 5);
    check_rethawed_pack(&library);
    check_json_pack(&library);
    check_other_folders(&library);
    CHECK(library.skipped == 2);                                    /* Gone and Silent */
    if (library.npacks > 0)
        CHECK(same(library.packs[0].folder, "Broken Json Songs"));  /* packs by folder name */
    musicpacks_free(&library);

    /* no mods\music folder at all: simply no packs */
    CHECK(musicpacks_scan(&library, "this folder does not exist") == 0);
    CHECK(library.npacks == 0);
    musicpacks_free(&library);
}

/* The choices file's reader: one top-level string. */
static void check_json_string(void)
{
    char *value;

    value = musicpacks_json_string("{ \"playlist\": \"ssx_reboot_tracks\" }", "playlist");
    CHECK(value && same(value, "ssx_reboot_tracks"));
    free(value);

    value = musicpacks_json_string("{ \"other\": 1, \"Playlist\": \"Mixed\" }", "playlist");   /* key: any case */
    CHECK(value && same(value, "Mixed"));
    free(value);

    CHECK(musicpacks_json_string("{ \"playlist\": 3 }", "playlist") == NULL);   /* not a string */
    CHECK(musicpacks_json_string("{ \"playlist\": ", "playlist") == NULL);      /* broken */
    CHECK(musicpacks_json_string("", "playlist") == NULL);
}

/* ---- listing a real folder ------------------------------------------------ */

static void list_packs(const char *folder)
{
    MusicLibrary library;
    int i, j;
    musicpacks_scan(&library, folder);
    for (i = 0; i < library.npacks; i++) {
        const MusicPack *pack = &library.packs[i];
        printf("\n%s  [%s]  by %s, v%s -- %s\n", pack->name, pack->folder,
               pack->author, pack->version, pack->description);
        for (j = 0; j < pack->ntracks; j++) {
            const MusicTrack *track = &pack->tracks[j];
            printf("  %2d %-34.34s %-30.30s %-24.24s %s%s\n", j + 1,
                   track->title, track->artist, track->genre,
                   musicpacks_format_name(track->format),
                   track->listed ? "" : "  (not in pack.ini)");
        }
    }
    printf("\n%d packs, %d songs left out\n", library.npacks, library.skipped);
    musicpacks_free(&library);
}

int main(int argc, char **argv)
{
    run_built_in_tests();
    check_json_string();
    printf("musicpacks_test: %s\n", g_failures ? "FAILED" : "all passed");
    if (argc > 1) list_packs(argv[1]);
    return g_failures != 0;
}
