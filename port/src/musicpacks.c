/* musicpacks -- finds the music packs in mods\music. See musicpacks.h for the
 * pack format and the rules for which songs play.
 *
 * How a folder becomes a pack:
 *   1. list the song files in it (.bik .ogg .mp3 .flac .wav)
 *   2. read its description: pack.ini, or pack.json turned into the same
 *      [sections] as pack.ini so the rest of the code sees one format
 *   3. add the songs the description lists, in its order
 *   4. add the songs it doesn't list, by file name
 * A folder that ends up with no playable song is not a pack.
 *
 * Paths are UTF-8 everywhere in this file. On Windows they are converted to
 * UTF-16 only at the moment a file or folder is opened. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L        /* for POSIX opendir / stat */
#endif
#include "musicpacks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#define PATH_SEP "\\"
#else
#include <dirent.h>
#include <sys/stat.h>
#define PATH_SEP "/"
#endif

/* Limits, so a strange folder can't make the game use unbounded memory. */
#define MAX_DESCRIPTION_BYTES  (1u << 20)   /* pack.ini / pack.json */
#define MAX_TRACKS_PER_PACK    4096
#define MAX_PACKS              1024
#define MAX_FOLDER_ENTRIES     100000
#define MAX_JSON_DEPTH         32

/* =========================================================================
 * Small string helpers
 * ========================================================================= */

/* A malloc'd copy of the first n bytes of s, 0-terminated. */
static char *copy_n(const char *s, size_t n)
{
    char *copy = (char *)malloc(n + 1);
    if (!copy) return NULL;
    memcpy(copy, s, n);
    copy[n] = 0;
    return copy;
}

/* A malloc'd copy of s; NULL becomes "" so callers never hold NULL strings. */
static char *copy_str(const char *s)
{
    if (!s) s = "";
    return copy_n(s, strlen(s));
}

/* a + sep + b, malloc'd. */
static char *concat3(const char *a, const char *sep, const char *b)
{
    size_t len_a = strlen(a);
    size_t len_sep = strlen(sep);
    size_t len_b = strlen(b);
    char *out = (char *)malloc(len_a + len_sep + len_b + 1);
    if (!out) return NULL;
    memcpy(out, a, len_a);
    memcpy(out + len_a, sep, len_sep);
    memcpy(out + len_a + len_sep, b, len_b + 1);
    return out;
}

static int ascii_lower(int c)
{
    if (c >= 'A' && c <= 'Z') return c + ('a' - 'A');
    return c;
}

/* Compares ignoring ASCII case ("Song.BIK" == "song.bik"). Non-ASCII letters
 * must match exactly, which is fine for file names. */
static int compare_nocase(const char *a, const char *b)
{
    for (;; a++, b++) {
        int ca = ascii_lower((unsigned char)*a);
        int cb = ascii_lower((unsigned char)*b);
        if (ca != cb || ca == 0) return ca - cb;
    }
}

/* qsort comparator for an array of char*. */
static int compare_strings_nocase(const void *a, const void *b)
{
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return compare_nocase(sa, sb);
}

/* =========================================================================
 * Text encoding
 *
 * Pack descriptions should be UTF-8, but packs made with old Windows tools
 * are often Latin-1 (Windows-1252). A file that isn't valid UTF-8 is read as
 * Latin-1, so "Beyonc\xE9" still shows as "Beyoncé".
 * ========================================================================= */

static int is_valid_utf8(const unsigned char *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        unsigned lead = s[i];
        int continuation_bytes;

        if (lead < 0x80) {                       /* plain ASCII */
            i++;
            continue;
        }
        if (lead >= 0xC2 && lead <= 0xDF)      continuation_bytes = 1;
        else if (lead >= 0xE0 && lead <= 0xEF) continuation_bytes = 2;
        else if (lead >= 0xF0 && lead <= 0xF4) continuation_bytes = 3;
        else return 0;

        if (i + (size_t)continuation_bytes >= n) return 0;   /* cut off at the end */
        for (i++; continuation_bytes > 0; continuation_bytes--, i++) {
            if ((s[i] & 0xC0) != 0x80) return 0;
        }
    }
    return 1;
}

/* Every Latin-1 byte is the Unicode character of the same number, so each
 * byte above 0x7F becomes two UTF-8 bytes. */
static char *latin1_to_utf8(const unsigned char *s, size_t n)
{
    char *out = (char *)malloc(n * 2 + 1);
    char *p = out;
    size_t i;
    if (!out) return NULL;
    for (i = 0; i < n; i++) {
        if (s[i] < 0x80) {
            *p++ = (char)s[i];
        } else {
            *p++ = (char)(0xC0 | (s[i] >> 6));
            *p++ = (char)(0x80 | (s[i] & 0x3F));
        }
    }
    *p = 0;
    return out;
}

