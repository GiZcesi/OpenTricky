/*
 * xbox_profile.c -- a sampling profiler for the whole process.
 *
 *   XBOX_PROFILE=START,SECONDS
 *
 * From START seconds after launch, for SECONDS seconds, every thread is
 * briefly suspended about a thousand times a second and its instruction
 * pointer recorded. At the end, each thread's CPU use over the window (from
 * GetThreadTimes) and its hottest addresses are written to stderr:
 *
 *   [PROFILE] thread 1234  cpu 97.3%  samples 9981
 *   [PROFILE]   31.2%  exe+0x0012A4F0
 *   [PROFILE]   12.0%  nvwgf2umx.dll
 *
 * A busy thread lists its 60 hottest addresses; XBOX_PROFILE=START,SECONDS,full
 * lists every one (thousands for the pump: its own code is spread thin), so
 * that the per-function totals cover the whole thread.
 *
 * Addresses inside the executable are module offsets; resolve them with
 *   addr2line -f -e "SSX Tricky.exe" 0x14012A4F0   (image base 0x140000000)
 * Addresses in other modules are reported by module name only.
 *
 * Sampling another thread with SuspendThread/GetThreadContext is the only
 * profiler this needs: the executable is Release with -g but has no PDB, so
 * the Windows tools cannot name its functions, and the guest code is one flat
 * sea of generated functions with no frame pointers to walk.
 */
#if defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define MAX_THREADS 64
#define MAX_SITES   8192

typedef struct {
    DWORD    tid;
    HANDLE   h;
    ULONGLONG cpu0, cpu1;          /* 100 ns units, user + kernel */
    unsigned samples;
    unsigned nsites;
    unsigned dropped;              /* samples of sites past MAX_SITES (not listed) */
    struct { DWORD64 key; unsigned n; } site[MAX_SITES];
} ProfThread;

static ProfThread *s_threads;
static int s_nthreads;

static ULONGLONG thread_cpu(HANDLE h)
{
    FILETIME c, e, k, u;
    if (!GetThreadTimes(h, &c, &e, &k, &u)) return 0;
    return ((ULONGLONG)k.dwHighDateTime << 32 | k.dwLowDateTime) +
           ((ULONGLONG)u.dwHighDateTime << 32 | u.dwLowDateTime);
}

/* Add threads that appeared since the last scan. */
static void scan_threads(DWORD self)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te;
    DWORD pid = GetCurrentProcessId();
    if (snap == INVALID_HANDLE_VALUE) return;
    te.dwSize = sizeof te;
    if (Thread32First(snap, &te)) {
        do {
            int i, known = 0;
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
            for (i = 0; i < s_nthreads; i++) if (s_threads[i].tid == te.th32ThreadID) known = 1;
            if (!known && s_nthreads < MAX_THREADS) {
                HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
                                      THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
                if (h) {
                    ProfThread *t = &s_threads[s_nthreads++];
                    memset(t, 0, sizeof *t);
                    t->tid = te.th32ThreadID;
                    t->h = h;
                    t->cpu0 = thread_cpu(h);
                }
            }
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
}

/* Modules, listed once before sampling starts: looking a module up while
 * another thread is suspended could deadlock on the loader lock it holds. */
#define MOD_TAG (1ull << 63)
#define VIA_TAG (1ull << 62)   /* with MOD_TAG: system code reached from exe+low bits */
static int s_via = 0;
static int s_all = 0;     /* XBOX_PROFILE=...,all: idle threads too */
static int s_full = 0;    /* XBOX_PROFILE=...,full: every site of a busy thread, not the first 60 */
static struct { DWORD64 lo, hi; } s_mods[512];
static int s_nmods;

static void list_modules(void)
{
    HMODULE mods[512];
    DWORD need = 0, i;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need)) return;
    for (i = 0; i < need / sizeof(HMODULE) && s_nmods < 512; i++) {
        MODULEINFO mi;
        if (GetModuleInformation(GetCurrentProcess(), mods[i], &mi, sizeof mi)) {
            s_mods[s_nmods].lo = (DWORD64)(uintptr_t)mi.lpBaseOfDll;
            s_mods[s_nmods].hi = s_mods[s_nmods].lo + mi.SizeOfImage;
            s_nmods++;
        }
    }
}

