/* bink_audio -- see bink_audio.h.
 *
 * Derived from FFmpeg's libavformat/bink.c and libavcodec/binkaudio.c
 * (LGPL 2.1 or later), used here under the GPL version 3 of OpenTricky. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L   /* fseeko */
#endif
#include "bink_audio.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define MAX_CHANNELS   2
#define MAX_FRAME_LEN  4096          /* 2048, doubled for interleaved RDFT stereo */
#define MAX_TRACKS     256

#define AUD_16BITS 0x4000
#define AUD_STEREO 0x2000
#define AUD_USEDCT 0x1000

/* ---- header ------------------------------------------------------------ */

static uint32_t rl32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t rl16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

/* ---- bits (little-endian order, as Bink writes them) ------------------- */

typedef struct {
    const uint8_t *buf;
    size_t size_bits;
    size_t pos;
} Bits;

static unsigned get_bit(Bits *g)
{
    unsigned v = 0;
    if (g->pos < g->size_bits)
        v = (g->buf[g->pos >> 3] >> (g->pos & 7)) & 1;
    g->pos++;
    return v;
}

static uint32_t get_bits(Bits *g, int n)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < n; i++)
        v |= (uint32_t)get_bit(g) << i;
    return v;
}

static long bits_left(const Bits *g) { return (long)g->size_bits - (long)g->pos; }

/* ---- transforms (complex FFT underneath) ------------------------------- */

typedef struct { float re, im; } Cpx;

typedef struct {
    int n;          /* points */
    int log2n;
    Cpx *tw;        /* e^{+2 pi i k / n}, k < n/2 */
    int *rev;
} Fft;

static int fft_init(Fft *f, int log2n)
{
    int i, n = 1 << log2n;
    f->n = n;
    f->log2n = log2n;
    f->tw = (Cpx *)malloc(sizeof(Cpx) * (n / 2));
    f->rev = (int *)malloc(sizeof(int) * n);
    if (!f->tw || !f->rev) return -1;
    for (i = 0; i < n / 2; i++) {
        double a = 2.0 * M_PI * i / n;
        f->tw[i].re = (float)cos(a);
        f->tw[i].im = (float)sin(a);
    }
    for (i = 0; i < n; i++) {
        int r = 0, b;
        for (b = 0; b < log2n; b++)
            if (i & (1 << b)) r |= 1 << (log2n - 1 - b);
        f->rev[i] = r;
    }
    return 0;
}

static void fft_free(Fft *f) { free(f->tw); free(f->rev); f->tw = NULL; f->rev = NULL; }

/* In place, unnormalised, exponent sign + (an inverse DFT without the 1/n). */
static void fft_inverse(const Fft *f, Cpx *x)
{
    int n = f->n, i, len;
    for (i = 0; i < n; i++) {
        int r = f->rev[i];
        if (r > i) { Cpx t = x[i]; x[i] = x[r]; x[r] = t; }
    }
    for (len = 2; len <= n; len <<= 1) {
        int half = len >> 1, step = n / len, s, k;
        for (s = 0; s < n; s += len) {
            for (k = 0; k < half; k++) {
                Cpx w = f->tw[k * step];
                Cpx *a = &x[s + k], *b = &x[s + k + half];
                float tr = b->re * w.re - b->im * w.im;
                float ti = b->re * w.im + b->im * w.re;
                b->re = a->re - tr; b->im = a->im - ti;
                a->re += tr;        a->im += ti;
            }
        }
    }
}

/* ---- the decoder ------------------------------------------------------- */

struct BinkAudio {
    BinkIO io;

    /* container */
    uint32_t num_frames;
    uint32_t *frame_pos;       /* num_frames + 1 entries, the last is the file's end */
    uint32_t max_frame_size;
    int num_tracks;
    int track;
    uint8_t *frame_buf;

    /* stream */
    int sample_rate;
    int channels;              /* the file's */
    int use_dct;
    int version_b;

    /* codec */
    int dec_channels;          /* 1 for RDFT (interleaved), else channels */
    int frame_len;
    int frame_len_bits;
    int overlap_len;
    int block_size;
    int num_bands;
    unsigned bands[26];
    float root;
    float quant_table[96];
    int first;
    float previous[MAX_CHANNELS][MAX_FRAME_LEN / 16];
    float coeffs[MAX_CHANNELS][MAX_FRAME_LEN];
    Fft fft;
    Cpx *work;
    Cpx *dct_twiddle;          /* e^{i pi n / (2N)}, n < N (DCT) */

