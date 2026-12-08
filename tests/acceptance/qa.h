/* E-QA independent acceptance harness (Phase 02). Owner: E-QA (tests/acceptance). Not production code.
 *
 * Every check reports exactly one outcome:
 *   PASS     behaviour verified against contract v1.0.0
 *   FAIL     implemented behaviour contradicts the contract (a real defect, or a G0 finding still open)
 *   BLOCKED  the service under test returns BBF_E_NOT_IMPLEMENTED (or a fail-closed stub makes the check
 *            undecidable); nothing is claimed
 *   OPEN     the contract is ambiguous/undecided for this behaviour (a filed finding id is named); the observed
 *            behaviour is printed, nothing is claimed either way until A/D decide
 * Exit code: any FAIL -> 1; else any BLOCKED or OPEN -> QA_SKIP_CODE (CTest "Skipped", never "Passed"); else 0.
 * QA_SKIP_CODE is 79 because 77 is reserved by bbf_crash_point().
 * QA_STRICT (set by CMake when the suite's real implementation source is present in the tree): BLOCKED is reported
 * as FAIL, so an implemented service can never regress into a silent CTest "Skipped". OPEN stays a skip.
 */
#ifndef BB_QA_H
#define BB_QA_H
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#include <process.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif
#include "bbf/bbf_core.h"

#define QA_SKIP_CODE 79

typedef struct qa_ctx { const char *suite; int pass, fail, blocked, open, unavail; } qa_ctx;
static qa_ctx qa_g;

#if defined(__GNUC__)
#define QA_FMT(a, b) __attribute__((format(printf, a, b)))
#define QA_UNUSED __attribute__((unused))
#else
#define QA_FMT(a, b)
#define QA_UNUSED
#endif

static QA_UNUSED void qa_vreport(const char *tag, const char *id, const char *fmt, va_list ap) {
    printf("[%s] %s/%s: ", tag, qa_g.suite, id);
    vprintf(fmt, ap);
    printf("\n");
    fflush(stdout);
}
static QA_UNUSED QA_FMT(2, 3) void qa_pass(const char *id, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); qa_vreport("PASS", id, fmt, ap); va_end(ap); qa_g.pass++;
}
static QA_UNUSED QA_FMT(2, 3) void qa_fail(const char *id, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); qa_vreport("FAIL", id, fmt, ap); va_end(ap); qa_g.fail++;
}
static QA_UNUSED QA_FMT(2, 3) void qa_blocked(const char *id, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); qa_vreport("BLOCKED", id, fmt, ap); va_end(ap); qa_g.blocked++;
}
/* UNAVAILABLE-BY-CONFIG: the build configuration deliberately excludes the implementation (e.g. stub build without
 * Monocypher). Never a pass, never converted by strict mode, suite exits 79 (CTest Skipped) unless something FAILED.
 * Use only when the configuration is known from CMake (never inferred from the service's own answer). */