/* Inside the executable: the exact address. Elsewhere: the module, so a
 * driver or the kernel shows as one line. */
static DWORD64 site_key(DWORD64 rip, DWORD64 exe_lo, DWORD64 exe_hi)
{
    int i;
    if (rip >= exe_lo && rip < exe_hi) return rip;
    for (i = 0; i < s_nmods; i++)
        if (rip >= s_mods[i].lo && rip < s_mods[i].hi) return MOD_TAG | s_mods[i].lo;
    return MOD_TAG;                                  /* unknown */
}

/* Stall mode (XBOX_PROFILE=...,stall): every sample is also kept with its
 * time, and the report counts only samples inside the windows the renderer
 * marks as stalls (a present interval over 40 ms, see d3d8_device.c). */
#define TRACE_MAX (1u << 21)
typedef struct { LONGLONG t; DWORD64 key; unsigned short th; } TraceSample;
static TraceSample *s_trace;
static unsigned s_ntrace;
static int s_stall = 0;
static LONGLONG s_now;
#define STALL_MAX 4096
static LONGLONG s_stall_win[STALL_MAX][2];
static volatile LONG s_nstall;

void xbox_profile_note_stall(LONGLONG qpc_start, LONGLONG qpc_end)
{
    LONG i = InterlockedIncrement(&s_nstall) - 1;
    if (i < STALL_MAX) { s_stall_win[i][0] = qpc_start; s_stall_win[i][1] = qpc_end; }
}

static void record(ProfThread *t, DWORD64 key)
{
    if (s_stall && s_trace && s_ntrace < TRACE_MAX) {
        s_trace[s_ntrace].t = s_now;
        s_trace[s_ntrace].key = key;
        s_trace[s_ntrace].th = (unsigned short)(t - s_threads);
        s_ntrace++;
    }
    unsigned i;
    t->samples++;
    for (i = 0; i < t->nsites; i++)
        if (t->site[i].key == key) { t->site[i].n++; return; }
    if (t->nsites < MAX_SITES) {
        t->site[t->nsites].key = key;
        t->site[t->nsites].n = 1;
        t->nsites++;
    } else
        t->dropped++;
}

static int by_count(const void *a, const void *b)
{
    unsigned x = ((const unsigned *)a)[2], y = ((const unsigned *)b)[2];
    return x < y ? 1 : x > y ? -1 : 0;
}

