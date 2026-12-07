/* custommusic -- plays the music packs of mods\music in place of the game's
 * own music, in the menus and in races. musicpacks.h has the pack format.
 *
 * Which music plays
 *   custom_music_choices.json, beside the saves (like custom_texture_choices.json):
 *       { "playlist": "<pack folder>" }    one pack, e.g. "ssx_reboot_tracks"
 *       { "playlist": "Mixed" }            every pack (the original songs join later)
 *       { "playlist": "SSX Tricky" }       the game's own music (also: no file)
 *   XBOX_MUSIC_PLAYLIST, when set, wins over the file (for testing).
 *   The Playlist Editor screen will write this file; until it exists it is
 *   written by hand.
 *
 * How the game's music is silenced
 *   The game reads its music levels from data\config\audio.inf with
 *   0x110AA0, once for the menus ([FELEVELSCALING]) and once at the start of
 *   each race ([IGLEVELSCALING] and the venue's section). Its results are
 *   floats at 0x1C1C58: SFX, MUSICLEVEL (0x1C1C5C), character speech,
 *   announcer, JUKEBOXLEVEL (0x1C1C68), UBERLEVEL, INTRODUCK. Right after the
 *   read, with a custom playlist on, MUSICLEVEL and JUKEBOXLEVEL are set to
 *   0: the game still runs its music, at no volume. Nothing on the disc
 *   changes, and "SSX Tricky" leaves the levels alone.
 *
 * How loud custom music plays
 *   The game's audio manager (pointer at 0x1F82F4) works out its music
 *   volume whenever the mix changes (menus, race, pause...: 0x1147A0, state
 *   at +0x3AAC) as  MUSICLEVEL x state factor (+0x3AC8) x music slider
 *   (+0x3B20). Custom music uses the same product with the MUSICLEVEL the
 *   game read, so the options' music volume, pausing and the rest work on it
 *   as they did on the original. Songs are turned down by the headroom
 *   (XBOX_MUSIC_HEADROOM, dB, default -3) and go through a peak limiter
 *   (music_limiter.h): Bink songs peak above full scale.
 *
 * Playing
 *   A thread of its own decodes the songs (bink_audio.h; .ogg / .mp3 / .flac
 *   / .wav are skipped for now) into the XAudio2 music voice
 *   (apu_xaudio2.h), next to the game's sound. Going between the menus and
 *   a race fades the song out and starts the next one. Songs play in the
 *   playlist's order, round and round.
 *
 * The 0x110AA0 calls are direct calls: they reach the hook after the fork
 * pass port/tools/fork/fix_manual_hook_calls.py. With no pack installed,
 * or "SSX Tricky" chosen, the hook only passes the call through. */
#ifndef CUSTOMMUSIC_H
#define CUSTOMMUSIC_H

void custommusic_init(void);
void (*custommusic_lookup(unsigned int xbox_va))(void);

#endif
