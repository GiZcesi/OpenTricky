/* custommusic -- plays the music packs of mods\music in place of the game's
 * own music in races. musicpacks.h has the pack format.
 *
 * Which music plays
 *   custom_music_choices.json, beside the saves (like custom_texture_choices.json):
 *       { "playlist": "Custom", "packs": [...], "game_songs": true,
 *         "songs_off": [...] }             the Jukebox Editor's ticks: the
 *                                          ticked songs of the ticked packs,
 *                                          the game's own songs mixed in
 *       { "playlist": "<pack folder>" }    one pack, e.g. "ssx_reboot_tracks"
 *       { "playlist": "Mixed" }            every pack
 *       { "playlist": "SSX Tricky" }       the game's own music (also: no file)
 *   The Jukebox Editor (Options) writes this file. XBOX_MUSIC_PLAYLIST, when
 *   set, wins over its "playlist" (for testing).
 *
 * Where it plays
 *   In races only. The boot (intros included) and the menus keep the game's
 *   own music, untouched; going back to the menus fades custom music out.
 *
 * When the game's music is silenced
 *   In a race, the game's music plays as shipped through the course preview
 *   and the tips. The race's state machine (0x2CE25..: PreRace, StartRace,
 *   Countdown, Race, EndRace) says when the countdown starts: from there to
 *   the finish, the game's music player is handed a volume of 0 whenever its
 *   volume is set (0x11B150), and custom music plays. At the finish the
 *   game's own music comes back. Nothing on the disc changes, and "SSX
 *   Tricky" leaves everything alone.
 *
 * In the air
 *   The game's music player has a scale (+0x10) that glides from 127 to about
 *   16 while the rider is in the air. Custom music follows it with a
 *   high-pass filter and a small dip (music_air.h): the bass goes, the
 *   treble stays, as on the original.
 *
 * How loud custom music plays
 *   The game's audio manager (pointer at 0x1F82F4) works out its music
 *   volume whenever the mix changes (menus, race, pause...: 0x1147A0, state
 *   at +0x3AAC) as  MUSICLEVEL x state factor (+0x3AC8) x music slider
 *   (+0x3B20). Custom music uses the same product with the MUSICLEVEL the
 *   game read, so the options' music volume, pausing and the rest work on it
 *   as they did on the original. Before that, every song is brought to one
 *   loudness ("loudness" in the choice file or XBOX_MUSIC_LOUDNESS, LUFS,
 *   default -27): a background thread
 *   measures each song once at start-up (music_loudness.h). Packs are
 *   mastered far louder than the game's music -- the SSX (2012) songs sit
 *   near -8 LUFS -- and differ from song to song. A peak limiter
 *   (music_limiter.h) catches what is left above full scale.
 *
 * Playing
 *   A thread of its own decodes the songs (music_decoder.h: .bik .ogg .mp3
 *   .flac .wav) into the XAudio2 music voice
 *   (apu_xaudio2.h), next to the game's sound. Going back to the menus
 *   fades the song out; the next race starts the next song. Songs play in
 *   the playlist's order, round and round.
 *
 * The 0x110AA0 calls are direct calls: they reach the hook after the fork
 * pass port/tools/fork/fix_manual_hook_calls.py. With no pack installed,
 * or "SSX Tricky" chosen, the hook only passes the call through. */
#ifndef CUSTOMMUSIC_H
#define CUSTOMMUSIC_H

void custommusic_init(void);
void (*custommusic_lookup(unsigned int xbox_va))(void);

/* For the Jukebox Editor (jukeboxeditor.h). Its pages: 0 is "SSX Tricky"
 * (the game's own songs, from jukebox.big), n the pack n - 1. Each page and
 * song has a tick; the ticked songs of the ticked pages make the playlist
 * when a pack is ticked ("SSX Tricky" alone is the game's own music, as
 * shipped). Game thread only. */
struct MusicPack;
int  custommusic_page_count(void);
const struct MusicPack *custommusic_page(int page);   /* its name and songs */
int  custommusic_page_ticked(int page);
void custommusic_tick_page(int page, int on);
int  custommusic_song_ticked(int page, int song);
void custommusic_tick_song(int page, int song, int on);
/* "shuffle": the playlist plays in a random order (Triangle in the editor). */
int  custommusic_shuffle(void);
void custommusic_set_shuffle(int on);
/* "skip song on restart" (the pause menu's sound options). */
/* "Now playing" at the top of the race screen, after the race HUD is drawn
 * for a player (hud_anchor.c): the player and its view. */
void custommusic_now_playing(unsigned int player, float x, float y, float width);

int  custommusic_skip_on_restart(void);
void custommusic_set_skip_on_restart(int on);
/* Makes the playlist from the ticks (custom music plays from the next race)
 * and saves everything to custom_music_choices.json. */
void custommusic_save_choices(void);

/* Plays a page's song in the menus, the game's music stepping aside;
 * page -1 stops it. A preview stops by itself at the song's end. */
void custommusic_preview(int page, int song);
/* 1 while that song is previewed (page -1: any song). */
int  custommusic_preview_playing(int page, int song);

#endif
