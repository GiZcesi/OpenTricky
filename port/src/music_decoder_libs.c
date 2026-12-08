/*
 * music_decoder_libs.c -- builds the public-domain decoders music_decoder.c
 * uses, kept unchanged in third_party/. Only what custom music needs is
 * turned on: reading from callbacks or a FILE, floats out, no file names.
 */
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "third_party/dr_mp3.h"

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "third_party/dr_flac.h"

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include "third_party/dr_wav.h"

#define STB_VORBIS_NO_PUSHDATA_API
#include "third_party/stb_vorbis.c"