    /* position */
    uint32_t next_frame;       /* the next container frame to read */
    uint8_t *packet;           /* the current audio packet */
    size_t packet_size, packet_cap;
    Bits bits;
    int in_packet;

    /* decoded samples waiting to be handed out (interleaved) */
    float pending[MAX_FRAME_LEN * MAX_CHANNELS];
    int pending_frames, pending_pos;

    int eof;
};

static const uint16_t wma_critical_freqs[25] = {
    100, 200, 300, 400, 510, 630, 770, 920, 1080, 1270, 1480, 1720, 2000, 2320,
    2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000, 15500, 24500,
};

static const uint8_t rle_length_tab[16] = {
    2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 32, 64
};

static int codec_init(BinkAudio *b)
{
    int sample_rate = b->sample_rate, sample_rate_half, i, frame_len_bits;

    if (sample_rate < 22050)      frame_len_bits = 9;
    else if (sample_rate < 44100) frame_len_bits = 10;
    else                          frame_len_bits = 11;

    if (b->channels < 1 || b->channels > MAX_CHANNELS) return BINK_ERR_FORMAT;

    if (!b->use_dct) {
        /* the RDFT variant's audio is already interleaved */
        sample_rate *= b->channels;
        b->dec_channels = 1;
        if (!b->version_b)
            frame_len_bits += (b->channels == 2) ? 1 : 0;
    } else {
        b->dec_channels = b->channels;
    }

    b->frame_len_bits = frame_len_bits;
    b->frame_len   = 1 << frame_len_bits;
    b->overlap_len = b->frame_len / 16;
    b->block_size  = (b->frame_len - b->overlap_len) * b->dec_channels;
    sample_rate_half = (sample_rate + 1) / 2;
    if (!b->use_dct)
        b->root = (float)(2.0 / (sqrt((double)b->frame_len) * 32768.0));
    else
        b->root = (float)(b->frame_len / (sqrt((double)b->frame_len) * 32768.0));
    for (i = 0; i < 96; i++)
        /* the constant is 0.066399999 / log10(e) */
        b->quant_table[i] = expf(i * 0.15289164787221953823f) * b->root;

    for (b->num_bands = 1; b->num_bands < 25; b->num_bands++)
        if (sample_rate_half <= wma_critical_freqs[b->num_bands - 1])
            break;

    b->bands[0] = 2;
    for (i = 1; i < b->num_bands; i++)
        b->bands[i] = (unsigned)((wma_critical_freqs[i - 1] * b->frame_len / sample_rate_half) & ~1);
    b->bands[b->num_bands] = (unsigned)b->frame_len;

    b->first = 1;

    /* DCT-III of N points through a 2N-point complex transform; the RDFT's
     * inverse through an N-point one. */
    if (b->use_dct) {
        if (fft_init(&b->fft, frame_len_bits + 1)) return BINK_ERR_MEMORY;
        b->work = (Cpx *)malloc(sizeof(Cpx) * 2 * b->frame_len);
        b->dct_twiddle = (Cpx *)malloc(sizeof(Cpx) * b->frame_len);
        if (!b->work || !b->dct_twiddle) return BINK_ERR_MEMORY;
        for (i = 0; i < b->frame_len; i++) {
            double a = M_PI * i / (2.0 * b->frame_len);
            b->dct_twiddle[i].re = (float)cos(a);
            b->dct_twiddle[i].im = (float)sin(a);
        }
    } else {
        if (fft_init(&b->fft, frame_len_bits)) return BINK_ERR_MEMORY;
        b->work = (Cpx *)malloc(sizeof(Cpx) * b->frame_len);
        if (!b->work) return BINK_ERR_MEMORY;
    }
    return BINK_OK;
}

/* FFmpeg's DCT_III: X[k] = x[0]/2 + sum_{n>=1} x[n] cos(pi n (k + 1/2) / N),
 * times 2/N, as FFmpeg's (checked against its decoder). */
