/**
 * XAudio2 Audio Output Backend
 */
#ifndef APU_XAUDIO2_H
#define APU_XAUDIO2_H

#include <stdint.h>

/* Initialize XAudio2. Returns 1 on success, 0 on failure. */
int xa2_init(void);

/* Shut down XAudio2 and release all resources. */
void xa2_shutdown(void);

/* Returns 1 if XAudio2 is active. */
int xa2_is_active(void);

/* Submit interleaved 16-bit samples, xa2_channels() per sample frame.
 * Returns 1 if accepted. */
int xa2_submit_samples(const int16_t *samples, int num_samples);

/* Channels of the source voice opened by xa2_init: 2 (stereo) or 6 (5.1:
 * FL FR C LFE SL SR). Chosen once from XBOX_AUDIO_OUTPUT (auto, stereo, 5.1;
 * unset = auto) and the speakers of the Windows output device: auto opens
 * 5.1 only when the device has the 5.1 speakers, and otherwise the stereo
 * output exactly as before the option existed. */
int xa2_channels(void);

/* Get the preferred buffer size in samples. */
int xa2_get_buffer_size(void);

/* Buffers queued on the device and not yet played. */
int xa2_queued(void);
/* 8 x 256 samples = ~43 ms of queued audio (was 16 = ~85 ms; 0 underruns
 * were measured in race at 8, and the console has no such
 * queue, so less is closer to it; XBOX_AUDIO_QUEUE=16 restores the old
 * value). The buffers used to be 1024
 * samples, and the frame thread renders one buffer in a single burst before
 * waiting on the device: a title that refills its streaming ring ~1000
 * samples ahead of the play cursor (SSX Tricky's EA mixer) had the last 32
 * samples of every burst read last lap's data -- an exact copy of the sound
 * 50 ms earlier, a click every 21 ms. Small buffers keep each
 * burst well inside the title's lead. */
#define XA2_TARGET_QUEUED 8

/* ── The music voice ──────────────────────────────────────────────────
 * A second source voice, beside the game's, for songs the port plays
 * itself (port/src/custommusic.c). The game's voice, its buffers and its
 * timing are not touched: XAudio2 mixes the two on the same output, and
 * XBOX_MUTE (the mastering voice) silences both.
 *
 * Interleaved stereo 32-bit floats. Each submit is copied into one of
 * XA2_MUSIC_NUM_BUFS buffers of up to XA2_MUSIC_BUF_FRAMES frames, so the
 * caller's memory can be reused at once. Safe to call from any thread;
 * every call returns 0 / does nothing once XAudio2 has shut down. */
#define XA2_MUSIC_BUF_FRAMES 2048
#define XA2_MUSIC_NUM_BUFS   6

/* Opens the voice at `sample_rate` (8000..48000). 1 if open. */
int  xa2_music_open(int sample_rate);
/* A new rate for the next song. XAudio2 only allows it with nothing
 * queued: flush first and wait for xa2_music_queued() to reach 0. */
int  xa2_music_set_rate(int sample_rate);
/* Buffers submitted and not played yet. */
int  xa2_music_queued(void);
/* Queues `frames` stereo frames (at most XA2_MUSIC_BUF_FRAMES). 1 if queued,
 * 0 if every buffer is still waiting to be played (try again later). */
int  xa2_music_submit(const float *stereo, int frames);
/* Drops everything queued (the song stops within a few milliseconds). */
void xa2_music_flush(void);
/* Closes the voice (also done by xa2_shutdown). */
void xa2_music_close(void);

/* XBOX_AUDIO_QUEUE=N (fork): buffers the frame thread keeps queued
 * instead of XA2_TARGET_QUEUED, clamped to XA2_QUEUE_MIN..XA2_QUEUE_MAX
 * (each buffer is 256 samples = 5.33 ms at 48 kHz, so 8 = ~43 ms of sound
 * between the title mixing it and the device playing it). Fewer buffers
 * bring the sound closer to the picture but leave less room for the frame
 * thread to be late: an underrun is a gap, heard as a click. Read once, at
 * the first call; the effective value and the measured queue latency go to
 * the periodic [XA2] line. */
#define XA2_QUEUE_MIN 2
#define XA2_QUEUE_MAX 20
int xa2_target_queued(void);


#endif /* APU_XAUDIO2_H */