static DWORD WINAPI prof_main(LPVOID arg)
{
    const char *e = (const char *)arg;
    double start = 20.0, secs = 10.0;
    DWORD self = GetCurrentThreadId(), t_end, last_scan = 0;
    HMODULE exe = GetModuleHandleW(NULL);
    MODULEINFO mi;
    DWORD64 exe_lo = 0, exe_hi = 0;
    LARGE_INTEGER f, w0, w1;
    int i;

    sscanf(e, "%lf,%lf", &start, &secs);
    {   /* XBOX_PROFILE=START,SECONDS,via[N]: attribute system time to the
         * Nth frame inside the executable (default 1, the direct caller). */
        const char *v = strstr(e, ",via");
        s_via = v ? (v[4] >= '1' && v[4] <= '9' ? v[4] - '0' : 1) : 0;
        s_all = strstr(e, ",all") != NULL;
        s_full = strstr(e, ",full") != NULL;
        s_stall = strstr(e, ",stall") != NULL;
        if (s_stall) s_trace = (TraceSample *)malloc(TRACE_MAX * sizeof *s_trace);
    }
    if (GetModuleInformation(GetCurrentProcess(), exe, &mi, sizeof mi)) {
        exe_lo = (DWORD64)(uintptr_t)mi.lpBaseOfDll;
        exe_hi = exe_lo + mi.SizeOfImage;
    }
    s_threads = (ProfThread *)calloc(MAX_THREADS, sizeof *s_threads);
    if (!s_threads) return 1;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    Sleep((DWORD)(start * 1000.0));

    list_modules();
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&w0);
    t_end = GetTickCount() + (DWORD)(secs * 1000.0);
    scan_threads(self);
    while ((LONG)(GetTickCount() - t_end) < 0) {
        if (GetTickCount() - last_scan > 500) { scan_threads(self); last_scan = GetTickCount(); }
        {
            LARGE_INTEGER qn;
            QueryPerformanceCounter(&qn);
            s_now = qn.QuadPart;
        }
        for (i = 0; i < s_nthreads; i++) {
            CONTEXT c;
            ProfThread *t = &s_threads[i];
            DWORD64 key = 0;
            int got = 0;
            if (SuspendThread(t->h) == (DWORD)-1) continue;
            memset(&c, 0, sizeof c);
            c.ContextFlags = s_via ? CONTEXT_FULL : CONTEXT_CONTROL;
            if (GetThreadContext(t->h, &c)) {
                key = site_key(c.Rip, exe_lo, exe_hi);
                /* Inside Windows or a driver: also name the executable's code
                 * that led there, by unwinding the suspended thread's stack
                 * with the x64 unwind tables (both the system DLLs and this
                 * MinGW executable carry them) to the first frame inside the
                 * executable. Diagnostic only: unwinding a suspended thread
                 * can in principle meet a lock that thread holds. */
                if ((key & MOD_TAG) && s_via) {
                    CONTEXT u = c;
                    int depth, hits = 0;
                    for (depth = 0; depth < 40; depth++) {
                        DWORD64 image = 0, est = 0;
                        PVOID hd = NULL;
                        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(u.Rip, &image, NULL);
                        if (f) {
                            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, u.Rip, f, &u, &hd, &est, NULL);
                        } else {
                            DWORD64 ret = 0;
                            SIZE_T got = 0;
                            if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)u.Rsp,
                                                   &ret, 8, &got) || got != 8) break;
                            u.Rip = ret;
                            u.Rsp += 8;
                        }
                        if (!u.Rip) break;
                        if (u.Rip >= exe_lo && u.Rip < exe_hi) {
                            key = MOD_TAG | VIA_TAG | (u.Rip - exe_lo);
                            if (++hits >= s_via) break;   /* the Nth frame in the executable */
                        }
                    }
                }
                got = 1;
            }
            ResumeThread(t->h);
            /* Counted once the thread runs again: with ,full a busy thread
             * has thousands of sites, and the search in record() would
             * otherwise keep it suspended. */
            if (got) record(t, key);
        }
        Sleep(1);
    }
    QueryPerformanceCounter(&w1);

    if (s_stall && s_trace) {
        /* Rebuild every thread's histogram from the samples inside stalls. */
        unsigned k;
        LONG nw = s_nstall < STALL_MAX ? s_nstall : STALL_MAX;
        for (i = 0; i < s_nthreads; i++) { s_threads[i].samples = 0; s_threads[i].nsites = 0; s_threads[i].dropped = 0; }
        s_stall = 0;
        for (k = 0; k < s_ntrace; k++) {
            LONG w;
            for (w = 0; w < nw; w++)
                if (s_trace[k].t >= s_stall_win[w][0] && s_trace[k].t <= s_stall_win[w][1]) break;
            if (w < nw) record(&s_threads[s_trace[k].th], s_trace[k].key);
        }
        fprintf(stderr, "[PROFILE] stall mode: %ld stalls marked, samples inside them only\n", (long)nw);
    }

    {
        double wall = (double)(w1.QuadPart - w0.QuadPart) / (double)f.QuadPart;
        fprintf(stderr, "[PROFILE] %.1f s window, %d threads, exe base 0x%llX\n",
                wall, s_nthreads, (unsigned long long)exe_lo);
        for (i = 0; i < s_nthreads; i++) {
            ProfThread *t = &s_threads[i];
            unsigned (*rows)[3];
            unsigned k, shown = 0;
            double cpu;
            t->cpu1 = thread_cpu(t->h);
            cpu = (double)(t->cpu1 - t->cpu0) / 1e7 / wall * 100.0;
            if (!t->samples) {
            fprintf(stderr, "[PROFILE] thread %d (core %d): no samples (%u empty, %u refused)\n", i, t->core, t->zero, t->lost);
            continue;
        }
            if (cpu < 2.0 && !s_all) continue;             /* idle threads, unless ,all */
            fprintf(stderr, "[PROFILE] thread %lu  cpu %.1f%%  samples %u\n",
                    (unsigned long)t->tid, cpu, t->samples);
            if (t->dropped)
                fprintf(stderr, "[PROFILE]   (%u samples at sites past the %u kept, not listed)\n",
                        t->dropped, (unsigned)MAX_SITES);
            rows =(unsigned (*)[3])malloc(t->nsites * sizeof *rows);
            if (!rows) continue;
            for (k = 0; k < t->nsites; k++) {
                rows[k][0] = (unsigned)(t->site[k].key & 0xFFFFFFFFu);
                rows[k][1] = (unsigned)(t->site[k].key >> 32);
                rows[k][2] = t->site[k].n;
            }
            qsort(rows, t->nsites, sizeof *rows, by_count);
            for (k = 0; k < t->nsites && shown < (cpu < 2.0 ? 8u : s_full ? MAX_SITES : 60u); k++, shown++) {
                DWORD64 key = ((DWORD64)rows[k][1] << 32) | rows[k][0];
                double pct = 100.0 * rows[k][2] / t->samples;
                if ((key & MOD_TAG) && (key & VIA_TAG)) {
                    fprintf(stderr, "[PROFILE]   %5.1f%%  system via exe+0x%08llX\n", pct,
                            (unsigned long long)(key & 0xFFFFFFFFull));
                } else if (key & MOD_TAG) {
                    char name[MAX_PATH] = "?";
                    if (key != MOD_TAG) GetModuleBaseNameA(GetCurrentProcess(),
                                                           (HMODULE)(uintptr_t)(key & ~MOD_TAG), name, sizeof name);
                    fprintf(stderr, "[PROFILE]   %5.1f%%  %s\n", pct, name);
                } else {
                    fprintf(stderr, "[PROFILE]   %5.1f%%  exe+0x%08llX\n", pct,
                            (unsigned long long)(key - exe_lo));
                }
            }
            free(rows);
        }
        fflush(stderr);
    }
    return 0;
}

