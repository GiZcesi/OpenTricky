/*
 * music_decoder.c -- one way to read every kind of song a music pack can
 * hold. See music_decoder.h.
 *
 * The decoders themselves are small public-domain libraries kept as they
 * were released, in third_party/ (compiled in music_decoder_libs.c):
 *   .ogg  stb_vorbis   (Sean Barrett)
 *   .mp3  dr_mp3       (David Reid)
 *   .flac dr_flac      (David Reid)
 *   .wav  dr_wav       (David Reid)
 * and .bik is our own bink_audio.c; the game's own songs (MUSIC_GAME_SONG)
 * come from jukebox.big through music_jukebox.c. Each is used the same way here: open
 * the file, read float frames in the song's own channel count, then turn
 * them into stereo.
 */
#include "music_decoder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bink_audio.h"
#include "music_jukebox.h"
#include "third_party/dr_mp3.h"
#include "third_party/dr_flac.h"
#include "third_party/dr_wav.h"

/* stb_vorbis is one .c file: this takes only its declarations. */
#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.c"

#define READ_CHUNK_FRAMES 1024   /* frames read from a decoder at a time */

struct MusicDecoder {
    MusicFormat format;
    FILE *file;
    int sample_rate;
    int channels;               /* in the file */

    /* one of these, by format */
    BinkIO bink_io;
    BinkAudio *bink;
    stb_vorbis *vorbis;
    drmp3 mp3;
    drflac *flac;
    drwav wav;
    JukeboxSong *jukebox;

    float *buffer;              /* READ_CHUNK_FRAMES frames in the file's channel count */
};

/* =========================================================================
 * The file, for the dr_libs (they read through callbacks)
 * ========================================================================= */

static size_t file_read(void *user, void *out, size_t bytes)
{
    return fread(out, 1, bytes, (FILE *)user);
}

/* The three libraries use the same order: 0 from the start, 1 from here, 2 from the end. */
static int file_seek(void *user, int offset, int origin)
{
    int whence = origin == 0 ? SEEK_SET : origin == 1 ? SEEK_CUR : SEEK_END;
    return fseek((FILE *)user, offset, whence) == 0;
}

static int file_tell(void *user, long long *cursor)
{
    long position = ftell((FILE *)user);
    if (position < 0) return 0;
    *cursor = position;
    return 1;
}

/* Each library names the same callbacks with its own types. */
static drmp3_bool32 mp3_seek(void *user, int offset, drmp3_seek_origin origin)
{
    return (drmp3_bool32)file_seek(user, offset, (int)origin);
}
static drflac_bool32 flac_seek(void *user, int offset, drflac_seek_origin origin)
{
    return (drflac_bool32)file_seek(user, offset, (int)origin);
}
static drwav_bool32 wav_seek(void *user, int offset, drwav_seek_origin origin)
{
    return (drwav_bool32)file_seek(user, offset, (int)origin);
}
static drmp3_bool32 mp3_tell(void *user, drmp3_int64 *cursor)
{
    long long position = 0;
    int ok = file_tell(user, &position);
    *cursor = position;
    return (drmp3_bool32)ok;
}
static drflac_bool32 flac_tell(void *user, drflac_int64 *cursor)
{
    long long position = 0;
    int ok = file_tell(user, &position);
    *cursor = position;
    return (drflac_bool32)ok;
}
static drwav_bool32 wav_tell(void *user, drwav_int64 *cursor)
{
    long long position = 0;
    int ok = file_tell(user, &position);
    *cursor = position;
    return (drwav_bool32)ok;
}

/* =========================================================================
 * Opening
 * ========================================================================= */

/* Opens the decoder for the format; sets sample_rate and channels. */
static int open_by_format(MusicDecoder *song, const char *path)
{
    switch (song->format) {
    case MUSIC_BIK:
        bink_io_from_stdio(&song->bink_io, song->file);
        if (bink_audio_open(&song->bink, &song->bink_io, 0) != BINK_OK) return 0;
        song->sample_rate = bink_audio_sample_rate(song->bink);
        song->channels = bink_audio_channels(song->bink);
        return 1;

    case MUSIC_OGG: {
        stb_vorbis_info info;
        int error = 0;
        song->vorbis = stb_vorbis_open_file(song->file, 0, &error, NULL);
        if (!song->vorbis) {
            fprintf(stderr, "[MUSIC] %s: not an Ogg Vorbis song (error %d)\n", path, error);
            return 0;
        }
        info = stb_vorbis_get_info(song->vorbis);
        song->sample_rate = (int)info.sample_rate;
        song->channels = info.channels;
        return 1;
    }

    case MUSIC_MP3:
        if (!drmp3_init(&song->mp3, file_read, mp3_seek, mp3_tell, NULL, song->file, NULL)) return 0;
        song->sample_rate = (int)song->mp3.sampleRate;
        song->channels = (int)song->mp3.channels;
        return 1;

    case MUSIC_FLAC:
        song->flac = drflac_open(file_read, flac_seek, flac_tell, song->file, NULL);
        if (!song->flac) return 0;
        song->sample_rate = (int)song->flac->sampleRate;
        song->channels = (int)song->flac->channels;
        return 1;

    case MUSIC_WAV:
        if (!drwav_init(&song->wav, file_read, wav_seek, wav_tell, song->file, NULL)) return 0;
        song->sample_rate = (int)song->wav.sampleRate;
        song->channels = (int)song->wav.channels;
        return 1;

    default:
        return 0;
    }
}

