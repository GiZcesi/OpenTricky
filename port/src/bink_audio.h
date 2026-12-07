/* bink_audio -- a self-contained decoder for the audio of Bink 1 (.bik) files,
 * as used by music packs (Rethawed-style: a dummy video and one audio track).
 *
 * Container: Bink 1 ("BIK" + revision letter). Audio: both Bink codecs, DCT
 * and RDFT, mono or stereo, revision 'b' included.
 *
 * Derived from FFmpeg's libavformat/bink.c and libavcodec/binkaudio.c
 * (LGPL 2.1 or later), used here under the GPL version 3 of OpenTricky.
 *
 * Plain C99, no dependencies beyond the C library. */
#ifndef BINK_AUDIO_H
#define BINK_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Where the file's bytes come from: read returns the bytes read (fewer at the
 * end), seek returns 0 on success. */
typedef struct BinkIO {
    size_t (*read)(void *user, void *buf, size_t n);
    int    (*seek)(void *user, uint64_t pos);
    void   *user;
} BinkIO;

typedef struct BinkAudio BinkAudio;

enum {
    BINK_OK = 0,
    BINK_ERR_IO = -1,        /* read / seek failed or the file is cut short */
    BINK_ERR_FORMAT = -2,    /* not a Bink 1 file, or a damaged header */
    BINK_ERR_NO_AUDIO = -3,  /* no such audio track */
    BINK_ERR_MEMORY = -4
};

/* Opens audio track `track` (0 = the first). The BinkIO is copied; its user
 * pointer must stay valid until bink_audio_close. */
int  bink_audio_open(BinkAudio **out, const BinkIO *io, int track);
void bink_audio_close(BinkAudio *b);

int      bink_audio_sample_rate(const BinkAudio *b);
int      bink_audio_channels(const BinkAudio *b);     /* 1 or 2 */
int      bink_audio_uses_dct(const BinkAudio *b);     /* 1 DCT, 0 RDFT */

/* Decodes up to `frames` sample frames, interleaved floats (about -1..1).
 * Returns the number written: less than asked only at the end (0 = the end),
 * negative on an I/O error. */
int  bink_audio_read(BinkAudio *b, float *out, int frames);

/* Back to the start of the song. */
int  bink_audio_rewind(BinkAudio *b);

/* Convenience for stdio: a BinkIO over a FILE* (it is not closed). */
#include <stdio.h>
void bink_io_from_stdio(BinkIO *io, FILE *f);

#ifdef __cplusplus
}
#endif
#endif