static QA_UNUSED QA_FMT(2, 3) void qa_unavailable(const char *id, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); qa_vreport("UNAVAILABLE-BY-CONFIG", id, fmt, ap); va_end(ap); qa_g.unavail++;
}
static QA_UNUSED QA_FMT(2, 3) void qa_open(const char *id, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); qa_vreport("OPEN", id, fmt, ap); va_end(ap); qa_g.open++;
}
/* PASS when cond, else FAIL. Returns cond. */
static QA_UNUSED QA_FMT(3, 4) int qa_expect(const char *id, int cond, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    qa_vreport(cond ? "PASS" : "FAIL", id, fmt, ap);
    va_end(ap);
    if (cond) qa_g.pass++; else qa_g.fail++;
    return cond;
}
/* Expect an exact status. A NOT_IMPLEMENTED result (when not the expected value) is BLOCKED, never FAIL/PASS. */
static QA_UNUSED int qa_expect_status(const char *id, int got, int want, const char *what) {
    if (got == want) { qa_pass(id, "%s -> %s", what, bbf_status_name(got)); return 1; }
    if (got == BBF_E_NOT_IMPLEMENTED) { qa_blocked(id, "%s: service not implemented (BBF_E_NOT_IMPLEMENTED)", what); return 0; }
    qa_fail(id, "%s -> %s, expected %s", what, bbf_status_name(got), bbf_status_name(want));
    return 0;
}
/* Gate: returns 1 when the service is usable. NOT_IMPLEMENTED blocks every listed dependent check. */
static QA_UNUSED int qa_gate(const char *id, int status, const char *what, const char *dependents) {
    if (status == BBF_OK) { qa_pass(id, "%s available", what); return 1; }
    if (status == BBF_E_NOT_IMPLEMENTED) {
        qa_blocked(id, "%s not implemented; dependent checks not run: %s", what, dependents);
        return 0;
    }
    qa_fail(id, "%s failed with %s; dependent checks not run: %s", what, bbf_status_name(status), dependents);
    return 0;
}
static QA_UNUSED void qa_begin(const char *suite) {
    qa_g.suite = suite; qa_g.pass = qa_g.fail = qa_g.blocked = qa_g.open = qa_g.unavail = 0;
    printf("== E-QA acceptance suite %s (contract %s, platform build %s)\n", suite, BBF_CONTRACT_VERSION,
           bbf_build() ? bbf_build()->platform : "?");
}
static QA_UNUSED int qa_end(void) {
#if defined(QA_STRICT) && QA_STRICT
    if (qa_g.blocked) {
        printf("[FAIL] %s/STRICT: %d BLOCKED check(s) in a suite whose implementation is present; a delivered service "
               "must not return NOT_IMPLEMENTED\n", qa_g.suite, qa_g.blocked);
        qa_g.fail++;
    }
#endif
    printf("QA-SUMMARY suite=%s pass=%d fail=%d blocked=%d open=%d unavailable_by_config=%d verdict=%s\n", qa_g.suite,
           qa_g.pass, qa_g.fail, qa_g.blocked, qa_g.open, qa_g.unavail,
           qa_g.fail ? "FAIL" : ((qa_g.blocked || qa_g.open) ? "BLOCKED" : (qa_g.unavail ? "UNAVAILABLE-BY-CONFIG" : "PASS")));
    fflush(stdout);
    return qa_g.fail ? 1 : ((qa_g.blocked || qa_g.open || qa_g.unavail) ? QA_SKIP_CODE : 0);
}

/* ---- test-side OS helpers (independent of src/platform, which is itself under test) */
static QA_UNUSED void qa_sleep_ms(int ms) {
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec ts; ts.tv_sec = ms / 1000; ts.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&ts, NULL);
#endif
}
static QA_UNUSED double qa_wall(void) {
#if defined(_WIN32)
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + ts.tv_nsec / 1e9;
#endif
}
/* process CPU seconds (user + kernel) */
static QA_UNUSED double qa_cpu(void) {
#if defined(_WIN32)
    FILETIME c, e, k, u; ULARGE_INTEGER kk, uu;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return -1.0;
    kk.LowPart = k.dwLowDateTime; kk.HighPart = k.dwHighDateTime;
    uu.LowPart = u.dwLowDateTime; uu.HighPart = u.dwHighDateTime;
    return (double)(kk.QuadPart + uu.QuadPart) / 1e7;
#else
    struct timespec ts; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts); return (double)ts.tv_sec + ts.tv_nsec / 1e9;
#endif
}
static QA_UNUSED int qa_mkdir(const char *p) {
#if defined(_WIN32)
    return _mkdir(p);
#else
    return mkdir(p, 0700);
#endif
}
/* fresh directory under the system temp root: <tmp>/bbqa-<suite>-<pid>-<n>-<tag> */
static QA_UNUSED int qa_tmpdir(char *out, size_t cap, const char *tag) {
    static int n = 0;
    const char *base = getenv("TEMP");
    int pid;
    if (!base) base = getenv("TMPDIR");
    if (!base) base = getenv("TMP");
    if (!base) base = "/tmp";
#if defined(_WIN32)
    pid = _getpid();
#else
    pid = (int)getpid();
#endif
    if ((size_t)snprintf(out, cap, "%s/bbqa-%s-%d-%d-%s", base, qa_g.suite, pid, ++n, tag) >= cap) return -1;
    return qa_mkdir(out) == 0 ? 0 : -1;
}
/* UTF-8 path fopen: on Windows the CRT fopen() uses the ANSI code page, so UTF-8 paths are converted to UTF-16
 * (QA fix 2026-12-08: v1 used narrow fopen; Persian paths silently missed on Windows) */
static QA_UNUSED FILE *qa_fopen(const char *path, const char *mode) {
#if defined(_WIN32)
    wchar_t wp[1024], wm[8]; int i;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wp, 1024)) return NULL;
    for (i = 0; mode[i] && i < 7; i++) wm[i] = (wchar_t)mode[i];
    wm[i] = 0;
    return _wfopen(wp, wm);
