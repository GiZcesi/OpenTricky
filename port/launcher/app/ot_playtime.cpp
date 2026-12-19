/* ot_playtime.cpp -- see ot_playtime.h. */
#include "ot_playtime.h"

#include "ot_util.h"

#include <SDL3/SDL.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

unsigned long long fnv64(const std::string &s)
{
    unsigned long long h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}

std::string beside(const std::string &path, const char *ext)
{
    size_t dot = path.find_last_of('.'), sep = path.find_last_of("\\/");
    return (dot != std::string::npos && (sep == std::string::npos || dot > sep) ? path.substr(0, dot) : path) + ext;
}

#ifdef _WIN32
std::wstring wide(const std::string &s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? (size_t)n : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(n > 0 ? (size_t)n - 1 : 0);
    return w;
}

/* The lock of one file: who holds it counts. Another install of the same settings folder waits for its turn. */
HANDLE file_lock(const std::string &path)
{
    std::string p = path;
    for (char &c : p) c = c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
    char name[80];
    snprintf(name, sizeof name, "Local\\OpenTricky.Playtime.%016llx", fnv64(p));
    return CreateMutexA(nullptr, FALSE, name);
}

long long born_of(HANDLE h)
{
    FILETIME c, e, k, u;
    if (!GetProcessTimes(h, &c, &e, &k, &u)) return 0;
    return (long long)(((unsigned long long)c.dwHighDateTime << 32) | c.dwLowDateTime);
}
#endif

struct Timer {
    std::thread th;
    std::atomic<bool> on{ false };
};
Timer &g_timer = *new Timer;                    /* never destroyed: an exit() while a game is timed is no crash */
std::mutex g_total_m;
std::string g_total_path;
long long g_total = -1;                         /* -1: not read yet */

void told(const std::string &path, long long total)
{
    std::lock_guard<std::mutex> l(g_total_m);
    g_total_path = path;
    g_total = total;
}

#ifdef _WIN32
/* The thread: `h` the game's process (its own handle), counted from `from` (the computer's count). */
void time_game(std::string path, HANDLE h, long long pid, long long born, long long from, int beat_ms)
{
    HANDLE lock = file_lock(path);
    bool mine = false;
    long long at = from;                        /* up to here: counted by this thread, or by another launcher's */
    for (;;) {
        DWORD r = WaitForSingleObject(h, (DWORD)beat_ms);
        long long t = ot_playtime_now();
        if (lock && !mine) {
            DWORD w = WaitForSingleObject(lock, 0);
            mine = w == WAIT_OBJECT_0 || w == WAIT_ABANDONED;
        }
        if (mine || !lock) {
            OtPlayFile f = ot_playtime_load(path);
            f.total_ms += t > at ? t - at : 0;
            bool over = r != WAIT_TIMEOUT;
            f.pid = over ? 0 : pid;
            f.born = over ? 0 : born;
            f.beat_ms = over ? 0 : t;
            /* not written (the disk full, the file held by another program): the same time again at the next turn */
            if (ot_playtime_save(path, f)) { told(path, f.total_ms); at = t; }
        } else at = t;
        if (r != WAIT_TIMEOUT) break;
    }
    if (mine) ReleaseMutex(lock);
    if (lock) CloseHandle(lock);
    CloseHandle(h);
    g_timer.on = false;
}

void start_timer(const std::string &path, HANDLE h, long long pid, long long born, long long from, int beat_ms)
{
    if (g_timer.th.joinable()) g_timer.th.join();   /* the one before is over (on is false) */
    g_timer.on = true;
    g_timer.th = std::thread(time_game, path, h, pid, born, from, beat_ms);
}
#endif

}  /* namespace */

std::string ot_playtime_text(const OtPlayFile &f)
{
    char b[256];
    snprintf(b, sizeof b, "opentricky-playtime 1\ntotal_ms %lld\ngame %lld %lld %lld\n", f.total_ms, f.pid, f.born, f.beat_ms);
    std::string t = b;
    snprintf(b, sizeof b, "check %016llx\n", fnv64(t));
    return t + b;
}

bool ot_playtime_parse(const std::string &text, OtPlayFile &f)
{
    std::string t;
    for (char c : text) if (c != '\r') t += c;
    size_t at = t.find("check ");
    if (at == std::string::npos || at == 0 || t[at - 1] != '\n') return false;
    OtPlayFile r;
    unsigned long long check = 0;
    if (sscanf(t.c_str(), "opentricky-playtime 1\ntotal_ms %lld\ngame %lld %lld %lld\ncheck %16llx", &r.total_ms, &r.pid, &r.born, &r.beat_ms, &check) != 5)
        return false;
    if (check != fnv64(t.substr(0, at)) || r.total_ms < 0) return false;
    f = r;
    return true;
}