static void dct_iii(BinkAudio *b, float *data)
{
    int n = b->frame_len, i;
    Cpx *w = b->work;
    w[0].re = data[0] * 0.5f; w[0].im = 0.0f;
    for (i = 1; i < n; i++) {
        w[i].re = data[i] * b->dct_twiddle[i].re;
        w[i].im = data[i] * b->dct_twiddle[i].im;
    }
    for (i = n; i < 2 * n; i++) { w[i].re = 0.0f; w[i].im = 0.0f; }
    fft_inverse(&b->fft, w);
    {
        const float scale = 2.0f / (float)n;   /* FFmpeg's DCT_III normalisation */
        for (i = 0; i < n; i++)
            data[i] = w[i].re * scale;
    }
}

/* FFmpeg's DFT_C2R: data[0] = X[0], data[1] = X[N/2], then re / im pairs. */
static void rdft_c2r(BinkAudio *b, float *data)
{
    int n = b->frame_len, k;
    Cpx *w = b->work;
    w[0].re = data[0]; w[0].im = 0.0f;
    w[n / 2].re = data[1]; w[n / 2].im = 0.0f;
    for (k = 1; k < n / 2; k++) {
        w[k].re = data[2 * k];
        w[k].im = -data[2 * k + 1];
        w[n - k].re = w[k].re;
        w[n - k].im = -w[k].im;
    }
    fft_inverse(&b->fft, w);
    for (k = 0; k < n; k++)
        data[k] = w[k].re * 0.5f;
}

static float get_float(Bits *g)
{
    int power = (int)get_bits(g, 5);
    float f = ldexpf((float)get_bits(g, 23), power - 23);
    if (get_bit(g)) f = -f;
    return f;
}

static float int2float(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }

/* One block into b->coeffs (then overlapped). 0, or -1 for damaged data. */
static int decode_block(BinkAudio *b)
{
    Bits *g = &b->bits;
    int ch, i, j, k;
    float q, quant[25];
    int width;
    uint32_t coeff;

    if (b->use_dct)
        get_bits(g, 2);

    for (ch = 0; ch < b->dec_channels; ch++) {
        float *coeffs = b->coeffs[ch];

        if (b->version_b) {
            if (bits_left(g) < 64) return -1;
            coeffs[0] = int2float(get_bits(g, 32)) * b->root;
            coeffs[1] = int2float(get_bits(g, 32)) * b->root;
        } else {
            if (bits_left(g) < 58) return -1;
            coeffs[0] = get_float(g) * b->root;
            coeffs[1] = get_float(g) * b->root;
        }

        if (bits_left(g) < b->num_bands * 8) return -1;
        for (i = 0; i < b->num_bands; i++) {
            int value = (int)get_bits(g, 8);
            quant[i] = b->quant_table[value < 95 ? value : 95];
        }

        k = 0;
        q = quant[0];

        i = 2;
        while (i < b->frame_len) {
            if (b->version_b) {
                j = i + 16;
            } else {
                if (get_bit(g))
                    j = i + rle_length_tab[get_bits(g, 4)] * 8;
                else
                    j = i + 8;
            }
            if (j > b->frame_len) j = b->frame_len;

            width = (int)get_bits(g, 4);
            if (width == 0) {
                memset(coeffs + i, 0, (size_t)(j - i) * sizeof(*coeffs));
                i = j;
                while (b->bands[k] < (unsigned)i)
                    q = quant[k++];
            } else {
                while (i < j) {
                    if (b->bands[k] == (unsigned)i)
                        q = quant[k++];
                    coeff = get_bits(g, width);
                    if (coeff) {
                        if (get_bit(g)) coeffs[i] = -q * (float)coeff;
                        else            coeffs[i] =  q * (float)coeff;
                    } else {
                        coeffs[i] = 0.0f;
                    }
                    i++;
                }
            }
        }

        if (b->use_dct) {
            coeffs[0] /= 0.5f;
            dct_iii(b, coeffs);
        } else {
            rdft_c2r(b, coeffs);
        }
    }

    for (ch = 0; ch < b->dec_channels; ch++) {
        int count = b->overlap_len * b->dec_channels;
        if (!b->first) {
            j = ch;
            for (i = 0; i < b->overlap_len; i++, j += b->dec_channels)
                b->coeffs[ch][i] = (b->previous[ch][i] * (float)(count - j) +
                                    b->coeffs[ch][i] * (float)j) / (float)count;
        }
        memcpy(b->previous[ch], &b->coeffs[ch][b->frame_len - b->overlap_len],
               (size_t)b->overlap_len * sizeof(float));
    }
    b->first = 0;
    return 0;
}