MusicDecoder *music_decoder_open(const char *path, MusicFormat format)
{
    MusicDecoder *song = (MusicDecoder *)calloc(1, sizeof *song);
    if (!song) return NULL;
    song->format = format;

    if (format == MUSIC_GAME_SONG) {               /* not a file: a song in jukebox.big */
        song->jukebox = music_jukebox_open(path);
        if (!song->jukebox) {
            free(song);
            return NULL;
        }
        song->sample_rate = music_jukebox_sample_rate(song->jukebox);
        song->channels = music_jukebox_channels(song->jukebox);
    } else {
        song->file = musicpacks_fopen(path);
        if (!song->file) {
            fprintf(stderr, "[MUSIC] %s: the file can't be opened\n", path);
            free(song);
            return NULL;
        }
    }
    if (format != MUSIC_GAME_SONG && !open_by_format(song, path)) {
        fprintf(stderr, "[MUSIC] %s: not a playable .%s song\n", path, musicpacks_format_name(format));
        music_decoder_close(song);
        return NULL;
    }
    if (song->sample_rate < 8000 || song->sample_rate > 192000 || song->channels < 1 || song->channels > 8) {
        fprintf(stderr, "[MUSIC] %s: %d Hz, %d channels can't be played\n", path, song->sample_rate, song->channels);
        music_decoder_close(song);
        return NULL;
    }
    song->buffer = (float *)malloc(sizeof(float) * READ_CHUNK_FRAMES * (size_t)song->channels);
    if (!song->buffer) {
        music_decoder_close(song);
        return NULL;
    }
    return song;
}

int music_decoder_sample_rate(const MusicDecoder *song)
{
    return song->sample_rate;
}

/* =========================================================================
 * Reading
 * ========================================================================= */

/* Up to `frames` frames in the file's own channel count into song->buffer. */
static int read_raw(MusicDecoder *song, int frames)
{
    switch (song->format) {
    case MUSIC_BIK:  return bink_audio_read(song->bink, song->buffer, frames);
    case MUSIC_OGG:  return stb_vorbis_get_samples_float_interleaved(song->vorbis, song->channels,
                                                                    song->buffer, frames * song->channels);
    case MUSIC_MP3:  return (int)drmp3_read_pcm_frames_f32(&song->mp3, (drmp3_uint64)frames, song->buffer);
    case MUSIC_FLAC: return (int)drflac_read_pcm_frames_f32(song->flac, (drflac_uint64)frames, song->buffer);
    case MUSIC_WAV:  return (int)drwav_read_pcm_frames_f32(&song->wav, (drwav_uint64)frames, song->buffer);
    case MUSIC_GAME_SONG: return music_jukebox_read(song->jukebox, song->buffer, frames);
    default:         return -1;
    }
}

int music_decoder_read(MusicDecoder *song, float *stereo, int frames)
{
    int done = 0;
    while (done < frames) {
        int want = frames - done, got, i;
        if (want > READ_CHUNK_FRAMES) want = READ_CHUNK_FRAMES;
        got = read_raw(song, want);
        if (got < 0) return done > 0 ? done : -1;
        if (got == 0) break;                          /* the end of the song */

        for (i = 0; i < got; i++) {
            const float *in = song->buffer + (size_t)i * (size_t)song->channels;
            float *out = stereo + 2 * (size_t)(done + i);
            if (song->channels == 1) {                /* mono: the same on both sides */
                out[0] = in[0];
                out[1] = in[0];
            } else {                                  /* stereo, or the front pair of more */
                out[0] = in[0];
                out[1] = in[1];
            }
        }
        done += got;
    }
    return done;
}

void music_decoder_close(MusicDecoder *song)
{
    if (!song) return;
    if (song->bink) bink_audio_close(song->bink);
    if (song->vorbis) stb_vorbis_close(song->vorbis);
    if (song->format == MUSIC_MP3 && song->mp3.onRead) drmp3_uninit(&song->mp3);
    if (song->flac) drflac_close(song->flac);
    if (song->format == MUSIC_WAV && song->wav.onRead) drwav_uninit(&song->wav);
    if (song->jukebox) music_jukebox_close(song->jukebox);
    if (song->file) fclose(song->file);
    free(song->buffer);
    free(song);
}
