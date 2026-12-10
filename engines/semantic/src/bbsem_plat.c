/* J-SEMANTIC component-private platform layer. See bbsem_plat.h. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#endif
#include "bbsem_plat.h"
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifndef BBSEM_RULES_ONLY
#include <psapi.h>
#endif

static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (!w) return NULL;
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n); else w[0] = 0;
    return w;
}
#ifndef BBSEM_RULES_ONLY
void *bbsem_dl_open(const char *path, char *err, size_t err_len) {
    /* LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR requires an absolute path (a relative one fails with ERROR_INVALID_PARAMETER,
     * Windows CI run 48355804859): resolve it and use backslashes before loading. */
    wchar_t *w = wide(path), *full = NULL; DWORD n; HMODULE h = NULL;
    if (w) {
        wchar_t *q; for (q = w; *q; q++) if (*q == L'/') *q = L'\\';
        n = GetFullPathNameW(w, 0, NULL, NULL);
        if (n && (full = (wchar_t *)malloc(sizeof(wchar_t) * n)) != NULL && GetFullPathNameW(w, n, full, NULL) < n)
            h = LoadLibraryExW(full, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        else SetLastError(ERROR_BAD_PATHNAME);
    }
    n = h ? 0 : GetLastError();
    free(full); free(w);
    if (!h && err && err_len) snprintf(err, err_len, "LoadLibrary failed: error %lu", (unsigned long)n);
    return (void *)h;
}
void *bbsem_dl_sym(void *lib, const char *name) { return lib ? (void *)GetProcAddress((HMODULE)lib, name) : NULL; }
int bbsem_dl_verify(void *lib, const char *path, char *got, size_t got_len) {
    wchar_t *w = wide(path), mod[2048], full[2048], *base, *q; HMODULE byname; int ok = 0;
    if (got && got_len) got[0] = 0;
    if (!w || !lib) { free(w); return 0; }
    for (q = w; *q; q++) if (*q == L'/') *q = L'\\';
    if (!GetFullPathNameW(w, 2048, full, NULL) || !GetModuleFileNameW((HMODULE)lib, mod, 2048)) { free(w); return 0; }
    base = wcsrchr(full, L'\\'); base = base ? base + 1 : full;
    byname = GetModuleHandleW(base);
    ok = _wcsicmp(mod, full) == 0 && byname == (HMODULE)lib;
    if (got && got_len) {
        wchar_t actual[2048];
        if (!byname || !GetModuleFileNameW(byname, actual, 2048)) wcscpy(actual, L"(not resolvable by name)");
        WideCharToMultiByte(CP_UTF8, 0, ok ? mod : actual, -1, got, (int)got_len, NULL, NULL);
    }
    free(w);
    return ok;
}
void bbsem_dl_close(void *lib) { if (lib) FreeLibrary((HMODULE)lib); }
#else /* BBSEM_RULES_ONLY: no dynamic loading in the Rules-only build linked into bb.subtitle */
void *bbsem_dl_open(const char *path, char *err, size_t err_len) { (void)path; if (err && err_len) snprintf(err, err_len, "Rules-only build: no dynamic loading"); return NULL; }
void *bbsem_dl_sym(void *lib, const char *name) { (void)lib; (void)name; return NULL; }
int bbsem_dl_verify(void *lib, const char *path, char *got, size_t got_len) { (void)lib; (void)path; if (got && got_len) got[0] = 0; return -1; }
void bbsem_dl_close(void *lib) { (void)lib; }
#endif