/* The decoded block, interleaved, into pending. */
static void block_out(BinkAudio *b)
{
    int nb = b->block_size / b->channels, i;
    if (b->use_dct) {
        if (b->channels == 2) {
            for (i = 0; i < nb; i++) {
                b->pending[2 * i]     = b->coeffs[0][i];
                b->pending[2 * i + 1] = b->coeffs[1][i];
            }
        } else {
            memcpy(b->pending, b->coeffs[0], (size_t)nb * sizeof(float));
        }
    } else {
        memcpy(b->pending, b->coeffs[0], (size_t)b->block_size * sizeof(float));
    }
    b->pending_frames = nb;
    b->pending_pos = 0;
}

/* The next audio packet of our track, 1; 0 at the end; <0 on an error. */
static int next_packet(BinkAudio *b)
{
    while (b->next_frame < b->num_frames) {
        uint32_t f = b->next_frame++;
        uint32_t pos = b->frame_pos[f], end = b->frame_pos[f + 1];
        uint32_t size, off = 0;
        int t;
        if (end < pos) return BINK_ERR_FORMAT;
        size = end - pos;
        if (size > b->max_frame_size) return BINK_ERR_FORMAT;
        if (b->io.seek(b->io.user, pos)) return BINK_ERR_IO;
        if (b->io.read(b->io.user, b->frame_buf, size) != size) return BINK_ERR_IO;
        for (t = 0; t < b->num_tracks; t++) {
            uint32_t asize;
            if (off + 4 > size) break;
            asize = rl32(b->frame_buf + off);
            off += 4;
            if (asize > size - off) return BINK_ERR_FORMAT;
            if (t == b->track && asize >= 4) {
                if (asize > b->packet_cap) {
                    uint8_t *p = (uint8_t *)realloc(b->packet, asize);
                    if (!p) return BINK_ERR_MEMORY;
                    b->packet = p;
                    b->packet_cap = asize;
                }
                memcpy(b->packet, b->frame_buf + off, asize);
                b->packet_size = asize;
                return 1;
            }
            off += asize;
        }
    }
    return 0;
}

/* Decodes the next block into pending: 1, 0 at the end, <0 on an error. */
static int decode_next(BinkAudio *b)
{
    for (;;) {
        if (!b->in_packet) {
            int r = next_packet(b);
            if (r <= 0) return r;
            b->bits.buf = b->packet;
            b->bits.size_bits = b->packet_size * 8;
            b->bits.pos = 32;           /* the packet's decoded size */
            b->in_packet = 1;
        }
        if (bits_left(&b->bits) <= 0) { b->in_packet = 0; continue; }
        if (decode_block(b)) {          /* a damaged packet: drop the rest */
            b->in_packet = 0;
            continue;
        }
        /* align to 32 bits */
        b->bits.pos = (b->bits.pos + 31) & ~(size_t)31;
        if (bits_left(&b->bits) <= 0) b->in_packet = 0;
        block_out(b);
        return 1;
    }
}

int bink_audio_read(BinkAudio *b, float *out, int frames)
{
    int done = 0, ch = b->channels;
    while (done < frames) {
        int n;
        if (b->pending_pos >= b->pending_frames) {
            int r;
            if (b->eof) break;
            r = decode_next(b);
            if (r < 0) return done ? done : r;
            if (r == 0) { b->eof = 1; break; }
        }
        n = b->pending_frames - b->pending_pos;
        if (n > frames - done) n = frames - done;
        memcpy(out + (size_t)done * ch, b->pending + (size_t)b->pending_pos * ch,
               (size_t)n * ch * sizeof(float));
        b->pending_pos += n;
        done += n;
    }
    return done;
}

int bink_audio_rewind(BinkAudio *b)
{
    b->next_frame = 0;
    b->in_packet = 0;
    b->pending_frames = b->pending_pos = 0;
    b->first = 1;
    b->eof = 0;
    memset(b->previous, 0, sizeof(b->previous));
    return BINK_OK;
}

