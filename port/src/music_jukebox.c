/*
 * music_jukebox.c -- the game's own songs from data\audio\jukebox.big.
 * See music_jukebox.h for the format.
 */
#include "music_jukebox.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

/* The disc: the mounted disc image (kernel/xbox_xdvdfs.c), else the game's
 * files on disk, found through the D: drive (kernel/kernel_path.c). */
BOOL xdvdfs_is_mounted(void);
BOOL xdvdfs_find(const char *rel_path, uint32_t *out_sector, uint32_t *out_size, uint8_t *out_attrs);
uint32_t xdvdfs_read(uint32_t sector, uint32_t size, uint32_t offset, void *buf, uint32_t len);
BOOL xbox_translate_path(const char *xbox_path, WCHAR *host_path_buf, DWORD buf_size);

#define JUKEBOX_PATH      "data\\audio\\jukebox.big"
#define MAX_SONGS         64
#define MAX_BLOCK_BYTES   (1u << 20)   /* a data block is a few KB; anything this big is broken */
#define READ_AHEAD_BYTES  (256u * 1024u) /* a song is read in pieces this big: a few
                                          * reads of the disc a song, not thousands
                                          * (the game reads its own files from it too) */
#define SAMPLES_PER_FRAME 28
#define EAXA_FRAME_BYTES  15           /* a frame: 1 byte of header, 14 of nibbles */
#define PCM_FRAME_BYTES   61           /* 0xEE, two history samples, 28 samples (16-bit big-endian) */
#define CODEC_EAXA        0x0A

/* ---- The archive ----------------------------------------------------------- */

typedef struct {
    char name[64];
    uint32_t offset, size;             /* within jukebox.big */
} BigEntry;

static struct {
    int loaded;
    int on_disc_image;                 /* read through xdvdfs */
    uint32_t sector, size;             /* jukebox.big in the disc image */
    WCHAR path[MAX_PATH];              /* or this file */
    BigEntry entries[MAX_SONGS];
    int count;
} s_big;

/* Reads `len` bytes at `offset` of jukebox.big; `file` is the song's own
 * handle when the game is not a disc image. 1 if all were read. */
static int big_read(FILE *file, uint32_t offset, void *out, uint32_t len)
{
    if (s_big.on_disc_image)
        return xdvdfs_read(s_big.sector, s_big.size, offset, out, len) == len;
    if (!file || fseek(file, (long)offset, SEEK_SET) != 0) return 0;
    return fread(out, 1, len, file) == len;
}

static uint32_t big_endian32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t little_endian32(const uint8_t *p)
{
    return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
}

int music_jukebox_load(void)
{
    uint8_t header[16], *directory = NULL;
    uint32_t count, directory_size, at, i;
    FILE *file = NULL;
    uint8_t attrs;

    if (s_big.loaded) return s_big.count;
    s_big.loaded = 1;

    if (xdvdfs_is_mounted()) {
        if (!xdvdfs_find(JUKEBOX_PATH, &s_big.sector, &s_big.size, &attrs)) {
            fprintf(stderr, "[MUSIC] the disc image has no %s: the game's songs can't be played here\n", JUKEBOX_PATH);
            return 0;
        }
        s_big.on_disc_image = 1;
    } else {
        if (!xbox_translate_path("D:\\" JUKEBOX_PATH, s_big.path, MAX_PATH) ||
            !(file = _wfopen(s_big.path, L"rb"))) {
            fprintf(stderr, "[MUSIC] no %s: the game's songs can't be played here\n", JUKEBOX_PATH);
            return 0;
        }
    }

    if (!big_read(file, 0, header, sizeof header) || memcmp(header, "BIGF", 4) != 0) goto broken;
    count = big_endian32(header + 8);
    directory_size = big_endian32(header + 12);
    if (count == 0 || directory_size < 16 || directory_size > 65536) goto broken;
    directory = (uint8_t *)malloc(directory_size);
    if (!directory || !big_read(file, 0, directory, directory_size)) goto broken;

    at = 16;
    for (i = 0; i < count && s_big.count < MAX_SONGS; i++) {
        BigEntry *entry = &s_big.entries[s_big.count];
        size_t n = 0;
        if (at + 8 >= directory_size) break;
        entry->offset = big_endian32(directory + at);
        entry->size = big_endian32(directory + at + 4);
        at += 8;
        while (at < directory_size && directory[at] && n < sizeof entry->name - 1) entry->name[n++] = (char)directory[at++];
        entry->name[n] = 0;
        while (at < directory_size && directory[at]) at++;   /* a name too long for us: skipped */
        at++;
        s_big.count++;
    }
    free(directory);
    if (file) fclose(file);
    fprintf(stderr, "[MUSIC] %s: %d of the game's songs (%s)\n", JUKEBOX_PATH, s_big.count,
            s_big.on_disc_image ? "disc image" : "game files");
    return s_big.count;

broken:
    free(directory);
    if (file) fclose(file);
    s_big.count = 0;
    fprintf(stderr, "[MUSIC] %s isn't an EA BIG archive: the game's songs can't be played here\n", JUKEBOX_PATH);
    return 0;
}

