/* PH06-G-QA01 QA host platform layer. See qa_plat.h. */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "qa_plat.h"
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <process.h>
#include <malloc.h>

static int u8w(const char *s, wchar_t *w, int cap) { return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, cap); }

struct qa_lib { HMODULE h; DLL_DIRECTORY_COOKIE cookie; };

void qa_set_default_dll_dirs(void) { SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS); }

qa_lib *qa_lib_load(const char *module_path, const char *runtime_dir, char *err, size_t cap) {
    wchar_t wm[2048], wr[2048];
    qa_lib *l = (qa_lib *)calloc(1, sizeof *l);
    if (!l) return NULL;
    if (!u8w(module_path, wm, 2048)) { snprintf(err, cap, "bad module path"); free(l); return NULL; }
    if (runtime_dir && *runtime_dir) {
        if (!u8w(runtime_dir, wr, 2048)) { snprintf(err, cap, "bad runtime path"); free(l); return NULL; }
        l->cookie = AddDllDirectory(wr);
        if (!l->cookie) { snprintf(err, cap, "AddDllDirectory failed (%lu)", GetLastError()); free(l); return NULL; }
    }
    l->h = LoadLibraryExW(wm, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!l->h) {
        snprintf(err, cap, "LoadLibraryExW failed (%lu)", GetLastError());
        if (l->cookie) RemoveDllDirectory(l->cookie);
        free(l);
        return NULL;
    }
    return l;
}
void *qa_lib_sym(qa_lib *l, const char *name) { return l ? (void *)GetProcAddress(l->h, name) : NULL; }
void qa_lib_unload(qa_lib *l) {
    if (!l) return;
    FreeLibrary(l->h);
    if (l->cookie) RemoveDllDirectory(l->cookie);
    free(l);
}
static const char *k_rt[] = { "avutil-60.dll", "swresample-6.dll", "swscale-9.dll", "avcodec-62.dll", "avformat-62.dll", "avfilter-11.dll" };
int qa_runtime_load_all(const char *runtime_dir, int pin, void *h[8], char *err, size_t cap) {
    int i;
    (void)pin;
    memset(h, 0, sizeof(void *) * 8);
    for (i = 0; i < 6; i++) {
        char p[2048];
        wchar_t w[2048];
        snprintf(p, sizeof p, "%s\\%s", runtime_dir, k_rt[i]);
        u8w(p, w, 2048);
        h[i] = (void *)LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!h[i]) { snprintf(err, cap, "load %s failed (%lu)", k_rt[i], GetLastError()); return -1; }
    }
    return 0;
}
void qa_runtime_free_all(void *h[8]) {
    int i;
    for (i = 7; i >= 0; i--) if (h[i]) { FreeLibrary((HMODULE)h[i]); h[i] = NULL; }
}
double qa_now_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}
void qa_sleep_ms(int ms) { Sleep((DWORD)ms); }
int64_t qa_private_bytes(void) {
    PROCESS_MEMORY_COUNTERS_EX pmc;
    memset(&pmc, 0, sizeof pmc);
    pmc.cb = sizeof pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc);
    return (int64_t)pmc.PrivateUsage;
}
int64_t qa_peak_ws(void) {
    PROCESS_MEMORY_COUNTERS pmc;
    memset(&pmc, 0, sizeof pmc);
    pmc.cb = sizeof pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc);
    return (int64_t)pmc.PeakWorkingSetSize;
}
int64_t qa_ws(void) {
    PROCESS_MEMORY_COUNTERS pmc;
    memset(&pmc, 0, sizeof pmc);
    pmc.cb = sizeof pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc);
    return (int64_t)pmc.WorkingSetSize;
}
void qa_heap_trim(void) {
    HANDLE hs[64];
    DWORD n = GetProcessHeaps(64, hs), i;
    _heapmin();
    for (i = 0; i < n && i < 64; i++) HeapCompact(hs[i], 0);
}
struct qa_thread { HANDLE h; void (*fn)(void *); void *arg; };
static unsigned __stdcall thr(void *p) { qa_thread *t = (qa_thread *)p; t->fn(t->arg); return 0; }
qa_thread *qa_thread_start(void (*fn)(void *), void *arg) {
    qa_thread *t = (qa_thread *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->fn = fn; t->arg = arg;
    t->h = (HANDLE)_beginthreadex(NULL, 0, thr, t, 0, NULL);
    if (!t->h) { free(t); return NULL; }
    return t;
}
void qa_thread_join(qa_thread *t) { if (!t) return; WaitForSingleObject(t->h, INFINITE); CloseHandle(t->h); free(t); }
struct qa_mutex { CRITICAL_SECTION cs; };
qa_mutex *qa_mutex_new(void) { qa_mutex *m = (qa_mutex *)calloc(1, sizeof *m); if (m) InitializeCriticalSection(&m->cs); return m; }
void qa_mutex_lock(qa_mutex *m) { EnterCriticalSection(&m->cs); }
void qa_mutex_unlock(qa_mutex *m) { LeaveCriticalSection(&m->cs); }
int qa_setenv(const char *k, const char *v) { return SetEnvironmentVariableA(k, v) ? 0 : -1; }
int qa_file_exists(const char *s) { wchar_t w[2048]; u8w(s, w, 2048); return GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES; }
int qa_copy_file(const char *a, const char *b) {
    wchar_t wa[2048], wb[2048];
    u8w(a, wa, 2048); u8w(b, wb, 2048);
    return CopyFileW(wa, wb, FALSE) ? 0 : -1;
}
int qa_mkdirs(const char *s) {
    char tmp[2048];
    size_t i, n = strlen(s);
    if (n >= sizeof tmp) return -1;
    memcpy(tmp, s, n + 1);
    for (i = 3; i <= n; i++) {
        if (tmp[i] == '\\' || tmp[i] == '/' || tmp[i] == 0) {
            char c = tmp[i];
            wchar_t w[2048];
            tmp[i] = 0;
            u8w(tmp, w, 2048);
            CreateDirectoryW(w, NULL);
            tmp[i] = c;
        }
    }
    return qa_file_exists(s) ? 0 : -1;
}
FILE *qa_fopen(const char *s, const char *mode) {
    wchar_t w[2048], wm[16];
    u8w(s, w, 2048); u8w(mode, wm, 16);
    return _wfopen(w, wm);
}
int qa_abs_path(const char *in, char *out, size_t cap) {
    wchar_t w[2048], a[2048];
    u8w(in, w, 2048);
    if (!GetFullPathNameW(w, 2048, a, NULL)) return -1;
    return WideCharToMultiByte(CP_UTF8, 0, a, -1, out, (int)cap, NULL, NULL) ? 0 : -1;
}
#else
#include <dlfcn.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <malloc.h>
struct qa_lib { void *h; };
void qa_set_default_dll_dirs(void) {}
qa_lib *qa_lib_load(const char *module_path, const char *runtime_dir, char *err, size_t cap) {
    qa_lib *l = (qa_lib *)calloc(1, sizeof *l);
    (void)runtime_dir;
    if (!l) return NULL;
    l->h = dlopen(module_path, RTLD_NOW | RTLD_LOCAL);
    if (!l->h) { snprintf(err, cap, "dlopen: %s", dlerror()); free(l); return NULL; }
    return l;
}
void *qa_lib_sym(qa_lib *l, const char *name) { return l ? dlsym(l->h, name) : NULL; }
void qa_lib_unload(qa_lib *l) { if (l) { dlclose(l->h); free(l); } }
int qa_runtime_load_all(const char *runtime_dir, int pin, void *h[8], char *err, size_t cap) {
    static const char *n[] = { "libavutil.so", "libswresample.so", "libswscale.so", "libavcodec.so", "libavformat.so" };
    int i;
    (void)runtime_dir; (void)err; (void)cap;
    memset(h, 0, sizeof(void *) * 8);
    for (i = 0; i < 5; i++) h[i] = dlopen(n[i], RTLD_NOW | (pin ? RTLD_NODELETE : 0));
    return 0;
}
void qa_runtime_free_all(void *h[8]) { int i; for (i = 7; i >= 0; i--) if (h[i]) { dlclose(h[i]); h[i] = NULL; } }
double qa_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
void qa_sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }
static int64_t status_kb(const char *key) {
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    int64_t v = 0;
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, key, strlen(key))) { v = atoll(line + strlen(key)); break; }
    fclose(f);
    return v * 1024;
}
int64_t qa_private_bytes(void) { return status_kb("VmRSS:"); }
int64_t qa_peak_ws(void) { return status_kb("VmHWM:"); }
int64_t qa_ws(void) { return status_kb("VmRSS:"); }
void qa_heap_trim(void) { malloc_trim(0); }
struct qa_thread { pthread_t t; void (*fn)(void *); void *arg; };
static void *thr(void *p) { qa_thread *t = (qa_thread *)p; t->fn(t->arg); return NULL; }
qa_thread *qa_thread_start(void (*fn)(void *), void *arg) {
    qa_thread *t = (qa_thread *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->fn = fn; t->arg = arg;
    if (pthread_create(&t->t, NULL, thr, t)) { free(t); return NULL; }
    return t;
}
void qa_thread_join(qa_thread *t) { if (!t) return; pthread_join(t->t, NULL); free(t); }
struct qa_mutex { pthread_mutex_t m; };
qa_mutex *qa_mutex_new(void) { qa_mutex *m = (qa_mutex *)calloc(1, sizeof *m); if (m) pthread_mutex_init(&m->m, NULL); return m; }
void qa_mutex_lock(qa_mutex *m) { pthread_mutex_lock(&m->m); }
void qa_mutex_unlock(qa_mutex *m) { pthread_mutex_unlock(&m->m); }
int qa_setenv(const char *k, const char *v) { return v ? setenv(k, v, 1) : unsetenv(k); }
int qa_file_exists(const char *s) { struct stat st; return stat(s, &st) == 0; }
int qa_copy_file(const char *a, const char *b) {
    FILE *i = fopen(a, "rb"), *o;
    char buf[65536];
    size_t n;
    if (!i) return -1;
    o = fopen(b, "wb");
    if (!o) { fclose(i); return -1; }
    while ((n = fread(buf, 1, sizeof buf, i)) > 0) fwrite(buf, 1, n, o);
    fclose(i); fclose(o);
    return 0;
}
int qa_mkdirs(const char *s) {
    char tmp[2048];
    size_t i, n = strlen(s);
    if (n >= sizeof tmp) return -1;
    memcpy(tmp, s, n + 1);
    for (i = 1; i <= n; i++) if (tmp[i] == '/' || tmp[i] == 0) { char c = tmp[i]; tmp[i] = 0; mkdir(tmp, 0755); tmp[i] = c; }
    return qa_file_exists(s) ? 0 : -1;
}
FILE *qa_fopen(const char *s, const char *mode) { return fopen(s, mode); }
int qa_abs_path(const char *in, char *out, size_t cap) { char *r = realpath(in, NULL); if (!r) return -1; snprintf(out, cap, "%s", r); free(r); return 0; }
#endif