int bink_audio_open(BinkAudio **out, const BinkIO *io, int track)
{
    uint8_t h[44], t[4];
    BinkAudio *b;
    uint32_t i;
    int r = BINK_ERR_FORMAT;
    uint32_t file_size;

    *out = NULL;
    if (io->seek(io->user, 0)) return BINK_ERR_IO;
    if (io->read(io->user, h, 44) != 44) return BINK_ERR_IO;
    /* Bink 1 only: "BIK" and a revision letter */
    if (h[0] != 'B' || h[1] != 'I' || h[2] != 'K' || h[3] < 'b' || h[3] > 'k')
        return BINK_ERR_FORMAT;

    b = (BinkAudio *)calloc(1, sizeof(*b));
    if (!b) return BINK_ERR_MEMORY;
    b->io = *io;
    file_size = rl32(h + 4) + 8;
    b->num_frames = rl32(h + 8);
    b->max_frame_size = rl32(h + 12);
    b->num_tracks = (int)rl32(h + 40);
    b->version_b = h[3] == 'b';
    if (b->num_frames == 0 || b->num_frames > 1000000 || b->max_frame_size == 0 ||
        b->max_frame_size > (1u << 24) || b->num_tracks > MAX_TRACKS)
        goto fail;
    if (track < 0 || track >= b->num_tracks) { r = BINK_ERR_NO_AUDIO; goto fail; }
    b->track = track;

    /* per track: max decoded size (4 bytes each), then sample rate + flags,
     * then the track IDs */
    {
        uint8_t *tr = (uint8_t *)malloc((size_t)b->num_tracks * 12);
        if (!tr) { r = BINK_ERR_MEMORY; goto fail; }
        if (io->read(io->user, tr, (size_t)b->num_tracks * 12) != (size_t)b->num_tracks * 12) {
            free(tr); r = BINK_ERR_IO; goto fail;
        }
        {
            const uint8_t *rf = tr + (size_t)b->num_tracks * 4 + (size_t)track * 4;
            uint16_t flags = rl16(rf + 2);
            b->sample_rate = rl16(rf);
            b->channels = (flags & AUD_STEREO) ? 2 : 1;
            b->use_dct = (flags & AUD_USEDCT) ? 1 : 0;
        }
        free(tr);
    }
    if (b->sample_rate <= 0) goto fail;

    /* the frame index: num_frames offsets (bit 0 = keyframe) */
    b->frame_pos = (uint32_t *)malloc(sizeof(uint32_t) * (b->num_frames + 1));
    if (!b->frame_pos) { r = BINK_ERR_MEMORY; goto fail; }
    for (i = 0; i < b->num_frames; i++) {
        if (io->read(io->user, t, 4) != 4) { r = BINK_ERR_IO; goto fail; }
        b->frame_pos[i] = rl32(t) & ~1u;
        if (i && b->frame_pos[i] < b->frame_pos[i - 1]) goto fail;
    }
    b->frame_pos[b->num_frames] = file_size;
    if (file_size < b->frame_pos[b->num_frames - 1]) goto fail;

    b->frame_buf = (uint8_t *)malloc(b->max_frame_size);
    if (!b->frame_buf) { r = BINK_ERR_MEMORY; goto fail; }

    r = codec_init(b);
    if (r) goto fail;

    *out = b;
    return BINK_OK;
fail:
    bink_audio_close(b);
    return r;
}

void bink_audio_close(BinkAudio *b)
{
    if (!b) return;
    fft_free(&b->fft);
    free(b->work);
    free(b->dct_twiddle);
    free(b->frame_pos);
    free(b->frame_buf);
    free(b->packet);
    free(b);
}

int bink_audio_sample_rate(const BinkAudio *b) { return b->sample_rate; }
int bink_audio_channels(const BinkAudio *b)    { return b->channels; }
int bink_audio_uses_dct(const BinkAudio *b)    { return b->use_dct; }

/* ---- stdio ------------------------------------------------------------- */

static size_t stdio_read(void *u, void *buf, size_t n) { return fread(buf, 1, n, (FILE *)u); }
static int stdio_seek(void *u, uint64_t pos)
{
#ifdef _WIN32
    return _fseeki64((FILE *)u, (__int64)pos, SEEK_SET) ? -1 : 0;
#else
    return fseeko((FILE *)u, (off_t)pos, SEEK_SET) ? -1 : 0;
#endif
}

void bink_io_from_stdio(BinkIO *io, FILE *f)
{
    io->read = stdio_read;
    io->seek = stdio_seek;
    io->user = f;
}