/* ---- A song ---------------------------------------------------------------- */

struct JukeboxSong {
    FILE *file;                        /* jukebox.big, when not read from the disc image */
    uint8_t *ahead;                    /* READ_AHEAD_BYTES of jukebox.big from ahead_start */
    uint32_t ahead_start, ahead_bytes;
    uint32_t start, end;               /* the song within jukebox.big */
    uint32_t next_block;               /* where the next block starts */
    int channels, sample_rate;
    int history1[2], history2[2];      /* the decoder's last two samples, per channel */
    uint8_t *block;                    /* the block being read */
    float *samples;                    /* its samples, interleaved */
    int block_frames, block_used;      /* frames in it, frames already given out */
    int ended;
};

/* Reads `len` bytes of the song at `offset` (of jukebox.big) through its
 * read-ahead piece. 1 if all were read. */
static int song_read(JukeboxSong *song, uint32_t offset, void *out, uint32_t len)
{
    if (len > READ_AHEAD_BYTES) return big_read(song->file, offset, out, len);
    if (offset < song->ahead_start || offset + len > song->ahead_start + song->ahead_bytes) {
        uint32_t want = song->end - offset;
        if (offset >= song->end) return 0;
        if (want > READ_AHEAD_BYTES) want = READ_AHEAD_BYTES;
        if (want < len || !big_read(song->file, offset, song->ahead, want)) {
            song->ahead_bytes = 0;
            return 0;
        }
        song->ahead_start = offset;
        song->ahead_bytes = want;
    }
    memcpy(out, song->ahead + (offset - song->ahead_start), len);
    return 1;
}

/* EA-XA's two prediction coefficients per filter (x 1/256). */
static const int k_coef1[4] = { 0, 240, 460, 392 };
static const int k_coef2[4] = { 0, 0, -208, -220 };

static int clamp16(int v)
{
    return v < -32768 ? -32768 : v > 32767 ? 32767 : v;
}

/* Decodes one channel of an SCDl block: `count` samples from `data` (`size`
 * bytes) into out[0], out[step], ... The channel's run starts with the
 * decoder's two history samples (16-bit little-endian), then the frames.
 * Returns 0 if the data runs out. */
static int decode_channel(JukeboxSong *song, int channel, const uint8_t *data, uint32_t size,
                          int count, float *out, int step)
{
    int *h1 = &song->history1[channel], *h2 = &song->history2[channel];
    uint32_t at = 4;
    int done = 0, i;

    if (size < 4) return 0;
    *h1 = (int16_t)(data[0] | data[1] << 8);
    *h2 = (int16_t)(data[2] | data[3] << 8);

    while (done < count) {
        int in_frame = count - done < SAMPLES_PER_FRAME ? count - done : SAMPLES_PER_FRAME;
        if (at >= size) return 0;
        if (data[at] == 0xEE) {                        /* plain samples */
            if (at + PCM_FRAME_BYTES > size) return 0;
            for (i = 0; i < in_frame; i++) {
                int s = (int16_t)(data[at + 5 + 2 * i] << 8 | data[at + 6 + 2 * i]);
                out[(size_t)(done + i) * (size_t)step] = (float)s / 32768.0f;
                *h2 = *h1;
                *h1 = s;
            }
            at += PCM_FRAME_BYTES;
        } else {                                       /* EA-XA: 28 four-bit samples */
            int filter = (data[at] >> 4) & 3, shift = (data[at] & 0x0F) + 8;
            if (at + EAXA_FRAME_BYTES > size) return 0;
            for (i = 0; i < in_frame; i++) {
                uint8_t byte = data[at + 1 + i / 2];
                int nibble = (i & 1) ? (byte & 0x0F) : (byte >> 4);
                int32_t s = (int32_t)((uint32_t)nibble << 28) >> shift;   /* signed, scaled */
                s = (s + k_coef1[filter] * *h1 + k_coef2[filter] * *h2 + 0x80) >> 8;
                s = clamp16(s);
                out[(size_t)(done + i) * (size_t)step] = (float)s / 32768.0f;
                *h2 = *h1;
                *h1 = s;
            }
            at += EAXA_FRAME_BYTES;
        }
        done += in_frame;
    }
    return 1;
}