void xbox_profile_start_from_env(void)
{
    static char spec[64];
    const char *e = getenv("XBOX_PROFILE");
    HANDLE h;
    if (!e || !e[0]) return;
    snprintf(spec, sizeof spec, "%s", e);
    h = CreateThread(NULL, 0, prof_main, spec, 0, NULL);
    if (h) CloseHandle(h);
}

#elif defined(__SWITCH__)

/* The Switch: threads that took a core through xbox_switch_thread_core (the
 * game, the pushbuffer pump, the Win32 threads) are registered here; the
 * sampler pauses each in turn (svcSetThreadActivity), reads its program
 * counter (svcGetThreadContext3) and lets it run again, about a thousand
 * times a second. The report names functions from "SSX Tricky.sym" next to
 * the .nro (nm's symbol list, written by the build), else gives offsets
 * into the .elf for addr2line. Same XBOX_PROFILE=START,SECONDS. */
#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define MAX_THREADS 32
#define MAX_SITES   16384               /* per thread, open addressing */

typedef struct {
    Handle   h;
    int      core;
    unsigned samples, lost, zero;
    uint64_t first_pc[3];
    unsigned nsites;
    struct { uint32_t off; unsigned n; } *site;
    /* (function the pc is in, link register): who called a leaf function */
    unsigned ncalls;
    struct { int32_t fn; uint32_t lr; unsigned n; } *call;
} SwProfThread;

extern char __start__[];
static uintptr_t sw_module_base(void);
extern int __system_argc;
extern char **__system_argv;

static SwProfThread s_sw[MAX_THREADS];
static int s_sw_n;
static Mutex s_sw_lock;
static int s_sw_on;                     /* XBOX_PROFILE set */

void xbox_profile_note_stall(long long qpc_start, long long qpc_end)
{ (void)qpc_start; (void)qpc_end; }

/* Called by every thread that takes a core (xbox_switch_thread_core). */
void xbox_profile_register_thread(int core)
{
    if (!s_sw_on) {
        const char *e = getenv("XBOX_PROFILE");
        if (!e || !e[0]) return;
        s_sw_on = 1;
    }
    mutexLock(&s_sw_lock);
    {
        /* A thread that moves again keeps its one entry, with its new core:
         * listed twice it was sampled twice, and showed up as two threads. */
        Handle h = threadGetCurHandle();
        int i;
        for (i = 0; i < s_sw_n && s_sw[i].h != h; i++) { }
        if (i < s_sw_n) s_sw[i].core = core;
        else if (s_sw_n < MAX_THREADS) {
            s_sw[s_sw_n].h = h;
            s_sw[s_sw_n].core = core;
            s_sw_n++;
        }
    }
    mutexUnlock(&s_sw_lock);
}