struct bbsem_thread { HANDLE h; void (*fn)(void *); void *arg; };
static DWORD WINAPI thr_main(LPVOID p) { struct bbsem_thread *t = (struct bbsem_thread *)p; t->fn(t->arg); return 0; }
bbsem_thread *bbsem_thread_start(void (*fn)(void *), void *arg) {
    struct bbsem_thread *t = (struct bbsem_thread *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->fn = fn; t->arg = arg;
    t->h = CreateThread(NULL, 8u << 20, thr_main, t, 0, NULL);
    if (!t->h) { free(t); return NULL; }
    return t;
}
void bbsem_thread_join(bbsem_thread *t) { if (!t) return; WaitForSingleObject(t->h, INFINITE); CloseHandle(t->h); free(t); }
uint64_t bbsem_thread_self_id(void) { return (uint64_t)GetCurrentThreadId(); }

struct bbsem_mutex { CRITICAL_SECTION cs; };
bbsem_mutex *bbsem_mutex_new(void) { bbsem_mutex *m = (bbsem_mutex *)calloc(1, sizeof *m); if (m) InitializeCriticalSection(&m->cs); return m; }
void bbsem_mutex_lock(bbsem_mutex *m) { EnterCriticalSection(&m->cs); }
void bbsem_mutex_unlock(bbsem_mutex *m) { LeaveCriticalSection(&m->cs); }
void bbsem_mutex_free(bbsem_mutex *m) { if (m) { DeleteCriticalSection(&m->cs); free(m); } }

struct bbsem_cond { CONDITION_VARIABLE cv; };
bbsem_cond *bbsem_cond_new(void) { bbsem_cond *c = (bbsem_cond *)calloc(1, sizeof *c); if (c) InitializeConditionVariable(&c->cv); return c; }
int bbsem_cond_wait(bbsem_cond *c, bbsem_mutex *m, int timeout_ms) {
    if (SleepConditionVariableCS(&c->cv, &m->cs, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms)) return 0;
    return GetLastError() == ERROR_TIMEOUT ? 1 : 0;
}
void bbsem_cond_broadcast(bbsem_cond *c) { WakeAllConditionVariable(&c->cv); }
void bbsem_cond_free(bbsem_cond *c) { free(c); }

void bbsem_sleep_ms(int ms) { Sleep((DWORD)ms); }
double bbsem_now(void) {
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}
#ifndef BBSEM_RULES_ONLY
void bbsem_proc_memory(bbsem_mem *m) {
    PROCESS_MEMORY_COUNTERS_EX pmc; memset(&pmc, 0, sizeof pmc); pmc.cb = sizeof pmc;
    memset(m, 0, sizeof *m);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc)) return;
    m->ws = pmc.WorkingSetSize; m->private_bytes = pmc.PrivateUsage;
    m->peak_ws = pmc.PeakWorkingSetSize; m->peak_private = pmc.PeakPagefileUsage;
}
#else /* BBSEM_RULES_ONLY: no process memory counters (no psapi import in the subtitle module) */
void bbsem_proc_memory(bbsem_mem *m) { memset(m, 0, sizeof *m); }
#endif
FILE *bbsem_fopen(const char *path, const char *mode) {
    wchar_t *a = wide(path), *b = wide(mode); FILE *f = (a && b) ? _wfopen(a, b) : NULL; free(a); free(b); return f;
}
#else /* POSIX */
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef BBSEM_RULES_ONLY
void *bbsem_dl_open(const char *path, char *err, size_t err_len) {
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h && err && err_len) snprintf(err, err_len, "dlopen failed: %s", dlerror());
    return h;
}
void *bbsem_dl_sym(void *lib, const char *name) { return lib ? dlsym(lib, name) : NULL; }
int bbsem_dl_verify(void *lib, const char *path, char *got, size_t got_len) { (void)lib; if (got && got_len) snprintf(got, got_len, "%s", path); return -1; }
void bbsem_dl_close(void *lib) { if (lib) dlclose(lib); }
#else /* BBSEM_RULES_ONLY: no dynamic loading in the Rules-only build linked into bb.subtitle */
void *bbsem_dl_open(const char *path, char *err, size_t err_len) { (void)path; if (err && err_len) snprintf(err, err_len, "Rules-only build: no dynamic loading"); return NULL; }
void *bbsem_dl_sym(void *lib, const char *name) { (void)lib; (void)name; return NULL; }
int bbsem_dl_verify(void *lib, const char *path, char *got, size_t got_len) { (void)lib; (void)path; if (got && got_len) got[0] = 0; return -1; }
void bbsem_dl_close(void *lib) { (void)lib; }
#endif

struct bbsem_thread { pthread_t t; void (*fn)(void *); void *arg; };
static void *thr_main(void *p) { struct bbsem_thread *t = (struct bbsem_thread *)p; t->fn(t->arg); return NULL; }
bbsem_thread *bbsem_thread_start(void (*fn)(void *), void *arg) {
    struct bbsem_thread *t = (struct bbsem_thread *)calloc(1, sizeof *t);
    pthread_attr_t a;
    if (!t) return NULL;
    t->fn = fn; t->arg = arg;
    pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8u << 20);
    if (pthread_create(&t->t, &a, thr_main, t)) { pthread_attr_destroy(&a); free(t); return NULL; }
    pthread_attr_destroy(&a);
    return t;
}
void bbsem_thread_join(bbsem_thread *t) { if (!t) return; pthread_join(t->t, NULL); free(t); }
uint64_t bbsem_thread_self_id(void) { return (uint64_t)(uintptr_t)pthread_self(); }

struct bbsem_mutex { pthread_mutex_t m; };
bbsem_mutex *bbsem_mutex_new(void) { bbsem_mutex *m = (bbsem_mutex *)calloc(1, sizeof *m); if (m) pthread_mutex_init(&m->m, NULL); return m; }
void bbsem_mutex_lock(bbsem_mutex *m) { pthread_mutex_lock(&m->m); }
void bbsem_mutex_unlock(bbsem_mutex *m) { pthread_mutex_unlock(&m->m); }
void bbsem_mutex_free(bbsem_mutex *m) { if (m) { pthread_mutex_destroy(&m->m); free(m); } }