#else
    return fopen(path, mode);
#endif
}
static QA_UNUSED int qa_write(const char *path, const void *d, size_t n) {
    FILE *f = qa_fopen(path, "wb"); size_t w;
    if (!f) return -1;
    w = fwrite(d, 1, n, f);
    return (fclose(f) == 0 && w == n) ? 0 : -1;
}
static QA_UNUSED int qa_file_exists(const char *path) {
    FILE *f = qa_fopen(path, "rb"); if (!f) return 0; fclose(f); return 1;
}
/* reads a whole file; caller free()s */
static QA_UNUSED char *qa_read(const char *path, size_t *len) {
    FILE *f = qa_fopen(path, "rb"); char *b; long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0) { fclose(f); return NULL; }
    rewind(f);
    b = (char *)malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[n] = 0; if (len) *len = (size_t)n; }
    return b;
}
/* run fn(arg) on a fresh OS thread and join it (test-side, independent of bbf_thread_*) */
typedef struct qa_thr { void (*fn)(void *); void *arg; } qa_thr;
#if defined(_WIN32)
static DWORD WINAPI qa_thr_main(LPVOID p) { qa_thr *t = (qa_thr *)p; t->fn(t->arg); return 0; }
static QA_UNUSED int qa_run_thread(void (*fn)(void *), void *arg) {
    qa_thr t; HANDLE h; t.fn = fn; t.arg = arg;
    h = CreateThread(NULL, 0, qa_thr_main, &t, 0, NULL);
    if (!h) return -1;
    WaitForSingleObject(h, INFINITE); CloseHandle(h); return 0;
}
#else
#include <pthread.h>
static void *qa_thr_main(void *p) { qa_thr *t = (qa_thr *)p; t->fn(t->arg); return NULL; }
static QA_UNUSED int qa_run_thread(void (*fn)(void *), void *arg) {
    qa_thr t; pthread_t h; t.fn = fn; t.arg = arg;
    if (pthread_create(&h, NULL, qa_thr_main, &t) != 0) return -1;
    return pthread_join(h, NULL) == 0 ? 0 : -1;
}
#endif
/* start/join pair for concurrent tests (test-side OS threads) */
typedef struct qa_thread_t { qa_thr t;
#if defined(_WIN32)
    HANDLE h;
#else
    pthread_t h;
#endif
} *qa_thread_t;
static QA_UNUSED qa_thread_t qa_thread_start(void (*fn)(void *), void *arg) {
    qa_thread_t x = (qa_thread_t)calloc(1, sizeof *x);
    if (!x) return NULL;
    x->t.fn = fn; x->t.arg = arg;
#if defined(_WIN32)
    x->h = CreateThread(NULL, 0, qa_thr_main, &x->t, 0, NULL);
    if (!x->h) { free(x); return NULL; }
#else
    if (pthread_create(&x->h, NULL, qa_thr_main, &x->t) != 0) { free(x); return NULL; }
#endif
    return x;
}
static QA_UNUSED void qa_thread_join(qa_thread_t x) {
    if (!x) return;
#if defined(_WIN32)
    WaitForSingleObject(x->h, INFINITE); CloseHandle(x->h);
#else
    pthread_join(x->h, NULL);
#endif
    free(x);
}
/* run this executable again with one extra argument; returns 0 on normal exit (code in *code), 1 when it was
 * terminated abnormally (signal / abort), -1 when it could not be started */
#if defined(_WIN32)
static QA_UNUSED int qa_spawn_self(const char *self, const char *arg, int *code) {
    intptr_t r = _spawnl(_P_WAIT, self, self, arg, (const char *)NULL);
    if (r == -1) return -1;
    *code = (int)r;
    return (r == 3 || (unsigned)r >= 0xC0000000u) ? 1 : 0;   /* abort() exits 3; NTSTATUS crash codes */
}
#else
#include <sys/wait.h>
static QA_UNUSED int qa_spawn_self(const char *self, const char *arg, int *code) {
    pid_t p = fork(); int st = 0;
    if (p < 0) return -1;
    if (p == 0) { execl(self, self, arg, (char *)NULL); _exit(127); }
    if (waitpid(p, &st, 0) < 0) return -1;
    if (WIFSIGNALED(st)) { *code = WTERMSIG(st); return 1; }
    *code = WEXITSTATUS(st); return 0;
}
#endif
#endif