/* Writes code point c as UTF-8 at *out and moves *out past it. */
static void append_utf8(char **out, unsigned c)
{
    char *p = *out;
    if (c < 0x80) {
        *p++ = (char)c;
    } else if (c < 0x800) {
        *p++ = (char)(0xC0 | (c >> 6));
        *p++ = (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        *p++ = (char)(0xE0 | (c >> 12));
        *p++ = (char)(0x80 | ((c >> 6) & 0x3F));
        *p++ = (char)(0x80 | (c & 0x3F));
    } else {
        *p++ = (char)(0xF0 | (c >> 18));
        *p++ = (char)(0x80 | ((c >> 12) & 0x3F));
        *p++ = (char)(0x80 | ((c >> 6) & 0x3F));
        *p++ = (char)(0x80 | (c & 0x3F));
    }
    *out = p;
}

/* =========================================================================
 * Files and folders (UTF-8 paths on every platform)
 * ========================================================================= */

typedef struct {
    char *name;      /* UTF-8, no path */
    int is_folder;
} FolderEntry;

static void free_folder_entries(FolderEntry *entries, int count)
{
    int i;
    for (i = 0; i < count; i++) free(entries[i].name);
    free(entries);
}

/* Adds one entry to a growing array; returns 0 if out of memory. */
static int push_folder_entry(FolderEntry **entries, int *count, int *capacity,
                             char *name, int is_folder)
{
    if (*count == *capacity) {
        int new_capacity = *capacity ? *capacity * 2 : 32;
        FolderEntry *grown = (FolderEntry *)realloc(*entries, sizeof(FolderEntry) * (size_t)new_capacity);
        if (!grown) return 0;
        *entries = grown;
        *capacity = new_capacity;
    }
    (*entries)[*count].name = name;
    (*entries)[*count].is_folder = is_folder;
    (*count)++;
    return 1;
}

#ifdef _WIN32

static WCHAR *utf8_to_wide(const char *s)
{
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    WCHAR *wide;
    if (len <= 0) return NULL;
    wide = (WCHAR *)malloc(sizeof(WCHAR) * (size_t)len);
    if (wide) MultiByteToWideChar(CP_UTF8, 0, s, -1, wide, len);
    return wide;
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

static FILE *open_for_reading(const char *path)
{
    WCHAR *wide_path = utf8_to_wide(path);
    FILE *f = NULL;
    if (wide_path) f = _wfopen(wide_path, L"rb");
    free(wide_path);
    return f;
}

/* Everything in `folder` except ".", "..", dot files and hidden files. */
static int list_folder(const char *folder, FolderEntry **entries_out)
{
    FolderEntry *entries = NULL;
    int count = 0, capacity = 0;
    char *pattern = concat3(folder, "\\", "*");
    WCHAR *wide_pattern = pattern ? utf8_to_wide(pattern) : NULL;
    WIN32_FIND_DATAW found;
    HANDLE search;

    free(pattern);
    *entries_out = NULL;
    if (!wide_pattern) return 0;
    search = FindFirstFileW(wide_pattern, &found);
    free(wide_pattern);
    if (search == INVALID_HANDLE_VALUE) return 0;   /* no such folder, or empty */

    do {
        char *name;
        if (found.cFileName[0] == L'.') continue;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;
        name = wide_to_utf8(found.cFileName);
        if (!name) continue;
        if (!push_folder_entry(&entries, &count, &capacity, name,
                               (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)) {
            free(name);
            break;
        }
    } while (count < MAX_FOLDER_ENTRIES && FindNextFileW(search, &found));

    FindClose(search);
    *entries_out = entries;
    return count;
}

#else  /* POSIX: the host test on Linux / macOS */

static FILE *open_for_reading(const char *path)
{
    return fopen(path, "rb");
}

static int list_folder(const char *folder, FolderEntry **entries_out)
{
    FolderEntry *entries = NULL;
    int count = 0, capacity = 0;
    DIR *dir = opendir(folder);
    struct dirent *item;

    *entries_out = NULL;
    if (!dir) return 0;
    while (count < MAX_FOLDER_ENTRIES && (item = readdir(dir)) != NULL) {
        char *full_path;
        char *name;
        struct stat info;
        if (item->d_name[0] == '.') continue;
        full_path = concat3(folder, "/", item->d_name);
        if (!full_path) continue;
        if (stat(full_path, &info) != 0) {
            free(full_path);
            continue;
        }
        free(full_path);
        name = copy_str(item->d_name);
        if (!name) continue;
        if (!push_folder_entry(&entries, &count, &capacity, name, S_ISDIR(info.st_mode))) {
            free(name);
            break;
        }
    }
    closedir(dir);
    *entries_out = entries;
    return count;
}

#endif

/* The whole file as UTF-8 text (BOM removed, Latin-1 converted), or NULL if
 * it can't be read or is bigger than MAX_DESCRIPTION_BYTES. */
static char *read_text_file(const char *path)
{
    FILE *f = open_for_reading(path);
    unsigned char *bytes;
    size_t n;
    char *text;

    if (!f) return NULL;
    bytes = (unsigned char *)malloc(MAX_DESCRIPTION_BYTES + 1);
    if (!bytes) {
        fclose(f);
        return NULL;
    }
    n = fread(bytes, 1, MAX_DESCRIPTION_BYTES + 1, f);
    fclose(f);
    if (n > MAX_DESCRIPTION_BYTES) {
        free(bytes);
        return NULL;
    }

    /* Notepad's UTF-8 byte order mark */
    if (n >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        memmove(bytes, bytes + 3, n - 3);
        n -= 3;
    }

    if (is_valid_utf8(bytes, n)) {
        bytes[n] = 0;
        return (char *)bytes;
    }
    text = latin1_to_utf8(bytes, n);
    free(bytes);
    return text;
}

/* =========================================================================
 * Song files
 * ========================================================================= */

static const char *const k_format_extension[MUSIC_N_FORMATS] = { "bik", "ogg", "mp3", "flac", "wav" };

const char *musicpacks_format_name(MusicFormat format)
{
    if (format == MUSIC_GAME_SONG) return "jukebox.big";
    if ((unsigned)format >= MUSIC_N_FORMATS) return "?";
    return k_format_extension[format];
}

/* The format of a file name by its extension, or -1 if it isn't a song.
 * *dot_out (if given) is set to the extension's dot. */
static int format_of_file_name(const char *name, const char **dot_out)
{
    const char *dot = strrchr(name, '.');
    int format;
    if (!dot || dot == name) return -1;
    for (format = 0; format < MUSIC_N_FORMATS; format++) {
        if (compare_nocase(dot + 1, k_format_extension[format]) == 0) {
            if (dot_out) *dot_out = dot;
            return format;
        }
    }
    return -1;
}

/* A song file found in a pack's folder. */
typedef struct {
    char *file_name;   /* "KB1 - Twisted Nerve.bik" */
    char *stem;        /* "KB1 - Twisted Nerve" */
    MusicFormat format;
    int used;          /* already a track (or set aside) */
} SongFile;

/* Sorted by name, and for the same name by format, so .bik comes first. */
static int compare_song_files(const void *a, const void *b)
{
    const SongFile *sa = (const SongFile *)a;
    const SongFile *sb = (const SongFile *)b;
    int by_name = compare_nocase(sa->stem, sb->stem);
    if (by_name != 0) return by_name;
    return (int)sa->format - (int)sb->format;
}

static void free_song_files(SongFile *songs, int count)
{
    int i;
    for (i = 0; i < count; i++) {
        free(songs[i].file_name);
        free(songs[i].stem);
    }
    free(songs);
}

/* The song files of a folder, sorted. */
static int list_song_files(const char *folder, SongFile **songs_out)
{
    FolderEntry *entries;
    int entry_count = list_folder(folder, &entries);
    SongFile *songs = (SongFile *)calloc((size_t)(entry_count > 0 ? entry_count : 1), sizeof(SongFile));
    int count = 0;
    int i;

    *songs_out = songs;
    if (!songs) {
        free_folder_entries(entries, entry_count);
        return 0;
    }
    for (i = 0; i < entry_count; i++) {
        const char *dot = NULL;
        int format;
        if (entries[i].is_folder) continue;
        format = format_of_file_name(entries[i].name, &dot);
        if (format < 0) continue;
        songs[count].file_name = entries[i].name;
        songs[count].stem = copy_n(entries[i].name, (size_t)(dot - entries[i].name));
        songs[count].format = (MusicFormat)format;
        entries[i].name = NULL;          /* now owned by songs[count] */
        if (!songs[count].stem) {
            free(songs[count].file_name);
            continue;
        }
        count++;
    }
    free_folder_entries(entries, entry_count);
    qsort(songs, (size_t)count, sizeof(SongFile), compare_song_files);
    return count;
}

/* A song is played once: once one file of a name is used, the same song in
 * other formats ("Song.bik" and "Song.ogg") is set aside too. */
static void mark_song_used(SongFile *songs, int count, const SongFile *song)
{
    int i;
    for (i = 0; i < count; i++) {
        if (compare_nocase(songs[i].stem, song->stem) == 0) songs[i].used = 1;
    }
}

/* The song a pack.ini section (or pack.json "file") names. Usually the name
 * has no extension and any format matches (the sort puts .bik first); a name
 * with an extension ("b.mp3") matches that exact file. */
static SongFile *find_song_file(SongFile *songs, int count, const char *name)
{
    int i;
    for (i = 0; i < count; i++) {
        if (!songs[i].used && compare_nocase(songs[i].stem, name) == 0) return &songs[i];
    }
    if (format_of_file_name(name, NULL) >= 0) {
        for (i = 0; i < count; i++) {
            if (!songs[i].used && compare_nocase(songs[i].file_name, name) == 0) return &songs[i];
        }
    }
    return NULL;
}

/* Why a .bik can't be played, or NULL if it looks fine. Only the header is
 * read; the player finds any damage further in. Some exports are a single
 * video frame with no audio at all ("has no audio in it"). */
static const char *bik_problem(const char *path)
{
    unsigned char header[44];
    FILE *f = open_for_reading(path);
    size_t n;
    unsigned audio_tracks;

    if (!f) return "can't be opened";
    n = fread(header, 1, sizeof header, f);
    fclose(f);
    if (n < sizeof header) return "is too short";

    if (header[0] == 'K' && header[1] == 'B' && header[2] == '2')
        return "is Bink 2 (only Bink 1 audio is played)";
    if (header[0] != 'B' || header[1] != 'I' || header[2] != 'K')
        return "isn't a Bink file";
    if (header[3] < 'b' || header[3] > 'k')          /* Bink 1 revisions b..k */
        return "isn't a Bink file";

    /* bytes 40..43: the number of audio tracks */
    audio_tracks = header[40] | (header[41] << 8) | (header[42] << 16) | ((unsigned)header[43] << 24);
    if (audio_tracks == 0) return "has no audio in it";
    return NULL;
}

/* =========================================================================
 * Descriptions: [sections] of key=value lines
 *
 * pack.ini is read directly into these; pack.json is converted into them, so
 * the pack code below only knows one format.
 * ========================================================================= */

typedef struct {
    char *key;
    char *value;
} IniEntry;

typedef struct {
    char *name;            /* "PackInfo", or a song's file name */
    IniEntry *entries;
    int entry_count;
} IniSection;

static void free_sections(IniSection *sections, int count)
{
    int i, j;
    for (i = 0; i < count; i++) {
        for (j = 0; j < sections[i].entry_count; j++) {
            free(sections[i].entries[j].key);
            free(sections[i].entries[j].value);
        }
        free(sections[i].entries);
        free(sections[i].name);
    }
    free(sections);
}

/* The value of `key` in a section (ignoring case), or NULL. If a key is
 * written twice, the last one counts, as in most INI readers. */
static const char *section_value(const IniSection *section, const char *key)
{
    int i;
    for (i = section->entry_count - 1; i >= 0; i--) {
        if (compare_nocase(section->entries[i].key, key) == 0) return section->entries[i].value;
    }
    return NULL;
}

/* Adds key=value to a section (both copied); 0 if out of memory. */
static int section_add(IniSection *section, const char *key, const char *value)
{
    IniEntry *grown = (IniEntry *)realloc(section->entries, sizeof(IniEntry) * (size_t)(section->entry_count + 1));
    IniEntry *entry;
    if (!grown) return 0;
    section->entries = grown;
    entry = &section->entries[section->entry_count];
    entry->key = copy_str(key);
    entry->value = copy_str(value);
    if (!entry->key || !entry->value) {
        free(entry->key);
        free(entry->value);
        return 0;
    }
    section->entry_count++;
    return 1;
}

/* The text between start and end with spaces / tabs / \r trimmed from both
 * ends; a value written in quotes keeps the spaces inside them. */
static char *copy_trimmed(const char *start, const char *end)
{
    while (start < end && (*start == ' ' || *start == '\t')) start++;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) end--;
    if (end - start >= 2) {
        int double_quoted = (*start == '"' && end[-1] == '"');
        int single_quoted = (*start == '\'' && end[-1] == '\'');
        if (double_quoted || single_quoted) {
            start++;
            end--;
        }
    }
    return copy_n(start, (size_t)(end - start));
}

/* Reads pack.ini text into sections; returns how many. Lines starting with
 * ';' or '#' are comments. key=value lines before the first [section] are
 * ignored. */
static int parse_ini(const char *text, IniSection **sections_out)
{
    IniSection *sections = NULL;
    int count = 0, capacity = 0;
    const char *line = text;

    while (*line) {
        const char *line_end = strchr(line, '\n');
        const char *p = line;
        if (!line_end) line_end = line + strlen(line);
        while (p < line_end && (*p == ' ' || *p == '\t')) p++;

        if (p < line_end && *p == '[') {
            /* [Section Name] -- up to the last ']', so names may contain brackets */
            const char *close = line_end;
            while (close > p && *close != ']') close--;
            if (close > p) {
                if (count == capacity) {
                    int new_capacity = capacity ? capacity * 2 : 16;
                    IniSection *grown = (IniSection *)realloc(sections, sizeof(IniSection) * (size_t)new_capacity);
                    if (!grown) break;
                    sections = grown;
                    capacity = new_capacity;
                }
                sections[count].name = copy_trimmed(p + 1, close);
                sections[count].entries = NULL;
                sections[count].entry_count = 0;
                if (sections[count].name) count++;
            }
        } else if (p < line_end && *p != ';' && *p != '#' && count > 0) {
            const char *equals = (const char *)memchr(p, '=', (size_t)(line_end - p));
            if (equals) {
                char *key = copy_trimmed(p, equals);
                char *value = copy_trimmed(equals + 1, line_end);
                if (key && value) section_add(&sections[count - 1], key, value);
                free(key);
                free(value);
            }
        }

        line = (*line_end) ? line_end + 1 : line_end;
    }
    *sections_out = sections;
    return count;
}

/* -------------------------------------------------------------------------
 * pack.json -- a small JSON reader: objects, arrays and strings. Numbers,
 * true, false and null are kept as their text (JSON_OTHER); only a track's
 * "loudness" number is used.
 * ------------------------------------------------------------------------- */

typedef enum { JSON_OTHER, JSON_STRING, JSON_OBJECT, JSON_ARRAY } JsonType;

typedef struct JsonValue JsonValue;
struct JsonValue {
    JsonType type;
    char *string;          /* JSON_STRING */
    char **keys;           /* JSON_OBJECT: keys[i] names items[i] */
    JsonValue *items;      /* JSON_OBJECT values / JSON_ARRAY items */
    int count;
};

static void json_free(JsonValue *value)
{
    int i;
    for (i = 0; i < value->count; i++) {
        json_free(&value->items[i]);
        if (value->keys) free(value->keys[i]);
    }
    free(value->items);
    free(value->keys);
    free(value->string);
    memset(value, 0, sizeof *value);
}

static const char *skip_whitespace(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

/* Four hex digits, as in é. */
static int parse_hex4(const char *p, unsigned *value)
{
    int i;
    *value = 0;
    for (i = 0; i < 4; i++) {
        int c = ascii_lower((unsigned char)p[i]);
        *value <<= 4;
        if (c >= '0' && c <= '9')      *value |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') *value |= (unsigned)(c - 'a' + 10);
        else return 0;
    }
    return 1;
}

/* A "string" at p into *out (malloc'd, UTF-8). Returns the text after the
 * closing quote, or NULL if it isn't a complete string. */
static const char *parse_json_string(const char *p, char **out)
{
    const char *q;
    char *dest;
    size_t length = 0;

    *out = NULL;
    if (*p != '"') return NULL;

    /* first find the closing quote, to know how much to allocate */
    for (q = p + 1; *q && *q != '"'; q++, length++) {
        if (*q == '\\' && q[1]) q++;
    }
    if (*q != '"') return NULL;
    dest = *out = (char *)malloc(length * 4 + 1);   /* a \u escape can become 4 bytes */
    if (!dest) return NULL;

    for (q = p + 1; *q != '"'; q++) {
        if (*q != '\\') {
            *dest++ = *q;
            continue;
        }
        q++;
        switch (*q) {
        case 'n': *dest++ = '\n'; break;
        case 't': *dest++ = '\t'; break;
        case 'r': *dest++ = '\r'; break;
        case 'b': *dest++ = '\b'; break;
        case 'f': *dest++ = '\f'; break;
        case 'u': {
            unsigned code, low;
            if (!parse_hex4(q + 1, &code)) {
                *dest++ = '?';
                break;
            }
            q += 4;
            /* characters above U+FFFF come as a pair: 🎵 */
            if (code >= 0xD800 && code < 0xDC00 && q[1] == '\\' && q[2] == 'u' &&
                parse_hex4(q + 3, &low) && low >= 0xDC00 && low < 0xE000) {
                code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                q += 6;
            } else if (code >= 0xD800 && code < 0xE000) {
                code = 0xFFFD;                      /* half a pair: the replacement character */
            }
            append_utf8(&dest, code);
            break;
        }
        default:                                    /* \" \\ \/ */
            *dest++ = *q;
            break;
        }
    }
    *dest = 0;
    return q + 1;
}

/* Reads one JSON value at p into *value. Returns the text after it, or NULL
 * if the JSON is broken. */
static const char *parse_json_value(const char *p, JsonValue *value, int depth)
{
    memset(value, 0, sizeof *value);
    p = skip_whitespace(p);
    if (depth > MAX_JSON_DEPTH) return NULL;

    if (*p == '"') {
        value->type = JSON_STRING;
        return parse_json_string(p, &value->string);
    }

    if (*p == '{' || *p == '[') {
        int is_object = (*p == '{');
        char closing = is_object ? '}' : ']';
        value->type = is_object ? JSON_OBJECT : JSON_ARRAY;
        p = skip_whitespace(p + 1);
        if (*p == closing) return p + 1;           /* {} or [] */

        for (;;) {
            char *key = NULL;
            JsonValue *grown_items;

            if (is_object) {
                p = parse_json_string(skip_whitespace(p), &key);
                if (!p) return NULL;
                p = skip_whitespace(p);
                if (*p != ':') {
                    free(key);
                    return NULL;
                }
                p++;
            }

            grown_items = (JsonValue *)realloc(value->items, sizeof(JsonValue) * (size_t)(value->count + 1));
            if (!grown_items) {
                free(key);
                return NULL;
            }
            value->items = grown_items;
            if (is_object) {
                char **grown_keys = (char **)realloc(value->keys, sizeof(char *) * (size_t)(value->count + 1));
                if (!grown_keys) {
                    free(key);
                    return NULL;
                }
                value->keys = grown_keys;
                value->keys[value->count] = key;
            }

            p = parse_json_value(p, &value->items[value->count], depth + 1);
            value->count++;                        /* counted even if broken, so it is freed */
            if (!p) return NULL;

            p = skip_whitespace(p);
            if (*p == ',') {
                p++;
                continue;
            }
            if (*p == closing) return p + 1;
            return NULL;
        }
    }

    /* a number, true, false or null: kept as its text */
    if (*p == 0) return NULL;
    {
        const char *start = p;
        while (*p && *p != ',' && *p != '}' && *p != ']' &&
               *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
            p++;
        }
        value->string = copy_n(start, (size_t)(p - start));
    }
    return p;
}

/* object["key"] if it is a string (key ignoring case), else NULL. */
static const char *json_string_member(const JsonValue *object, const char *key)
{
    int i;
    if (object->type != JSON_OBJECT) return NULL;
    for (i = 0; i < object->count; i++) {
        if (compare_nocase(object->keys[i], key) == 0 && object->items[i].type == JSON_STRING)
            return object->items[i].string;
    }
    return NULL;
}

/* object["key"] if it is an array, else NULL. */
static const JsonValue *json_array_member(const JsonValue *object, const char *key)
{
    int i;
    if (object->type != JSON_OBJECT) return NULL;
    for (i = 0; i < object->count; i++) {
        if (compare_nocase(object->keys[i], key) == 0 && object->items[i].type == JSON_ARRAY)
            return &object->items[i];
    }
    return NULL;
}

/* Which pack.json names become which pack.ini keys. */
typedef struct {
    const char *json_name;
    const char *ini_key;
} NameMapping;

static const NameMapping k_pack_info_names[] = {
    { "name", "Name" },
    { "author", "Author" },
    { "version", "Version" },
    { "description", "Description" },
};

static const NameMapping k_track_names[] = {
    { "band", "band" },
    { "artist", "band" },                 /* the plainer word works too */
    { "track_title", "track_title" },
    { "title", "track_title" },
    { "genre", "genre" },
    { "album", "album" },
    { "album_art", "album_art" },
    { "game_logo", "game_logo" },
};

#define COUNT_OF(array) ((int)(sizeof(array) / sizeof((array)[0])))

static void copy_json_members(IniSection *section, const JsonValue *object,
                              const NameMapping *names, int name_count)
{
    int i;
    for (i = 0; i < name_count; i++) {
        const char *value = json_string_member(object, names[i].json_name);
        if (value) section_add(section, names[i].ini_key, value);
    }
}

/* A track's "loudness" (a number, LUFS) as the section's "loudness" text. */
static void copy_json_loudness(IniSection *section, const JsonValue *track)
{
    int i;
    for (i = 0; i < track->count; i++) {
        if (compare_nocase(track->keys[i], "loudness") == 0 && track->items[i].type == JSON_OTHER &&
            track->items[i].string)
            section_add(section, "loudness", track->items[i].string);
    }
}

/* pack.json as the sections pack.ini would have: [PackInfo] first, then one
 * section per track, named by its "file". Returns -1 for broken JSON. */
static int parse_pack_json(const char *text, IniSection **sections_out)
{
    JsonValue root;
    const JsonValue *tracks;
    IniSection *sections;
    int count = 0;
    int i;

    *sections_out = NULL;
    if (!parse_json_value(text, &root, 0) || root.type != JSON_OBJECT) {
        json_free(&root);
        return -1;
    }
    tracks = json_array_member(&root, "tracks");

    sections = (IniSection *)calloc((size_t)(1 + (tracks ? tracks->count : 0)), sizeof(IniSection));
    if (!sections) {
        json_free(&root);
        return -1;
    }

    sections[0].name = copy_str("PackInfo");
    copy_json_members(&sections[0], &root, k_pack_info_names, COUNT_OF(k_pack_info_names));
    count = 1;

    for (i = 0; tracks && i < tracks->count; i++) {
        const JsonValue *track = &tracks->items[i];
        const char *file = json_string_member(track, "file");
        if (!file || !*file) continue;
        sections[count].name = copy_str(file);
        copy_json_members(&sections[count], track, k_track_names, COUNT_OF(k_track_names));
        copy_json_loudness(&sections[count], track);
        count++;
    }

    json_free(&root);
    *sections_out = sections;
    return count;
}

/* =========================================================================
 * Packs
 * ========================================================================= */

static void free_track(MusicTrack *track)
{
    free(track->path);
    free(track->key);
    free(track->title);
    free(track->artist);
    free(track->genre);
    free(track->album);
    free(track->album_art);
    free(track->game_logo);
}

static void free_pack(MusicPack *pack)
{
    int i;
    for (i = 0; i < pack->ntracks; i++) free_track(&pack->tracks[i]);
    free(pack->tracks);
    free(pack->folder);
    free(pack->dir);
    free(pack->name);
    free(pack->author);
    free(pack->version);
    free(pack->description);
    memset(pack, 0, sizeof *pack);
}

/* A section's value, or "" (section may be NULL: a song pack.ini doesn't list). */
static const char *value_or_empty(const IniSection *section, const char *key)
{
    const char *value = section ? section_value(section, key) : NULL;
    return value ? value : "";
}

/* Adds `song` as the pack's next track, with the details of its section.
 * Returns 1 if added, 0 if it can't be played or memory ran out. */
static int add_track(MusicLibrary *library, MusicPack *pack, const SongFile *song, const IniSection *section)
{
    MusicTrack *grown;
    MusicTrack *track;
    const char *title;
    char *path;

    if (pack->ntracks >= MAX_TRACKS_PER_PACK) return 0;

    path = concat3(pack->dir, PATH_SEP, song->file_name);
    if (!path) return 0;
    if (song->format == MUSIC_BIK) {
        const char *problem = bik_problem(path);
        if (problem) {
            fprintf(stderr, "[MUSIC] \"%s\": %s %s -- left out\n", pack->name, song->file_name, problem);
            library->skipped++;
            free(path);
            return 0;
        }
    }

    grown = (MusicTrack *)realloc(pack->tracks, sizeof(MusicTrack) * (size_t)(pack->ntracks + 1));
    if (!grown) {
        free(path);
        return 0;
    }
    pack->tracks = grown;
    track = &pack->tracks[pack->ntracks];
    memset(track, 0, sizeof *track);

    title = value_or_empty(section, "track_title");
    if (!*title) title = song->stem;               /* no title: the file's name */

    track->path = path;
    track->key = concat3(pack->folder, "/", song->stem);
    track->title = copy_str(title);
    track->artist = copy_str(value_or_empty(section, "band"));
    track->genre = copy_str(value_or_empty(section, "genre"));
    track->album = copy_str(value_or_empty(section, "album"));
    track->album_art = copy_str(value_or_empty(section, "album_art"));
    track->game_logo = copy_str(value_or_empty(section, "game_logo"));
    track->format = song->format;
    track->listed = (section != NULL);
    track->loudness = (float)atof(value_or_empty(section, "loudness"));

    if (!track->key || !track->title || !track->artist || !track->genre ||
        !track->album || !track->album_art || !track->game_logo) {
        free_track(track);
        return 0;
    }
    pack->ntracks++;
    return 1;
}

static int fill_pack_info(MusicPack *pack, const IniSection *sections, int section_count);

/* Adds one of the game's own songs (`section`, named by its file in
 * jukebox.big) as the pack's next track. Returns 1 if added. */
static int add_game_track(MusicPack *pack, const IniSection *section)
{
    MusicTrack *grown, *track;
    const char *title = value_or_empty(section, "track_title");

    if (pack->ntracks >= MAX_TRACKS_PER_PACK) return 0;
    grown = (MusicTrack *)realloc(pack->tracks, sizeof(MusicTrack) * (size_t)(pack->ntracks + 1));
    if (!grown) return 0;
    pack->tracks = grown;
    track = &pack->tracks[pack->ntracks];
    memset(track, 0, sizeof *track);

    track->path = concat3("data\\audio", "\\", section->name);
    track->key = concat3(pack->folder, "/", section->name);
    track->title = copy_str(*title ? title : section->name);
    track->artist = copy_str(value_or_empty(section, "band"));
    track->genre = copy_str(value_or_empty(section, "genre"));
    track->album = copy_str(value_or_empty(section, "album"));
    track->album_art = copy_str("");
    track->game_logo = copy_str("");
    track->format = MUSIC_GAME_SONG;
    track->listed = 1;
    track->loudness = (float)atof(value_or_empty(section, "loudness"));
    if (!track->path || !track->key || !track->title || !track->artist || !track->genre ||
        !track->album || !track->album_art || !track->game_logo) {
        free_track(track);
        return 0;
    }
    pack->ntracks++;
    return 1;
}

int musicpacks_game_pack(MusicPack *pack, const char *folder, const char *json_text)
{
    IniSection *sections = NULL;
    int count, i;

    memset(pack, 0, sizeof *pack);
    count = parse_pack_json(json_text, &sections);
    if (count < 0) return 0;
    pack->folder = copy_str(folder);
    pack->dir = copy_str("");
    pack->source = "pack.json";
    if (!pack->folder || !pack->dir || !fill_pack_info(pack, sections, count)) {
        free_sections(sections, count);
        free_pack(pack);
        return 0;
    }
    for (i = 0; i < count; i++)
        if (compare_nocase(sections[i].name, "PackInfo") != 0) add_game_track(pack, &sections[i]);
    free_sections(sections, count);
    return pack->ntracks > 0;
}

void musicpacks_free_pack(MusicPack *pack)
{
    free_pack(pack);
}

/* Reads pack.ini, else pack.json. Sets pack->source; returns the section
 * count (0 if there is no description). */
static int read_description(MusicPack *pack, IniSection **sections_out)
{
    char *path;
    char *text;
    int count;

    *sections_out = NULL;
    pack->source = "";

    path = concat3(pack->dir, PATH_SEP, "pack.ini");
    text = path ? read_text_file(path) : NULL;
    free(path);
    if (text) {
        count = parse_ini(text, sections_out);
        free(text);
        pack->source = "pack.ini";
        return count;
    }

    path = concat3(pack->dir, PATH_SEP, "pack.json");
    text = path ? read_text_file(path) : NULL;
    free(path);
    if (text) {
        count = parse_pack_json(text, sections_out);
        free(text);
        if (count < 0) {
            fprintf(stderr, "[MUSIC] %s" PATH_SEP "pack.json isn't valid JSON -- its songs are listed by file name\n",
                    pack->folder);
            return 0;
        }
        pack->source = "pack.json";
        return count;
    }
    return 0;
}

/* Name, author, version and description from [PackInfo] (the name defaults
 * to the folder's). Returns 0 if out of memory. */
static int fill_pack_info(MusicPack *pack, const IniSection *sections, int section_count)
{
    const IniSection *info = NULL;
    const char *name;
    int i;

    for (i = 0; i < section_count; i++) {
        if (compare_nocase(sections[i].name, "PackInfo") == 0) {
            info = &sections[i];
            break;
        }
    }
    name = value_or_empty(info, "Name");
    if (!*name) name = pack->folder;

    pack->name = copy_str(name);
    pack->author = copy_str(value_or_empty(info, "Author"));
    pack->version = copy_str(value_or_empty(info, "Version"));
    pack->description = copy_str(value_or_empty(info, "Description"));
    return pack->name && pack->author && pack->version && pack->description;
}

/* Fills *pack from the folder root\folder. Returns 1 if it is a pack. */
static int load_pack(MusicLibrary *library, const char *root, const char *folder, MusicPack *pack)
{
    SongFile *songs = NULL;
    IniSection *sections = NULL;
    int song_count;
    int section_count;
    int i;

    memset(pack, 0, sizeof *pack);
    pack->folder = copy_str(folder);
    pack->dir = concat3(root, PATH_SEP, folder);
    if (!pack->folder || !pack->dir) {
        free_pack(pack);
        return 0;
    }

    song_count = list_song_files(pack->dir, &songs);
    section_count = read_description(pack, &sections);
    if (!fill_pack_info(pack, sections, section_count)) {
        free_song_files(songs, song_count);
        free_sections(sections, section_count);
        free_pack(pack);
        return 0;
    }

    /* 1. the songs the description lists, in its order */
    for (i = 0; i < section_count; i++) {
        SongFile *song;
        if (compare_nocase(sections[i].name, "PackInfo") == 0) continue;
        song = find_song_file(songs, song_count, sections[i].name);
        if (!song) {
            fprintf(stderr, "[MUSIC] \"%s\": [%s] has no song file (.bik .ogg .mp3 .flac .wav) -- left out\n",
                    pack->name, sections[i].name);
            library->skipped++;
            continue;
        }
        add_track(library, pack, song, &sections[i]);
        mark_song_used(songs, song_count, song);
    }

    /* 2. the songs it doesn't list, by file name */
    for (i = 0; i < song_count; i++) {
        if (songs[i].used) continue;
        add_track(library, pack, &songs[i], NULL);
        mark_song_used(songs, song_count, &songs[i]);
    }

    free_song_files(songs, song_count);
    free_sections(sections, section_count);

    if (pack->ntracks == 0) {
        if (song_count > 0 || section_count > 0)
            fprintf(stderr, "[MUSIC] \"%s\": no song can be played -- not a pack\n", pack->name);
        free_pack(pack);
        return 0;
    }
    return 1;
}

int musicpacks_scan(MusicLibrary *library, const char *root)
{
    FolderEntry *entries;
    int entry_count;
    char **folders;
    int folder_count = 0;
    int i;

    memset(library, 0, sizeof *library);

    /* the pack folders, by name */
    entry_count = list_folder(root, &entries);
    folders = (char **)malloc(sizeof(char *) * (size_t)(entry_count > 0 ? entry_count : 1));
    if (!folders) {
        free_folder_entries(entries, entry_count);
        return 0;
    }
    for (i = 0; i < entry_count; i++) {
        if (!entries[i].is_folder) continue;
        folders[folder_count++] = entries[i].name;
        entries[i].name = NULL;            /* now owned by folders[] */
    }
    free_folder_entries(entries, entry_count);
    qsort(folders, (size_t)folder_count, sizeof(char *), compare_strings_nocase);

    library->packs = (MusicPack *)calloc((size_t)(folder_count > 0 ? folder_count : 1), sizeof(MusicPack));
    for (i = 0; library->packs && i < folder_count && library->npacks < MAX_PACKS; i++) {
        MusicPack *pack = &library->packs[library->npacks];
        if (!load_pack(library, root, folders[i], pack)) continue;
        fprintf(stderr, "[MUSIC] pack \"%s\" (mods" PATH_SEP "music" PATH_SEP "%s, %s): %d song%s\n",
                pack->name, pack->folder, *pack->source ? pack->source : "no pack.ini",
                pack->ntracks, pack->ntracks == 1 ? "" : "s");
        library->npacks++;
    }

    for (i = 0; i < folder_count; i++) free(folders[i]);
    free(folders);
    return library->npacks;
}

FILE *musicpacks_fopen(const char *path)
{
    return open_for_reading(path);
}

char *musicpacks_json_string(const char *json_text, const char *key)
{
    JsonValue root;
    const char *value;
    char *copy = NULL;
    if (!parse_json_value(json_text, &root, 0)) {
        json_free(&root);
        return NULL;
    }
    value = json_string_member(&root, key);
    if (value) copy = copy_str(value);
    json_free(&root);
    return copy;
}

void musicpacks_free(MusicLibrary *library)
{
    int i;
    for (i = 0; i < library->npacks; i++) free_pack(&library->packs[i]);
    free(library->packs);
    memset(library, 0, sizeof *library);
}