static void sw_record(SwProfThread *t, uint32_t off)
{
    unsigned i = (off * 2654435761u) & (MAX_SITES - 1), k;
    for (k = 0; k < MAX_SITES; k++, i = (i + 1) & (MAX_SITES - 1)) {
        if (t->site[i].n && t->site[i].off == off) { t->site[i].n++; return; }
        if (!t->site[i].n) {
            if (t->nsites >= MAX_SITES * 3 / 4) return;
            t->site[i].off = off;
            t->site[i].n = 1;
            t->nsites++;
            return;
        }
    }
}

static void sw_record_call(SwProfThread *t, int fn, uint32_t lr)
{
    unsigned i = ((uint32_t)fn * 40503u ^ lr * 2654435761u) & (MAX_SITES - 1), k;
    for (k = 0; k < MAX_SITES; k++, i = (i + 1) & (MAX_SITES - 1)) {
        if (t->call[i].n && t->call[i].fn == fn && t->call[i].lr == lr) { t->call[i].n++; return; }
        if (!t->call[i].n) {
            if (t->ncalls >= MAX_SITES * 3 / 4) return;
            t->call[i].fn = fn;
            t->call[i].lr = lr;
            t->call[i].n = 1;
            t->ncalls++;
            return;
        }
    }
}

typedef struct { uint32_t addr, size; char *name; } SwSym;  /* size 0: unknown */
static SwSym *s_syms;
static int s_nsyms;

static int sym_cmp(const void *a, const void *b)
{
    uint32_t x = ((const SwSym *)a)->addr, y = ((const SwSym *)b)->addr;
    return x < y ? -1 : x > y;
}

/* "ADDR [SIZE] T name" lines of nm, next to the .nro (W: weak functions). */
static void syms_load(void)
{
    char path[512], line[512];
    FILE *f;
    int cap = 0;
    const char *nro = __system_argc > 0 ? __system_argv[0] : NULL;
    const char *slash = nro ? strrchr(nro, '/') : NULL;
    static int loaded;
    if (loaded++ || !slash) return;
    snprintf(path, sizeof path, "%.*s/SSX Tricky.sym", (int)(slash - nro), nro);
    f = fopen(path, "r");
    if (!f) { fprintf(stderr, "[PROFILE] no %s: offsets only (addr2line -f -e ssx_tricky.elf)\n", path); return; }
    while (fgets(line, sizeof line, f)) {
        unsigned long long a, sz = 0;
        char type, name[400];
        if (sscanf(line, "%llx %llx %c %399s", &a, &sz, &type, name) != 4) {
            sz = 0;
            if (sscanf(line, "%llx %c %399s", &a, &type, name) != 3) continue;
        }
        if (type != 'T' && type != 't' && type != 'W' && type != 'w') continue;
        if (s_nsyms == cap) {
            SwSym *n = (SwSym *)realloc(s_syms, sizeof *n * (size_t)(cap = cap ? cap * 2 : 8192));
            if (!n) break;
            s_syms = n;
        }
        s_syms[s_nsyms].addr = (uint32_t)a;
        s_syms[s_nsyms].size = (uint32_t)sz;
        s_syms[s_nsyms].name = strdup(name);
        s_nsyms++;
    }
    fclose(f);
    qsort(s_syms, (size_t)s_nsyms, sizeof *s_syms, sym_cmp);
}

static int sym_find(uint32_t off)
{
    int lo = 0, hi = s_nsyms - 1, best = -1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (s_syms[m].addr <= off) { best = m; lo = m + 1; } else hi = m - 1;
    }
    return best;
}

typedef struct { uint32_t key; unsigned n; } SwRow;
static int row_cmp(const void *a, const void *b)
{
    unsigned x = ((const SwRow *)a)->n, y = ((const SwRow *)b)->n;
    return x < y ? 1 : x > y ? -1 : 0;
}

/* The functions the link register points into, for samples in function k:
 * for a leaf function (no frame of its own, LR untouched) its callers. A
 * function that calls others shows itself here, and is left out. */