/* Reads blocks until one with audio is decoded. 0 at the end of the song. */
static int next_audio_block(JukeboxSong *song)
{
    while (!song->ended && song->next_block + 8 <= song->end) {
        uint8_t head[8];
        uint32_t size, samples, c;

        if (!song_read(song, song->next_block, head, 8)) break;
        size = little_endian32(head + 4);
        if (size < 8 || size > MAX_BLOCK_BYTES || song->next_block + size > song->end) break;
        if (memcmp(head, "SCEl", 4) == 0) break;
        if (memcmp(head, "SCDl", 4) != 0) {            /* SCCl and anything else: skipped */
            song->next_block += size;
            continue;
        }

        free(song->block);
        song->block = (uint8_t *)malloc(size);
        if (!song->block || !song_read(song, song->next_block, song->block, size)) break;
        song->next_block += size;

        samples = little_endian32(song->block + 8);
        if (12 + 4u * (uint32_t)song->channels > size || samples == 0 || samples > size * 2) continue;
        free(song->samples);
        song->samples = (float *)calloc((size_t)samples * (size_t)song->channels, sizeof(float));
        if (!song->samples) break;
        for (c = 0; c < (uint32_t)song->channels; c++) {
            uint32_t data = 12 + 4u * (uint32_t)song->channels + little_endian32(song->block + 12 + 4 * c);
            if (data >= size) break;
            decode_channel(song, (int)c, song->block + data, size - data, (int)samples,
                           song->samples + c, song->channels);
        }
        song->block_frames = (int)samples;
        song->block_used = 0;
        return 1;
    }
    song->ended = 1;
    return 0;
}

/* Reads the SCHl header: channels, sample rate, codec. 1 if playable. */
static int read_header(JukeboxSong *song, const char *name)
{
    uint8_t head[8], *body;
    uint32_t size, at = 4;
    int codec = -1;

    if (!song_read(song, song->start, head, 8) || memcmp(head, "SCHl", 4) != 0) {
        fprintf(stderr, "[MUSIC] %s: not an EA stream\n", name);
        return 0;
    }
    size = little_endian32(head + 4);
    if (size < 12 || size > 4096) return 0;
    body = (uint8_t *)malloc(size);
    if (!body || !song_read(song, song->start, body, size)) {
        free(body);
        return 0;
    }
    song->channels = 1;
    song->sample_rate = 22050;
    at = 8 + 4;                                         /* after the block head and "PT", platform */
    while (at < size) {
        uint8_t tag = body[at++];
        uint32_t length, value = 0;
        if (tag == 0xFF) break;
        if (tag >= 0xFC) continue;                      /* a section mark */
        if (at >= size) break;
        length = body[at++];
        if (at + length > size) break;
        while (length--) value = value << 8 | body[at++];
        if (tag == 0x82) song->channels = (int)value;
        else if (tag == 0x84) song->sample_rate = (int)value;
        else if (tag == 0xA0) codec = (int)value;
    }
    free(body);
    song->next_block = song->start + size;
    if (codec != CODEC_EAXA || song->channels < 1 || song->channels > 2) {
        fprintf(stderr, "[MUSIC] %s: codec %d, %d channels can't be played\n", name, codec, song->channels);
        return 0;
    }
    return 1;
}

JukeboxSong *music_jukebox_open(const char *name)
{
    JukeboxSong *song;
    int i;

    for (i = 0; i < s_big.count; i++)
        if (_stricmp(s_big.entries[i].name, name) == 0) break;
    if (i == s_big.count) {
        fprintf(stderr, "[MUSIC] %s isn't in %s\n", name, JUKEBOX_PATH);
        return NULL;
    }
    song = (JukeboxSong *)calloc(1, sizeof *song);
    if (!song) return NULL;
    song->start = s_big.entries[i].offset;
    song->end = s_big.entries[i].offset + s_big.entries[i].size;
    song->ahead = (uint8_t *)malloc(READ_AHEAD_BYTES);
    if (!song->ahead) {
        free(song);
        return NULL;
    }
    if (!s_big.on_disc_image && !(song->file = _wfopen(s_big.path, L"rb"))) {
        music_jukebox_close(song);
        return NULL;
    }
    if (!read_header(song, name)) {
        music_jukebox_close(song);
        return NULL;
    }
    return song;
}

int music_jukebox_sample_rate(const JukeboxSong *song) { return song->sample_rate; }
int music_jukebox_channels(const JukeboxSong *song) { return song->channels; }

int music_jukebox_read(JukeboxSong *song, float *out, int frames)
{
    int done = 0;
    while (done < frames) {
        int n;
        if (song->block_used >= song->block_frames && !next_audio_block(song)) break;
        n = song->block_frames - song->block_used;
        if (n > frames - done) n = frames - done;
        memcpy(out + (size_t)done * (size_t)song->channels,
               song->samples + (size_t)song->block_used * (size_t)song->channels,
               sizeof(float) * (size_t)n * (size_t)song->channels);
        song->block_used += n;
        done += n;
    }
    return done;
}

void music_jukebox_close(JukeboxSong *song)
{
    if (!song) return;
    if (song->file) fclose(song->file);
    free(song->ahead);
    free(song->block);
    free(song->samples);
    free(song);
}
