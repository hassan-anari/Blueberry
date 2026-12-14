/* Platform layer for the ASR harness (see bba_plat.h). */
#include "bba_plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif

struct bba_lib {
#ifdef _WIN32
    HMODULE h;
#else
    void *h;
#endif
};

bba_lib *bba_lib_open(const char *path, char *err, size_t cap) {
    bba_lib *l = (bba_lib *)calloc(1, sizeof *l);
#ifdef _WIN32
    wchar_t w[1024];
    MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1024);
    l->h = LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!l->h) { snprintf(err, cap, "LoadLibrary failed (%lu)", (unsigned long)GetLastError()); free(l); return NULL; }
#else
    l->h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!l->h) { snprintf(err, cap, "dlopen: %s", dlerror()); free(l); return NULL; }
#endif
    return l;
}

void *bba_lib_sym(bba_lib *l, const char *name) {
#ifdef _WIN32
    return (void *)GetProcAddress(l->h, name);
#else
    return dlsym(l->h, name);
#endif
}

int bba_lib_close(bba_lib *l) {
    int rc;
    if (!l) return 0;
#ifdef _WIN32
    rc = FreeLibrary(l->h) ? 0 : -1;
#else
    rc = dlclose(l->h);
#endif
    free(l);
    return rc;
}

int bba_lib_is_loaded(const char *path) {
#ifdef _WIN32
    const char *b = strrchr(path, '\\'), *b2 = strrchr(path, '/');
    if (b2 > b) b = b2;
    return GetModuleHandleA(b ? b + 1 : path) != NULL;
#else
    void *h = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (h) { dlclose(h); return 1; }
    return 0;
#endif
}

struct bba_thread {
#ifdef _WIN32
    HANDLE h;
#else
    pthread_t t;
#endif
    void (*fn)(void *);
    void *arg;
};

#ifdef _WIN32
static DWORD WINAPI thr_main(LPVOID p) { bba_thread *t = (bba_thread *)p; t->fn(t->arg); return 0; }
#else
static void *thr_main(void *p) { bba_thread *t = (bba_thread *)p; t->fn(t->arg); return NULL; }
#endif

bba_thread *bba_thread_start(void (*fn)(void *), void *arg) {
    bba_thread *t = (bba_thread *)calloc(1, sizeof *t);
    t->fn = fn; t->arg = arg;
#ifdef _WIN32
    t->h = CreateThread(NULL, 0, thr_main, t, 0, NULL);
    if (!t->h) { free(t); return NULL; }
#else
    if (pthread_create(&t->t, NULL, thr_main, t)) { free(t); return NULL; }
#endif
    return t;
}

void bba_thread_join(bba_thread *t) {
    if (!t) return;
#ifdef _WIN32
    WaitForSingleObject(t->h, INFINITE);
    CloseHandle(t->h);
#else
    pthread_join(t->t, NULL);
#endif
    free(t);
}

uint64_t bba_thread_id(void) {
#ifdef _WIN32
    return (uint64_t)GetCurrentThreadId();
#else
    return (uint64_t)syscall(SYS_gettid);
#endif
}

double bba_now_ms(void) {
#ifdef _WIN32
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
#endif
}

void bba_sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
#endif
}

void bba_mem_now(bba_mem *m) {
    memset(m, 0, sizeof *m);
    m->threads = m->handles = -1;
#ifdef _WIN32
    {
        PROCESS_MEMORY_COUNTERS_EX pc;
        DWORD hc = 0;
        HANDLE snap;
        THREADENTRY32 te;
        DWORD pid = GetCurrentProcessId();
        int n = 0;
        pc.cb = sizeof pc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pc, sizeof pc)) {
            m->ws_mb = pc.WorkingSetSize / 1e6;
            m->peak_ws_mb = pc.PeakWorkingSetSize / 1e6;
            m->private_mb = pc.PrivateUsage / 1e6;
            m->peak_private_mb = pc.PeakPagefileUsage / 1e6;
        }
        if (GetProcessHandleCount(GetCurrentProcess(), &hc)) m->handles = (int)hc;
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            te.dwSize = sizeof te;
            if (Thread32First(snap, &te)) do { if (te.th32OwnerProcessID == pid) n++; } while (Thread32Next(snap, &te));
            CloseHandle(snap);
            m->threads = n;
        }
    }
#else
    {
        FILE *f = fopen("/proc/self/status", "r");
        char line[256];
        if (!f) return;
        while (fgets(line, sizeof line, f)) {
            long v;
            if (sscanf(line, "VmRSS: %ld", &v) == 1) m->ws_mb = v * 1024 / 1e6;
            else if (sscanf(line, "VmHWM: %ld", &v) == 1) m->peak_ws_mb = v * 1024 / 1e6;
            else if (sscanf(line, "RssAnon: %ld", &v) == 1) m->private_mb = v * 1024 / 1e6;
            else if (sscanf(line, "Threads: %ld", &v) == 1) m->threads = (int)v;
        }
        fclose(f);
    }
#endif
}

void bba_mem_reset_peak(void) {
#ifdef _WIN32
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
#else
    FILE *f = fopen("/proc/self/clear_refs", "w");
    if (f) { fputs("5", f); fclose(f); }
#endif
}

int bba_mkdirs(const char *path) {
    char buf[1024];
    size_t i, n = strlen(path);
    if (n >= sizeof buf) return -1;
    memcpy(buf, path, n + 1);
    for (i = 1; i <= n; i++) {
        if (buf[i] == '/' || buf[i] == '\\' || buf[i] == 0) {
            char c = buf[i];
            buf[i] = 0;
#ifdef _WIN32
            CreateDirectoryA(buf, NULL);
#else
            mkdir(buf, 0755);
#endif
            buf[i] = c;
        }
    }
    return 0;
}

int bba_write_file(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    if (n && fwrite(data, 1, n, f) != n) { fclose(f); return -1; }
    return fclose(f) ? -1 : 0;
}

char *bba_read_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    long len;
    char *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)malloc((size_t)len + 1);
    if (!b || (len && fread(b, 1, (size_t)len, f) != (size_t)len)) { free(b); fclose(f); return NULL; }
    b[len] = 0;
    fclose(f);
    if (n) *n = (size_t)len;
    return b;
}

int bba_copy_file(const char *from, const char *to) {
    size_t n;
    char *b = bba_read_file(from, &n);
    int rc;
    if (!b) return -1;
    rc = bba_write_file(to, b, n);
    free(b);
    return rc;
}

int bba_rmtree(const char *path) {
#ifdef _WIN32
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "rmdir /s /q \"%s\" >NUL 2>NUL", path);
    return system(cmd);
#else
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", path);
    return system(cmd);
#endif
}

int bba_setenv(const char *name, const char *value) {
#ifdef _WIN32
    /* Rust std::env::var reads the process environment block (GetEnvironmentVariableW) */
    return SetEnvironmentVariableA(name, value) ? 0 : -1;
#else
    return value ? setenv(name, value, 1) : unsetenv(name);
#endif
}