static void sw_report_callers(const SwProfThread *t, int k, unsigned total)
{
    SwRow rows[64];
    unsigned j, nr = 0, r, shown = 0;
    if (!t->call) return;
    for (j = 0; j < MAX_SITES; j++) {
        int c;
        uint32_t key;
        if (!t->call[j].n || t->call[j].fn != k) continue;
        c = sym_find(t->call[j].lr);
        key = c >= 0 ? (uint32_t)c : 0xFFFFFFFFu;
        for (r = 0; r < nr && rows[r].key != key; r++) { }
        if (r == nr) { if (nr == 64) continue; rows[nr].key = key; rows[nr].n = 0; nr++; }
        rows[r].n += t->call[j].n;
    }
    qsort(rows, nr, sizeof *rows, row_cmp);
    for (j = 0; j < nr && shown < 4; j++) {
        double pc = 100.0 * rows[j].n / total;
        if (pc < 5.0) break;
        if (rows[j].key == (uint32_t)k) continue;       /* not a leaf: LR is its own */
        fprintf(stderr, "[PROFILE]            %3.0f%% from %s\n", pc,
                rows[j].key == 0xFFFFFFFFu ? "(outside the program)" : s_syms[rows[j].key].name);
        shown++;
    }
}

static void sw_report(double secs)
{
    static const char *const role[3] = { "game", "renderer (pushbuffer pump)", "other" };
    int i;
    syms_load();
    fprintf(stderr, "[PROFILE] %.1f s, %d threads%s\n", secs, s_sw_n, s_nsyms ? "" : " (offsets into ssx_tricky.elf)");
    for (i = 0; i < s_sw_n; i++) {
        SwProfThread *t = &s_sw[i];
        SwRow *rows;
        unsigned j, nr = 0, shown = 0;
        if (!t->samples) {
            fprintf(stderr, "[PROFILE] thread %d (core %d): no samples (%u empty, %u refused)\n", i, t->core, t->zero, t->lost);
            continue;
        }
        rows = (SwRow *)calloc(t->nsites ? t->nsites : 1, sizeof *rows);
        if (!rows) continue;
        for (j = 0; j < MAX_SITES; j++) {
            unsigned r;
            uint32_t key;
            if (!t->site[j].n) continue;
            key = t->site[j].off;
            if (s_nsyms) {
                int k = key != 0xFFFFFFFFu ? sym_find(key) : -1;
                /* past the last function: not the program's code */
                if (k == s_nsyms - 1 && key - s_syms[k].addr > 0x10000) k = -1;
                /* past the end of the function it follows: code with no
                 * symbol of its own, counted apart rather than lent a name */
                if (k >= 0 && s_syms[k].size && key - s_syms[k].addr >= s_syms[k].size)
                    key = 0x80000000u | (uint32_t)k;
                else
                    key = k >= 0 ? (uint32_t)k : 0xFFFFFFFFu;
            }
            for (r = 0; r < nr && rows[r].key != key; r++) { }
            if (r == nr) { rows[nr].key = key; rows[nr].n = 0; nr++; }
            rows[r].n += t->site[j].n;
        }
        qsort(rows, nr, sizeof *rows, row_cmp);
        fprintf(stderr, "[PROFILE] thread %d (core %d, %s): %u samples (%u empty, %u refused), program at 0x%lx, first pc 0x%lx 0x%lx 0x%lx\n",
                i, t->core, t->core >= 0 && t->core < 3 ? role[t->core] : "?", t->samples, t->zero, t->lost,
                (unsigned long)sw_module_base(), (unsigned long)t->first_pc[0],
                (unsigned long)t->first_pc[1], (unsigned long)t->first_pc[2]);
        for (j = 0; j < nr && shown < 30; j++) {
            double pc = 100.0 * rows[j].n / t->samples;
            if (pc < 0.5) break;
            if (s_nsyms && rows[j].key == 0xFFFFFFFFu)
                fprintf(stderr, "[PROFILE]   %5.1f%%  (outside the program)\n", pc);
            else if (s_nsyms && (rows[j].key & 0x80000000u))
                fprintf(stderr, "[PROFILE]   %5.1f%%  (no symbol, after %s)\n", pc, s_syms[rows[j].key & 0x7FFFFFFFu].name);
            else if (s_nsyms) {
                fprintf(stderr, "[PROFILE]   %5.1f%%  %s\n", pc, s_syms[rows[j].key].name);
                if (shown < 8) sw_report_callers(t, (int)rows[j].key, rows[j].n);
            }
            else
                fprintf(stderr, "[PROFILE]   %5.1f%%  0x%08X\n", pc, rows[j].key);
            shown++;
        }
        free(rows);
    }
    fflush(stderr);
}

