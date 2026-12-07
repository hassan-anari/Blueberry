/* Platform seam — G0 subset. Owner: A-CORE.
 * Implemented at G0: init/main-thread record, platform tag, monotonic + wall clock, crash point, URL policy (pure).
 * Everything else returns BBF_E_NOT_IMPLEMENTED / NULL until A1 ports PR #9 src/core/bbf_platform.c + bbf_net.c
 * (@ e078bf7) with UTF-8 -> UTF-16 Win32 W APIs, condition variables and disk-space queries.
 * URL policy provenance: PR #9 src/core/bbf_net.c bbf_net_url_policy (loopback-only http, https via a registered
 * transport); change: https without a transport returns BBF_E_UNAVAILABLE (PR #9: BBF_E_UNSUPPORTED). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00   /* Windows 10 API surface; minimum supported OS is an open owner decision (PH02-DEC-008) */
#endif
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

#define NI BBF_E_NOT_IMPLEMENTED

/* ------------------------------------------------------------------ init, identity, time */
#if defined(_WIN32)
static DWORD g_main_tid;
static int g_main_set;
#else
static pthread_t g_main_tid;
static int g_main_set;
#endif

int bbf_platform_init(bbf_error *err) {
#if defined(_WIN32)
    g_main_tid = GetCurrentThreadId();
#else
    g_main_tid = pthread_self();
#endif
    g_main_set = 1;
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_thread_is_main(void) {
    if (!g_main_set) return 0;
#if defined(_WIN32)
    return GetCurrentThreadId() == g_main_tid;
#else
    return pthread_equal(pthread_self(), g_main_tid) ? 1 : 0;
#endif
}

const char *bbf_platform_tag(void) {
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    return "windows-x64";
#elif defined(_WIN32) && (defined(_M_ARM64) || defined(__aarch64__))
    return "windows-arm64";
#elif defined(__linux__) && defined(__x86_64__)
    return "linux-x64";
#elif defined(__linux__) && defined(__aarch64__)
    return "linux-arm64";
#else
    return "unknown";
#endif
}

double bbf_now(void) {
#if defined(_WIN32)
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}

int64_t bbf_unix_ms(void) {
#if defined(_WIN32)
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (int64_t)((u.QuadPart - 116444736000000000ULL) / 10000ULL);
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}

void bbf_sleep_ms(int ms) {
    if (ms < 0) ms = 0;
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    {
        struct timespec ts;
        ts.tv_sec = ms / 1000;
        ts.tv_nsec = (long)(ms % 1000) * 1000000L;
        nanosleep(&ts, NULL);
    }
#endif
}

void bbf_crash_point(const char *point) {
    const char *at = getenv("BBF_CRASH_AT");
    if (at && point && strcmp(at, point) == 0) {
        fflush(NULL);
        _Exit(77);
    }
}

/* ------------------------------------------------------------------ network policy (pure) */
static const bbf_transport *g_transport;

int bbf_net_set_transport(const bbf_transport *t) {
    if (t && (t->abi != 1 || t->size < (uint32_t)sizeof(bbf_transport) || !t->download)) return BBF_E_INCOMPATIBLE;
    g_transport = t;
    return BBF_OK;
}

static int is_loopback(const char *host, size_t n) {
    return (n == 9 && !strncmp(host, "127.0.0.1", 9)) || (n == 9 && !strncmp(host, "localhost", 9)) ||
           (n == 5 && !strncmp(host, "[::1]", 5));
}

int bbf_net_url_policy(const char *url, bbf_error *err) {
    if (!url || !*url) return bbf_err(err, BBF_E_ARG, "net", "no URL");
    if (!strncmp(url, "https://", 8)) {
        if (!g_transport)
            return bbf_err(err, BBF_E_UNAVAILABLE, "net", "https:// needs the production transport (WinHTTP), not linked in this build");
        return BBF_OK;
    }
    if (!strncmp(url, "http://", 7)) {
        const char *h = url + 7;
        size_t n = 0;
        if (*h == '[') { while (h[n] && h[n] != ']') n++; if (h[n] == ']') n++; }
        else while (h[n] && h[n] != ':' && h[n] != '/' && h[n] != '?' && h[n] != '#' && h[n] != '@') n++;
        if (h[n] == '@') return bbf_err(err, BBF_E_FORBIDDEN, "net", "credentials in URL refused");
        if (!n) return bbf_err(err, BBF_E_ARG, "net", "bad URL %s", url);
        if (!is_loopback(h, n))
            return bbf_err(err, BBF_E_FORBIDDEN, "net", "plain http:// is only allowed for the loopback fixture source");
        return BBF_OK;
    }
    if (strstr(url, "://")) return bbf_err(err, BBF_E_UNSUPPORTED, "net", "unsupported URL scheme");
    return BBF_OK;   /* local path (offline import) */
}

int bbf_net_available(void) { return 0; }   /* G0: unknown -> report unavailable, never assume network */

/* ------------------------------------------------------------------ not implemented in G0 (A1) */
bbf_thread *bbf_thread_start(void (*fn)(void *), void *arg) { (void)fn; (void)arg; return NULL; }
int bbf_thread_join(bbf_thread *t) { return t ? NI : BBF_E_ARG; }
bbf_mutex *bbf_mutex_new(void) { return NULL; }
void bbf_mutex_lock(bbf_mutex *m) { (void)m; }
void bbf_mutex_unlock(bbf_mutex *m) { (void)m; }
void bbf_mutex_free(bbf_mutex *m) { (void)m; }
bbf_cond *bbf_cond_new(void) { return NULL; }
int bbf_cond_wait(bbf_cond *c, bbf_mutex *m, int timeout_ms) { (void)m; (void)timeout_ms; return c ? NI : BBF_E_ARG; }
void bbf_cond_signal(bbf_cond *c) { (void)c; }
void bbf_cond_broadcast(bbf_cond *c) { (void)c; }
void bbf_cond_free(bbf_cond *c) { (void)c; }
void *bbf_dl_open(const char *path, bbf_error *err) { (void)path; bbf_err(err, NI, "platform", "dynamic loading not implemented in G0"); return NULL; }
void *bbf_dl_sym(void *lib, const char *name) { (void)lib; (void)name; return NULL; }
int bbf_dl_close(void *lib) { return lib ? NI : BBF_E_ARG; }
int bbf_dl_is_loaded(const char *basename) { (void)basename; return 0; }
int bbf_mkdirs(const char *path) { (void)path; return NI; }
int bbf_rmtree(const char *path) { (void)path; return NI; }
int bbf_exists(const char *path) { (void)path; return 0; }
int bbf_rename(const char *src, const char *dst) { (void)src; (void)dst; return NI; }
int bbf_remove(const char *path) { (void)path; return NI; }
int bbf_read_file(const char *path, char **data, size_t *len) { (void)path; if (data) *data = NULL; if (len) *len = 0; return NI; }
int bbf_write_file_atomic(const char *path, const void *data, size_t len) { (void)path; (void)data; (void)len; return NI; }
int bbf_path_join(char *out, size_t cap, const char *a, const char *b) { (void)a; (void)b; if (out && cap) out[0] = 0; return NI; }
int bbf_disk_free_bytes(const char *path, uint64_t *free_bytes) { (void)path; if (free_bytes) *free_bytes = 0; return NI; }
int bbf_temp_cleanup(const char *temp_root, int64_t max_age_s) { (void)temp_root; (void)max_age_s; return NI; }
int bbf_paths_init(bbf_paths *p, const char *base, bbf_error *err) {
    (void)base;
    if (p) memset(p, 0, sizeof *p);
    return bbf_err(err, NI, "platform", "data roots not implemented in G0");
}
const char *bbf_root(const bbf_paths *p, bbf_root_kind k) {
    if (!p || (int)k < 0 || k >= BBF_ROOT_COUNT) return "";
    return p->root[k];
}
const char *bbf_exe_dir(void) { return ""; }
int bbf_fault_set(bbf_fault f, const char *path_prefix, int64_t arg) { (void)f; (void)path_prefix; (void)arg; return NI; }
void bbf_fault_clear_all(void) { }
int bbf_proc_stats_get(bbf_proc_stats *s) {
    if (!s) return BBF_E_ARG;
    if (s->size < (uint32_t)sizeof *s) return BBF_E_INCOMPATIBLE;
    return NI;
}