OtPlayFile ot_playtime_load(const std::string &path, std::string *note)
{
    OtPlayFile f;
    if (note) note->clear();
    std::string t, b;
    bool there = ot_read_file(path, t, 4096);
    if (there && ot_playtime_parse(t, f)) return f;
    bool ok = ot_read_file(beside(path, ".bak"), b, 4096) && ot_playtime_parse(b, f);
    if (note) *note = there ? (ok ? "damaged: the copy before it is read" : "damaged, no good copy: from zero") : ok ? "gone: its copy is read" : "";
    if (!ok) f = OtPlayFile();
    return f;
}

bool ot_playtime_save(const std::string &path, const OtPlayFile &f)
{
    std::string t = ot_playtime_text(f), tmp = beside(path, ".tmp"), old;
    if (!SDL_SaveFile(tmp.c_str(), t.data(), t.size())) return false;
    OtPlayFile was;
    bool there = ot_read_file(path, old, 4096), good = there && ot_playtime_parse(old, was);
#ifdef _WIN32
    auto move = [](const std::string &a, const std::string &b) {
        return MoveFileExW(wide(a).c_str(), wide(b).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    };
#else
    auto move = [](const std::string &a, const std::string &b) { return SDL_RenamePath(a.c_str(), b.c_str()); };
#endif
    /* the good one before becomes the copy; a damaged one is set aside, the copy that was read instead stays */
    if (there) move(path, beside(path, good ? ".bak" : ".bad"));
    return move(tmp, path);
}

long long ot_playtime_now()
{
#ifdef _WIN32
    ULONGLONG t = 0;
    if (QueryUnbiasedInterruptTime(&t)) return (long long)(t / 10000);
#endif
    return (long long)SDL_GetTicks();
}

void ot_playtime_begin(const std::string &path, long long pid, int beat_ms)
{
#ifdef _WIN32
    if (path.empty() || pid <= 0 || g_timer.on) return;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, (DWORD)pid);
    if (!h) return;
    start_timer(path, h, pid, born_of(h), ot_playtime_now(), beat_ms);
#else
    (void)path; (void)pid; (void)beat_ms;
#endif
}

bool ot_playtime_resume(const std::string &path, int beat_ms)
{
#ifdef _WIN32
    if (path.empty() || g_timer.on) return false;
    OtPlayFile f = ot_playtime_load(path);
    if (f.pid <= 0 || f.born == 0) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, (DWORD)f.pid);
    if (!h) return false;
    /* the same process, so the same run of the computer: its count goes on from the file's */
    bool same = WaitForSingleObject(h, 0) == WAIT_TIMEOUT && born_of(h) == f.born;
    /* another launcher still times it (its lock): nothing to take up */
    HANDLE lock = same ? file_lock(path) : nullptr;
    if (lock) {
        DWORD w = WaitForSingleObject(lock, 0);
        same = w == WAIT_OBJECT_0 || w == WAIT_ABANDONED;
        if (same) ReleaseMutex(lock);
        CloseHandle(lock);
    }
    if (!same) { CloseHandle(h); return false; }
    start_timer(path, h, f.pid, f.born, f.beat_ms, beat_ms);
    return true;
#else
    (void)path; (void)beat_ms;
    return false;
#endif
}

void ot_playtime_finish()
{
    if (g_timer.th.joinable()) g_timer.th.join();
}

long long ot_playtime_total(const std::string &path)
{
    {
        std::lock_guard<std::mutex> l(g_total_m);
        if (g_total >= 0 && g_total_path == path) return g_total;
    }
    long long t = ot_playtime_load(path).total_ms;
    told(path, t);
    return t;
}

std::string ot_playtime_words(long long total_ms)
{
    long long m = total_ms / 60000, h = m / 60;
    if (m < 1) return "";
    char b[64];
    if (h < 1) snprintf(b, sizeof b, "%lld MIN", m);
    else if (h < 100) snprintf(b, sizeof b, "%lld H %02lld MIN", h, m % 60);
    else if (h < 1000) snprintf(b, sizeof b, "%lld H", h);
    else snprintf(b, sizeof b, "%lld\xC2\xA0%03lld H", h / 1000, h % 1000);
    return b;
}
