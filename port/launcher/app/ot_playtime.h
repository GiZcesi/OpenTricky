/*
 * ot_playtime.h -- how long SSX Tricky was played from this launcher, kept on this computer only (playtime.txt, beside
 * settings.ini): never sent anywhere.
 *
 * What counts: the time the game the launcher started is open, offline or online, from its start to its end, however it ends
 * (closed, crashed, killed). What does not: the launcher itself (a room's line, the Workshop), the computer asleep, and a game
 * started without the launcher (nothing is there to time it).
 *
 * How: a thread of the launcher waits for the game's process. Every 30 s, and at the game's end, it adds the time gone by to
 * the file. The time is the computer's own count since it started, without its sleep (QueryUnbiasedInterruptTime), never the
 * date and time: a clock set forwards or back changes nothing.
 *   - The launcher and the game both gone at once (a power cut): what was added up to the last 30 s stays.
 *   - The launcher closed while the game runs: it stays, without a window, until the game ends (ot_playtime_finish).
 *   - The launcher killed while the game runs: the file says which game it was timing (its process and when that process was
 *     made) and up to when; the launcher opened again while that game still runs goes on from there, the time between included.
 *     Opened again after that game ended, nobody knows when it ended: the time after the launcher was killed is not counted.
 *   - Two games open (two installs): one of them counts at a time (a lock per file), so an hour is one hour.
 *   - A file damaged or cut short: its check does not match, the copy kept beside it (playtime.bak, the one before) is read;
 *     the damaged one is set aside (playtime.bad), never erased.
 */
#ifndef OT_PLAYTIME_H
#define OT_PLAYTIME_H

#include <string>

struct OtPlayFile {
    long long total_ms = 0;
    /* the game being timed when the file was written (pid 0: none): its process, when that process was made (a process number
     * is given again later to another program), and the computer's count (ms) up to which its time is in total_ms */
    long long pid = 0, born = 0, beat_ms = 0;
};

/* The file's text and back. False: not such a text, or its check does not match. */
std::string ot_playtime_text(const OtPlayFile &f);
bool ot_playtime_parse(const std::string &text, OtPlayFile &f);

/* Reads playtime.txt, else playtime.bak (`note`: what was wrong, for the log). A total of 0 when there is neither. */
OtPlayFile ot_playtime_load(const std::string &path, std::string *note = nullptr);
bool ot_playtime_save(const std::string &path, const OtPlayFile &f);

/* The computer's count since it started, its sleep left out (ms). */
long long ot_playtime_now();

/* Times the process `pid` (the game just started) into `path`. One at a time; a second call while one runs does nothing. */
void ot_playtime_begin(const std::string &path, long long pid, int beat_ms = 30000);
/* At the launcher's start: the game the file says was being timed, still running: timed again. True when it is. */
bool ot_playtime_resume(const std::string &path, int beat_ms = 30000);
/* At the launcher's end: waits for the game being timed, if any. */
void ot_playtime_finish();
/* The total so far (the game running included, up to its last 30 s), read again when it changed. */
long long ot_playtime_total(const std::string &path);

/* "34 MIN", "12 H 05 MIN", "1 234 H" (from 100 h); "" under a minute. */
std::string ot_playtime_words(long long total_ms);

#endif /* OT_PLAYTIME_H */