/* Where the program's code starts: the start of the memory block that holds
 * this function (the .nro's code segment begins at the module's base).
 * __start__ reads back as 0 in the .nro. */
static uintptr_t sw_module_base(void)
{
    MemoryInfo mi;
    u32 pi;
    if (R_SUCCEEDED(svcQueryMemory(&mi, &pi, (u64)(uintptr_t)&sw_module_base)))
        return (uintptr_t)mi.addr;
    return (uintptr_t)__start__;
}

static void sw_prof_main(void *arg)
{
    const char *e = (const char *)arg;
    double start = 20.0, secs = 10.0;
    u64 t0, t1, f = armGetSystemTickFreq();
    uintptr_t base = sw_module_base();
    int i;
    sscanf(e, "%lf,%lf", &start, &secs);
    svcSleepThread((s64)(start * 1e9));
    syms_load();                        /* names the callers as it samples */
    for (i = 0; i < s_sw_n; i++) {
        s_sw[i].site = calloc(MAX_SITES, sizeof *s_sw[i].site);
        if (s_nsyms) s_sw[i].call = calloc(MAX_SITES, sizeof *s_sw[i].call);
    }
    fprintf(stderr, "[PROFILE] sampling %d threads for %.1f s\n", s_sw_n, secs);
    t0 = armGetSystemTick();
    while ((double)(armGetSystemTick() - t0) / (double)f < secs) {
        for (i = 0; i < s_sw_n; i++) {
            SwProfThread *t = &s_sw[i];
            ThreadContext ctx;
            if (!t->site) continue;
            if (R_FAILED(svcSetThreadActivity(t->h, ThreadActivity_Paused))) { t->lost++; continue; }
            /* The pause takes effect when the thread next leaves its core;
             * until then the context reads back empty: ask again. */
            int tries = 0;
            Result rc;
            while (R_SUCCEEDED(rc = svcGetThreadContext3(&ctx, t->h)) && !ctx.pc.x && ++tries < 20)
                svcSleepThread(20000);
            if (R_SUCCEEDED(rc)) {
                svcSetThreadActivity(t->h, ThreadActivity_Runnable);
                if (!ctx.pc.x) { t->zero++; continue; }
                if (t->samples < 3) t->first_pc[t->samples] = ctx.pc.x;
                t->samples++;
                sw_record(t, ctx.pc.x - base < 0x100000000ull ? (uint32_t)(ctx.pc.x - base) : 0xFFFFFFFFu);
                if (t->call && ctx.pc.x - base < 0x100000000ull && ctx.lr - base < 0x100000000ull)
                    sw_record_call(t, sym_find((uint32_t)(ctx.pc.x - base)), (uint32_t)(ctx.lr - base));
            } else {
                svcSetThreadActivity(t->h, ThreadActivity_Runnable);
                t->lost++;
            }
        }
        svcSleepThread(1000000);
    }
    t1 = armGetSystemTick();
    sw_report((double)(t1 - t0) / (double)f);
}

void xbox_profile_start_from_env(void)
{
    static char spec[64];
    static Thread th;
    const char *e = getenv("XBOX_PROFILE");
    if (!e || !e[0]) return;
    snprintf(spec, sizeof spec, "%s", e);
    /* above every game thread, on the core the game leaves free */
    if (R_SUCCEEDED(threadCreate(&th, sw_prof_main, spec, NULL, 0x10000, 0x2A, 2)))
        threadStart(&th);
}

#else /* !_WIN32 && !__SWITCH__ */

/* The sampler suspends threads and reads their contexts through the Win32
 * debugging API; there is no equivalent here, so XBOX_PROFILE is ignored. */
void xbox_profile_note_stall(long long qpc_start, long long qpc_end)
{ (void)qpc_start; (void)qpc_end; }
void xbox_profile_start_from_env(void) { }

#endif /* _WIN32 / __SWITCH__ */
