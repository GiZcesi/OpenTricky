/*
 * music_decoder.h -- one way to read every kind of song a music pack can hold.
 *
 * A pack's songs can be .bik (bink_audio.h), .ogg (stb_vorbis), .mp3
 * (dr_mp3), .flac (dr_flac) or .wav (dr_wav). Whatever the file, a decoder
 * hands back float stereo frames at the song's own sample rate: mono is
 * copied to both sides, and songs with more than two channels keep their
 * front left and right.
 *
 *   MusicDecoder *song = music_decoder_open(path, format);
 *   while ((frames = music_decoder_read(song, stereo, 1024)) > 0) ...
 *   music_decoder_close(song);
 */
#ifndef MUSIC_DECODER_H
#define MUSIC_DECODER_H

#include "musicpacks.h"   /* MusicFormat */

typedef struct MusicDecoder MusicDecoder;

/* Opens a song (path in UTF-8). NULL if it can't be opened or decoded; the
 * reason goes to the log. */
MusicDecoder *music_decoder_open(const char *path, MusicFormat format);

int  music_decoder_sample_rate(const MusicDecoder *song);

/* Reads up to `frames` stereo frames into `stereo` (2 floats a frame).
 * Returns the frames read: 0 at the end of the song, -1 on a read error. */
int  music_decoder_read(MusicDecoder *song, float *stereo, int frames);

void music_decoder_close(MusicDecoder *song);

#endif
