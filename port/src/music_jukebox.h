/* music_jukebox -- the game's own songs, read straight from the disc's
 * data\audio\jukebox.big (the songs the game's jukebox plays), for the
 * Jukebox Editor's preview and for custom playlists that mix them in.
 *
 * jukebox.big is an EA "BIGF" archive: a big-endian directory of
 * {offset, size, name} ("data\audio\adamsrevenge"), then the files. Each
 * file is an EA SCHl stream: blocks of {4-letter id, little-endian size}:
 *   SCHl  the header: "PT", the platform, then tags {id, length, big-endian
 *         value}: 0x82 channels, 0x84 sample rate, 0x85 samples, 0xA0 codec
 *         (0x0A: EA-XA); 0xFC..0xFE mark sections, 0xFF ends it
 *   SCCl  the number of data blocks (skipped)
 *   SCDl  audio: {samples, one offset per channel}, then each channel's
 *         run: its two history samples (16-bit little-endian), then EA-XA
 *         v2 frames (15 bytes for 28 samples; 0xEE starts a frame of plain
 *         16-bit samples instead)
 *   SCEl  the end
 * Checked against the Xbox SSX Tricky (USA) disc: 21 songs, stereo EA-XA.
 *
 * The disc is read through the mounted disc image (xdvdfs) or, for an
 * extracted game, the file itself. Thread safe: each song has its own
 * reader; the directory is read once, by music_jukebox_load(). */
#ifndef MUSIC_JUKEBOX_H
#define MUSIC_JUKEBOX_H

typedef struct JukeboxSong JukeboxSong;

/* Reads jukebox.big's directory (call once, before any song is opened).
 * Returns the number of songs in it, 0 if there is no jukebox.big. */
int music_jukebox_load(void);

/* Opens a song by its name in jukebox.big ("data\audio\adamsrevenge"),
 * NULL if it isn't there or can't be played (the reason is logged). */
JukeboxSong *music_jukebox_open(const char *name);
int  music_jukebox_sample_rate(const JukeboxSong *song);
int  music_jukebox_channels(const JukeboxSong *song);
/* Up to `frames` frames, interleaved in the song's channel count, as
 * floats; 0 at the end of the song. */
int  music_jukebox_read(JukeboxSong *song, float *out, int frames);
void music_jukebox_close(JukeboxSong *song);

#endif