struct bbsem_cond { pthread_cond_t c; };
bbsem_cond *bbsem_cond_new(void) { bbsem_cond *c = (bbsem_cond *)calloc(1, sizeof *c); if (c) pthread_cond_init(&c->c, NULL); return c; }
int bbsem_cond_wait(bbsem_cond *c, bbsem_mutex *m, int timeout_ms) {
    struct timespec ts;
    if (timeout_ms < 0) { pthread_cond_wait(&c->c, &m->m); return 0; }
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeout_ms / 1000; ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    return pthread_cond_timedwait(&c->c, &m->m, &ts) == ETIMEDOUT ? 1 : 0;
}
void bbsem_cond_broadcast(bbsem_cond *c) { pthread_cond_broadcast(&c->c); }
void bbsem_cond_free(bbsem_cond *c) { if (c) { pthread_cond_destroy(&c->c); free(c); } }

void bbsem_sleep_ms(int ms) { struct timespec ts; ts.tv_sec = ms / 1000; ts.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&ts, NULL); }
double bbsem_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + ts.tv_nsec / 1e9; }
#ifndef BBSEM_RULES_ONLY
void bbsem_proc_memory(bbsem_mem *m) {
    FILE *f = fopen("/proc/self/status", "r"); char line[256];
    memset(m, 0, sizeof *m);
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        unsigned long long v;
        if (sscanf(line, "VmRSS: %llu", &v) == 1) m->ws = v * 1024ull;
        else if (sscanf(line, "VmHWM: %llu", &v) == 1) m->peak_ws = v * 1024ull;
        else if (sscanf(line, "RssAnon: %llu", &v) == 1) m->private_bytes = v * 1024ull;
    }
    fclose(f);
    m->peak_private = m->private_bytes; /* POSIX: no peak private counter; Windows reports PeakPagefileUsage */
}
#else /* BBSEM_RULES_ONLY: no process memory counters (no psapi import in the subtitle module) */
void bbsem_proc_memory(bbsem_mem *m) { memset(m, 0, sizeof *m); }
#endif
FILE *bbsem_fopen(const char *path, const char *mode) { return fopen(path, mode); }
#endif

#if defined(_MSC_VER)
int bbsem_atomic_load(const volatile int *p) { return InterlockedCompareExchange((volatile LONG *)p, 0, 0); }
void bbsem_atomic_store(volatile int *p, int v) { InterlockedExchange((volatile LONG *)p, v); }
int bbsem_atomic_add(volatile int *p, int d) { return InterlockedExchangeAdd((volatile LONG *)p, d) + d; }
#else
int bbsem_atomic_load(const volatile int *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
void bbsem_atomic_store(volatile int *p, int v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
int bbsem_atomic_add(volatile int *p, int d) { return __atomic_add_fetch(p, d, __ATOMIC_SEQ_CST); }
#endif

int64_t bbsem_file_size(const char *path) {
    FILE *f = bbsem_fopen(path, "rb"); int64_t n;
    if (!f) return -1;
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END)) { fclose(f); return -1; }
    n = _ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END)) { fclose(f); return -1; }
    n = (int64_t)ftello(f);
#endif
    fclose(f);
    return n;
}
int bbsem_is_file(const char *path) { FILE *f = bbsem_fopen(path, "rb"); if (!f) return 0; fclose(f); return 1; }
char *bbsem_read_file(const char *path, size_t *len, size_t max_len) {
    int64_t sz = bbsem_file_size(path); FILE *f; char *b; size_t got;
    if (sz < 0 || (max_len && (uint64_t)sz > max_len)) return NULL;
    f = bbsem_fopen(path, "rb");
    if (!f) return NULL;
    b = (char *)malloc((size_t)sz + 1);
    if (!b) { fclose(f); return NULL; }
    got = fread(b, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(b); return NULL; }
    b[sz] = 0;
    if (len) *len = (size_t)sz;
    return b;
}

#include "bbsem_sha256.h"
int bbsem_read_hash(const char *path, size_t max_len, char **buf, size_t *len, char hex[65], volatile int *cancel) {
    static const char *H = "0123456789abcdef";
    int64_t sz = bbsem_file_size(path); FILE *f; char *b; size_t got = 0; bbsem_sha256_ctx c; uint8_t d[32]; int i;
    *buf = NULL; if (len) *len = 0;
    if (sz < 0) return -1;
    if ((uint64_t)sz > max_len) return -3;
    if (!(f = bbsem_fopen(path, "rb"))) return -1;
    if (!(b = (char *)malloc((size_t)sz + 1))) { fclose(f); return -3; }
    bbsem_sha256_init(&c);
    while (got < (size_t)sz) {
        size_t want = (size_t)sz - got, n;
        if (want > (1u << 20)) want = 1u << 20;
        n = fread(b + got, 1, want, f);
        if (!n) break;
        bbsem_sha256_update(&c, b + got, n); got += n;
        if (cancel && *cancel) { fclose(f); free(b); return -2; }
    }
    /* the file must not have grown or shrunk while being read */
    if (got != (size_t)sz || fgetc(f) != EOF) { fclose(f); free(b); return -1; }
    fclose(f);
    b[sz] = 0;
    bbsem_sha256_final(&c, d);
    for (i = 0; i < 32; i++) { hex[2 * i] = H[d[i] >> 4]; hex[2 * i + 1] = H[d[i] & 15]; }
    hex[64] = 0;
    *buf = b; if (len) *len = (size_t)sz;
    return 0;
}
