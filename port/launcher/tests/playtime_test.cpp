/*
 * playtime_test.cpp -- a host test of the time played (ot_playtime.h), on real processes: this program started again stands
 * for the game ("--game <ms>") and for a launcher that times one ("--launcher <file> <pid>").
 *
 *   ot_playtime_test <work folder, new or empty>
 *
 * One line per check, then "PASS n/n" (exit 0) or "FAIL k of n" (exit 1); 2 = bad arguments.
 */
#include "ot_playtime.h"
#include "ot_util.h"

#include <SDL3/SDL.h>
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int g_checks = 0, g_failed = 0;
std::string g_self;

void check(bool ok, const std::string &what)
{
    g_checks++;
    if (!ok) g_failed++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    fflush(stdout);
}

PROCESS_INFORMATION run(const std::string &args)
{
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::string line = "\"" + g_self + "\" " + args;
    if (!CreateProcessA(nullptr, &line[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) printf("cannot start %s\n", line.c_str());
    return pi;
}
void ended(PROCESS_INFORMATION &p) { WaitForSingleObject(p.hProcess, 20000); CloseHandle(p.hProcess); CloseHandle(p.hThread); }

/* the total written in a file, as anybody reads it */
long long total(const std::string &f) { return ot_playtime_load(f).total_ms; }
bool about(long long v, long long want, long long by = 350) { return v >= want - by && v <= want + by; }
std::string ms(long long v) { return std::to_string(v) + " ms"; }

void write(const std::string &f, const std::string &t) { SDL_SaveFile(f.c_str(), t.data(), t.size()); }

}  /* namespace */

int main(int argc, char **argv)
{
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, sizeof self);
    g_self = self;
    if (argc == 3 && std::string(argv[1]) == "--game") { Sleep((DWORD)atoi(argv[2])); return 0; }
    if (argc == 4 && std::string(argv[1]) == "--launcher") {
        ot_playtime_begin(argv[2], atoll(argv[3]), 100);
        ot_playtime_finish();
        return 0;
    }
    if (argc != 2) { printf("usage: ot_playtime_test <work folder>\n"); return 2; }
    std::string d = argv[1];
    if (d.back() != '\\' && d.back() != '/') d += '/';
    SDL_CreateDirectory(d.c_str());

    /* the text */
    OtPlayFile a, b;
    a.total_ms = 123456789; a.pid = 4242; a.born = 133800000000000000ll; a.beat_ms = 99;
    std::string t = ot_playtime_text(a);
    check(ot_playtime_parse(t, b) && b.total_ms == a.total_ms && b.pid == a.pid && b.born == a.born && b.beat_ms == a.beat_ms, "the file's text read back");
    bool any = false;
    for (size_t i = 0; i + 1 < t.size(); i++) {                /* one character changed anywhere, or the end missing */
        std::string x = t;
        x[i] = x[i] == '7' ? '3' : '7';
        OtPlayFile c;
        if (ot_playtime_parse(x, c) || ot_playtime_parse(t.substr(0, i), c)) any = true;
    }
    check(!any, "one character changed, or the end missing: refused");
    check(!ot_playtime_parse("", b) && !ot_playtime_parse("hello", b) && !ot_playtime_parse("check 0", b), "no such text: refused");

    /* the words */
    check(ot_playtime_words(59999) == "" && ot_playtime_words(60000) == "1 MIN" && ot_playtime_words(59 * 60000ll) == "59 MIN", "under an hour: minutes");
    check(ot_playtime_words(3600000) == "1 H 00 MIN" && ot_playtime_words(99 * 3600000ll + 59 * 60000) == "99 H 59 MIN", "under 100 hours: hours and minutes");
    check(ot_playtime_words(100 * 3600000ll) == "100 H" && ot_playtime_words(1234 * 3600000ll) == "1\xC2\xA0" "234 H", "from 100 hours: hours");

    /* a game, to its end */
    std::string f = d + "one.txt";
    PROCESS_INFORMATION p = run("--game 900");
    ot_playtime_begin(f, p.dwProcessId, 200);
    Sleep(500);
    long long mid = total(f);
    check(mid >= 150 && mid <= 600, "written while the game runs (" + ms(mid) + ")");
    ot_playtime_finish();
    ended(p);
    check(about(total(f), 900), "a game of 900 ms: " + ms(total(f)));
    check(ot_playtime_load(f).pid == 0, "its end written: no game being timed");
    long long one = total(f);

    /* a game killed, or crashed: its time counts up to there */
    p = run("--game 20000");
    ot_playtime_begin(f, p.dwProcessId, 200);
    Sleep(600);
    TerminateProcess(p.hProcess, 0xC0000005);
    ot_playtime_finish();
    ended(p);
    check(about(total(f) - one, 600), "a game killed after 600 ms: " + ms(total(f) - one));

    /* the launcher killed while the game runs, opened again while it still runs: the time between is in */
    f = d + "killed.txt";
    p = run("--game 2600");
    PROCESS_INFORMATION l = run("--launcher \"" + f + "\" " + std::to_string(p.dwProcessId));
    Sleep(800);
    TerminateProcess(l.hProcess, 1);
    ended(l);
    long long k = total(f);
    check(about(k, 750, 450) && ot_playtime_load(f).pid == (long long)p.dwProcessId, "the launcher killed after 800 ms: " + ms(k) + " kept, the game named");
    Sleep(700);
    check(ot_playtime_resume(f, 200), "opened again while the game runs: timed again");
    ot_playtime_finish();
    ended(p);
    check(about(total(f), 2600, 450), "a game of 2600 ms, its launcher killed and opened again: " + ms(total(f)));

    /* ... opened again after the game ended: what was written stays, nothing invented */
    f = d + "gone.txt";
    p = run("--game 1200");
    l = run("--launcher \"" + f + "\" " + std::to_string(p.dwProcessId));
    Sleep(600);
    TerminateProcess(l.hProcess, 1);
    ended(l);
    ended(p);
    k = total(f);
    check(!ot_playtime_resume(f, 200) && total(f) == k && k > 0 && k <= 900, "opened again after the game ended: " + ms(k) + " stay");

    /* the process number given to another program since: not taken for the game */
    OtPlayFile other;
    other.total_ms = 5000; other.pid = (long long)GetCurrentProcessId(); other.born = 1; other.beat_ms = 1;
    ot_playtime_save(f, other);
    check(!ot_playtime_resume(f, 200) && total(f) == 5000, "another program under the game's number: not timed");

    /* two games open at once, timed by two launchers into one file: one hour is one hour */
    f = d + "two.txt";
    PROCESS_INFORMATION p1 = run("--game 1500"), p2 = run("--game 1500");
    PROCESS_INFORMATION l1 = run("--launcher \"" + f + "\" " + std::to_string(p1.dwProcessId)), l2 = run("--launcher \"" + f + "\" " + std::to_string(p2.dwProcessId));
    ended(p1); ended(p2); ended(l1); ended(l2);
    check(about(total(f), 1500, 450), "two games of 1500 ms at once: " + ms(total(f)));
    /* one after the other ends: the second goes on counting */
    f = d + "two-b.txt";
    p1 = run("--game 800");
    l1 = run("--launcher \"" + f + "\" " + std::to_string(p1.dwProcessId));
    Sleep(300);
    p2 = run("--game 1500");
    l2 = run("--launcher \"" + f + "\" " + std::to_string(p2.dwProcessId));
    ended(p1); ended(p2); ended(l1); ended(l2);
    check(about(total(f), 1800, 500), "800 ms, and 1500 ms begun 300 ms later: " + ms(total(f)));

    /* a damaged file */
    f = d + "bad.txt";
    OtPlayFile g;
    g.total_ms = 1000; ot_playtime_save(f, g);
    g.total_ms = 2000; ot_playtime_save(f, g);
    write(f, "opentricky-playtime 1\ntotal_ms 99");
    std::string note;
    long long v = ot_playtime_load(f, &note).total_ms;
    check(v == 1000 && !note.empty(), "cut short: the copy before it (" + note + ")");
    g = ot_playtime_load(f);
    g.total_ms += 500;
    ot_playtime_save(f, g);
    std::string kept;
    check(total(f) == 1500 && ot_read_file(d + "bad.bad", kept, 4096) && kept.find("total_ms 99") != std::string::npos, "written again from it, the damaged one set aside");
    write(f, "");
    check(ot_playtime_load(f, &note).total_ms == 1000, "emptied: the copy before it");
    SDL_RemovePath(f.c_str());
    check(ot_playtime_load(f, &note).total_ms == 1000, "gone: the copy");
    write(d + "both.txt", "x"); write(d + "both.bak", "y");
    v = ot_playtime_load(d + "both.txt", &note).total_ms;
    check(v == 0 && note.find("zero") != std::string::npos, "both damaged: from zero (" + note + ")");
    check(ot_playtime_load(d + "none.txt", &note).total_ms == 0 && note.empty(), "never played: zero");

    if (g_failed) printf("FAIL %d of %d\n", g_failed, g_checks);
    else printf("PASS %d/%d\n", g_checks, g_checks);
    return g_failed ? 1 : 0;
}
