/* Platform layer: threads, dynamic libraries, files (UTF-8 paths), process counters, crash injection. */
#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <bcrypt.h>
#include <process.h>
#include <io.h>
#else
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/resource.h>
#include <fcntl.h>
#include <errno.h>
#endif

/* ------------------------------------------------------------------ memory / strings */
void bbf_free(void *p) { free(p); }
char *bbf_strdup(const char *s) {
    size_t n; char *d;
    if (!s) return NULL;
    n = strlen(s); d = (char *)malloc(n + 1);
    if (d) memcpy(d, s, n + 1);
    return d;
}
size_t bbf_strlcpy(char *dst, const char *src, size_t cap) {
    size_t n = src ? strlen(src) : 0;
    if (cap) { size_t c = n < cap - 1 ? n : cap - 1; if (c) memcpy(dst, src, c); dst[c] = 0; }
    return n;
}

/* ------------------------------------------------------------------ time */
double bbf_now(void) {
#ifdef _WIN32
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
#endif
}
int64_t bbf_unix_ms(void) {
#ifdef _WIN32
    FILETIME ft; ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft); u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
    return (int64_t)((u.QuadPart - 116444736000000000ULL) / 10000ULL);
#else
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}
void bbf_sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts; ts.tv_sec = ms / 1000; ts.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&ts, NULL);
#endif
}

/* ------------------------------------------------------------------ threads */
struct bbf_thread {
#ifdef _WIN32
    HANDLE h;
#else
    pthread_t t;
#endif
    void (*fn)(void *); void *arg;
};
#ifdef _WIN32
static unsigned __stdcall thr_main(void *p) { bbf_thread *t = (bbf_thread *)p; t->fn(t->arg); return 0; }
#else
static void *thr_main(void *p) { bbf_thread *t = (bbf_thread *)p; t->fn(t->arg); return NULL; }
#endif
bbf_thread *bbf_thread_start(void (*fn)(void *), void *arg) {
    bbf_thread *t = (bbf_thread *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->fn = fn; t->arg = arg;
#ifdef _WIN32
    t->h = (HANDLE)_beginthreadex(NULL, 0, thr_main, t, 0, NULL);
    if (!t->h) { free(t); return NULL; }
#else
    if (pthread_create(&t->t, NULL, thr_main, t)) { free(t); return NULL; }
#endif
    return t;
}
void bbf_thread_join(bbf_thread *t) {
    if (!t) return;
#ifdef _WIN32
    WaitForSingleObject(t->h, INFINITE); CloseHandle(t->h);
#else
    pthread_join(t->t, NULL);
#endif
    free(t);
}
struct bbf_mutex {
#ifdef _WIN32
    CRITICAL_SECTION cs;
#else
    pthread_mutex_t m;
#endif
};
bbf_mutex *bbf_mutex_new(void) {
    bbf_mutex *m = (bbf_mutex *)calloc(1, sizeof *m);
    if (!m) return NULL;
#ifdef _WIN32
    InitializeCriticalSection(&m->cs);
#else
    pthread_mutex_init(&m->m, NULL);
#endif
    return m;
}
void bbf_mutex_lock(bbf_mutex *m) {
#ifdef _WIN32
    EnterCriticalSection(&m->cs);
#else
    pthread_mutex_lock(&m->m);
#endif
}
void bbf_mutex_unlock(bbf_mutex *m) {
#ifdef _WIN32
    LeaveCriticalSection(&m->cs);
#else
    pthread_mutex_unlock(&m->m);
#endif
}
void bbf_mutex_free(bbf_mutex *m) {
    if (!m) return;
#ifdef _WIN32
    DeleteCriticalSection(&m->cs);
#else
    pthread_mutex_destroy(&m->m);
#endif
    free(m);
}
int bbf_atomic_add(volatile int *p, int v) {
#ifdef _WIN32
    return (int)InterlockedExchangeAdd((volatile LONG *)p, v) + v;
#else
    return __sync_add_and_fetch(p, v);
#endif
}
int bbf_atomic_get(volatile int *p) { return bbf_atomic_add(p, 0); }

/* ------------------------------------------------------------------ UTF-8 <-> UTF-16 (Windows) */
#ifdef _WIN32
static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (n > 0 ? n : 1));
    if (!w) return NULL;
    if (n <= 0) { w[0] = 0; return w; }
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
static void narrow(const wchar_t *w, char *out, size_t cap) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
    if (n <= 0 && cap) out[0] = 0;
}
#endif

/* ------------------------------------------------------------------ dynamic libraries */
void *bbf_dl_open(const char *path, char *err, size_t el) {
#ifdef _WIN32
    wchar_t *w = wide(path); HMODULE h;
    /* Safe search order: the module's own folder, the application folder, System32 and the directories registered
     * with bbf_dl_add_search_dir (shared runtime packages such as runtime.ffmpeg-min). PATH and the current
     * directory are never searched, so a DLL dropped next to a project cannot be picked up. */
    h = LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    free(w);
    if (!h && err) snprintf(err, el, "LoadLibrary failed (%lu): %s", (unsigned long)GetLastError(), path);
    return (void *)h;
#else
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h && err) snprintf(err, el, "%s", dlerror());
    return h;
#endif
}
void *bbf_dl_add_search_dir(const char *dir) {
#ifdef _WIN32
    wchar_t *w = wide(dir); DLL_DIRECTORY_COOKIE c = AddDllDirectory(w); free(w);
    return (void *)c;
#else
    (void)dir; return (void *)1;   /* POSIX: shared runtimes are resolved through the module's RUNPATH ($ORIGIN-relative) */
#endif
}
void bbf_dl_remove_search_dir(void *cookie) {
#ifdef _WIN32
    if (cookie) RemoveDllDirectory((DLL_DIRECTORY_COOKIE)cookie);
#else
    (void)cookie;
#endif
}
void *bbf_dl_sym(void *lib, const char *name) {
#ifdef _WIN32
    return (void *)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}
void bbf_dl_close(void *lib) {
    if (!lib) return;
#ifdef _WIN32
    FreeLibrary((HMODULE)lib);
#else
    dlclose(lib);
#endif
}
int bbf_dl_is_loaded(const char *basename) {
    char buf[65536], *p;
    bbf_proc_modules(buf, sizeof buf);
    for (p = strtok(buf, "\n"); p; p = strtok(NULL, "\n")) {
        const char *b = strrchr(p, '/'); const char *b2 = strrchr(p, '\\');
        if (b2 > b) b = b2;
        b = b ? b + 1 : p;
#ifdef _WIN32
        if (!_stricmp(b, basename)) return 1;
#else
        if (!strcmp(b, basename)) return 1;
#endif
    }
    return 0;
}

/* ------------------------------------------------------------------ files */
int bbf_exists(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path); DWORD a = GetFileAttributesW(w); free(w);
    return a != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st; return lstat(path, &st) == 0;
#endif
}
int bbf_is_dir(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path); DWORD a = GetFileAttributesW(w); free(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st; return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}
int bbf_is_reparse_or_link(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path); DWORD a = GetFileAttributesW(w); free(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat st; return lstat(path, &st) == 0 && S_ISLNK(st.st_mode);
#endif
}
int bbf_mkdirs(const char *path) {
    char tmp[1024]; size_t i, n = strlen(path);
    if (n >= sizeof tmp) return -1;
    memcpy(tmp, path, n + 1);
    for (i = 1; i <= n; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\' || tmp[i] == 0) {
            char c = tmp[i]; tmp[i] = 0;
            if (!(i == 2 && tmp[1] == ':') && tmp[0]) {
#ifdef _WIN32
                wchar_t *w = wide(tmp); CreateDirectoryW(w, NULL); free(w);
#else
                mkdir(tmp, 0755);
#endif
            }
            tmp[i] = c;
        }
    }
    return bbf_is_dir(path) ? 0 : -1;
}
int64_t bbf_file_size(const char *path) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA d; wchar_t *w = wide(path); BOOL ok = GetFileAttributesExW(w, GetFileExInfoStandard, &d); free(w);
    if (!ok) return -1;
    return ((int64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
#else
    struct stat st; if (stat(path, &st)) return -1; return (int64_t)st.st_size;
#endif
}
int bbf_rename(const char *src, const char *dst) {
#ifdef _WIN32
    wchar_t *a = wide(src), *b = wide(dst);
    BOOL ok;
    if (bbf_is_dir(src)) ok = MoveFileExW(a, b, 0);
    else ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    free(a); free(b);
    return ok ? 0 : -1;
#else
    return rename(src, dst);
#endif
}
int bbf_remove(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path); BOOL ok;
    SetFileAttributesW(w, FILE_ATTRIBUTE_NORMAL);
    ok = DeleteFileW(w); free(w);
    return ok ? 0 : -1;
#else
    return unlink(path);
#endif
}
int bbf_dir_list(const char *dir, void (*fn)(const char *, int, void *), void *user) {
#ifdef _WIN32
    char pat[1100]; wchar_t *w; WIN32_FIND_DATAW fd; HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    w = wide(pat); h = FindFirstFileW(w, &fd); free(w);
    if (h == INVALID_HANDLE_VALUE) return -1;
    do {
        char name[1024];
        narrow(fd.cFileName, name, sizeof name);
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        fn(name, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT), user);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return 0;
#else
    DIR *d = opendir(dir); struct dirent *e;
    if (!d) return -1;
    while ((e = readdir(d))) {
        char p[2048]; struct stat st; int isdir = 0;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        if (!lstat(p, &st)) isdir = S_ISDIR(st.st_mode);
        fn(e->d_name, isdir, user);
    }
    closedir(d);
    return 0;
#endif
}
typedef struct { const char *dir; int fail; } rmctx;
static void rm_cb(const char *name, int is_dir, void *u) {
    rmctx *c = (rmctx *)u; char p[1100];
    bbf_path_join(p, sizeof p, c->dir, name);
    if (is_dir) { if (bbf_rmtree(p)) c->fail = 1; }
    else if (bbf_remove(p)) c->fail = 1;
}
int bbf_rmtree(const char *path) {
    rmctx c;
    if (!bbf_exists(path)) return 0;
    if (!bbf_is_dir(path) || bbf_is_reparse_or_link(path)) {
#ifdef _WIN32
        if (bbf_is_dir(path)) { wchar_t *w = wide(path); BOOL ok = RemoveDirectoryW(w); free(w); return ok ? 0 : -1; }
#endif
        return bbf_remove(path);
    }
    c.dir = path; c.fail = 0;
    bbf_dir_list(path, rm_cb, &c);
#ifdef _WIN32
    { wchar_t *w = wide(path); BOOL ok = RemoveDirectoryW(w); free(w); if (!ok) c.fail = 1; }
#else
    if (rmdir(path)) c.fail = 1;
#endif
    return c.fail ? -1 : 0;
}
typedef struct { const char *dir; uint64_t n; } szctx;
static void sz_cb(const char *name, int is_dir, void *u) {
    szctx *c = (szctx *)u; char p[1100];
    bbf_path_join(p, sizeof p, c->dir, name);
    if (is_dir) c->n += bbf_tree_bytes(p);
    else { int64_t s = bbf_file_size(p); if (s > 0) c->n += (uint64_t)s; }
}
uint64_t bbf_tree_bytes(const char *dir) {
    szctx c; c.dir = dir; c.n = 0;
    if (!bbf_is_dir(dir)) { int64_t s = bbf_file_size(dir); return s > 0 ? (uint64_t)s : 0; }
    bbf_dir_list(dir, sz_cb, &c);
    return c.n;
}
static FILE *u8fopen(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t *w = wide(path), *m = wide(mode); FILE *f = _wfopen(w, m); free(w); free(m); return f;
#else
    return fopen(path, mode);
#endif
}
FILE *bbf_fopen(const char *path, const char *mode) { return u8fopen(path, mode); }
char *bbf_read_file(const char *path, size_t *len) {
    FILE *f = u8fopen(path, "rb"); char *buf; long n; size_t r;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    r = fread(buf, 1, (size_t)n, f); fclose(f);
    buf[r] = 0;
    if (len) *len = r;
    return buf;
}
int bbf_write_file(const char *path, const void *data, size_t len) {
    FILE *f = u8fopen(path, "wb"); size_t w;
    if (!f) return -1;
    w = fwrite(data, 1, len, f);
    if (fclose(f) || w != len) return -1;
    return 0;
}
static int fsync_file(FILE *f) {
    fflush(f);
#ifdef _WIN32
    return FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(f))) ? 0 : -1;
#else
    return fsync(fileno(f));
#endif
}
int bbf_write_file_atomic(const char *path, const void *data, size_t len) {
    char tmp[1100]; FILE *f; size_t w;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = u8fopen(tmp, "wb");
    if (!f) return -1;
    w = fwrite(data, 1, len, f);
    fsync_file(f);
    if (fclose(f) || w != len) { bbf_remove(tmp); return -1; }
    return bbf_rename(tmp, path);
}
int bbf_copy_file(const char *src, const char *dst) {
    FILE *a = u8fopen(src, "rb"), *b; char buf[65536]; size_t n; int rc = 0;
    if (!a) return -1;
    b = u8fopen(dst, "wb");
    if (!b) { fclose(a); return -1; }
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) { rc = -1; break; }
    fsync_file(b);
    fclose(a); if (fclose(b)) rc = -1;
    return rc;
}
void bbf_path_join(char *out, size_t cap, const char *a, const char *b) {
    size_t n = strlen(a);
    if (!n) { bbf_strlcpy(out, b, cap); return; }
#ifdef _WIN32
    snprintf(out, cap, "%s%s%s", a, (a[n - 1] == '/' || a[n - 1] == '\\') ? "" : "\\", b);
    { char *p; for (p = out; *p; p++) if (*p == '/') *p = '\\'; }
#else
    snprintf(out, cap, "%s%s%s", a, a[n - 1] == '/' ? "" : "/", b);
#endif
}
const char *bbf_exe_dir(void) {
    static char dir[1024];
    if (dir[0]) return dir;
#ifdef _WIN32
    { wchar_t w[1024]; DWORD n = GetModuleFileNameW(NULL, w, 1024); char *s; w[n < 1024 ? n : 1023] = 0; narrow(w, dir, sizeof dir);
      s = strrchr(dir, '\\'); if (s) *s = 0; }
#else
    { ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 1); char *s; if (n < 0) n = 0; dir[n] = 0; s = strrchr(dir, '/'); if (s) *s = 0; }
#endif
    return dir;
}
int bbf_getpid(void) {
#ifdef _WIN32
    return (int)GetCurrentProcessId();
#else
    return (int)getpid();
#endif
}
void bbf_crash_point(const char *point) {
    const char *e = getenv("BBF_CRASH_AT");
    if (e && !strcmp(e, point)) {
        fprintf(stderr, "BBF_CRASH_AT %s: terminating process now\n", point); fflush(stderr);
#ifdef _WIN32
        TerminateProcess(GetCurrentProcess(), 77);
#endif
        _exit(77);
    }
}

/* ------------------------------------------------------------------ process counters */
void bbf_proc_stats_get(bbf_proc_stats *s) {
    memset(s, 0, sizeof *s);
#ifdef _WIN32
    {
        PROCESS_MEMORY_COUNTERS_EX pmc; DWORD hc = 0; FILETIME c, e, k, u; HANDLE snap; HMODULE mods[1024]; DWORD need = 0;
        memset(&pmc, 0, sizeof pmc); pmc.cb = sizeof pmc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc)) {
            s->working_set = pmc.WorkingSetSize; s->peak_working_set = pmc.PeakWorkingSetSize;
            s->private_bytes = pmc.PrivateUsage; s->peak_private_bytes = pmc.PeakPagefileUsage;
        }
        if (GetProcessHandleCount(GetCurrentProcess(), &hc)) s->handles = (int)hc;
        if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) {
            s->cpu_kernel_s = (((uint64_t)k.dwHighDateTime << 32) | k.dwLowDateTime) * 1e-7;
            s->cpu_user_s = (((uint64_t)u.dwHighDateTime << 32) | u.dwLowDateTime) * 1e-7;
        }
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            THREADENTRY32 te; DWORD pid = GetCurrentProcessId(); te.dwSize = sizeof te;
            if (Thread32First(snap, &te)) do { if (te.th32OwnerProcessID == pid) s->threads++; } while (Thread32Next(snap, &te));
            CloseHandle(snap);
        }
        if (EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need)) s->loaded_modules = (int)(need / sizeof(HMODULE));
    }
#else
    {
        FILE *f = fopen("/proc/self/status", "r"); char line[256]; DIR *d; struct rusage ru;
        if (f) {
            while (fgets(line, sizeof line, f)) {
                unsigned long long v;
                if (sscanf(line, "VmRSS: %llu", &v) == 1) s->working_set = v * 1024;
                else if (sscanf(line, "VmHWM: %llu", &v) == 1) s->peak_working_set = v * 1024;
                else if (sscanf(line, "RssAnon: %llu", &v) == 1) s->private_bytes = v * 1024;
                else if (sscanf(line, "VmPeak: %llu", &v) == 1) s->peak_private_bytes = v * 1024;
                else if (sscanf(line, "Threads: %llu", &v) == 1) s->threads = (int)v;
            }
            fclose(f);
        }
        d = opendir("/proc/self/fd");
        if (d) { struct dirent *e; while ((e = readdir(d))) if (e->d_name[0] != '.') s->handles++; closedir(d); }
        { char buf[65536]; char *p; s->loaded_modules = 0; bbf_proc_modules(buf, sizeof buf);
          for (p = buf; *p; p++) if (*p == '\n') s->loaded_modules++; }
        if (!getrusage(RUSAGE_SELF, &ru)) {
            s->cpu_user_s = ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6;
            s->cpu_kernel_s = ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1e-6;
        }
    }
#endif
}
int bbf_proc_modules(char *buf, size_t cap) {
    size_t used = 0; int count = 0;
    if (cap) buf[0] = 0;
#ifdef _WIN32
    {
        HMODULE mods[1024]; DWORD need = 0, i;
        if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need)) return 0;
        for (i = 0; i < need / sizeof(HMODULE); i++) {
            wchar_t w[MAX_PATH]; char n[1024]; size_t l;
            if (!GetModuleFileNameW(mods[i], w, MAX_PATH)) continue;
            narrow(w, n, sizeof n); l = strlen(n);
            if (used + l + 2 >= cap) break;
            memcpy(buf + used, n, l); used += l; buf[used++] = '\n'; buf[used] = 0; count++;
        }
    }
#else
    {
        FILE *f = fopen("/proc/self/maps", "r"); char line[1024]; char seen[256][256]; int ns = 0;
        if (!f) return 0;
        while (fgets(line, sizeof line, f)) {
            char *p = strchr(line, '/'); size_t l; int i, dup = 0;
            if (!p) continue;
            l = strcspn(p, "\n"); p[l] = 0;
            if (!strstr(p, ".so")) continue;
            for (i = 0; i < ns; i++) if (!strcmp(seen[i], p)) { dup = 1; break; }
            if (dup) continue;
            if (ns < 256) bbf_strlcpy(seen[ns++], p, 256);
            if (used + l + 2 >= cap) break;
            memcpy(buf + used, p, l); used += l; buf[used++] = '\n'; buf[used] = 0; count++;
        }
        fclose(f);
    }
#endif
    return count;
}

/* ------------------------------------------------------------------ random / uuid */
void bbf_random_bytes(void *buf, size_t n) {
#ifdef _WIN32
    BCryptGenRandom(NULL, (PUCHAR)buf, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(buf, 1, n, f) != n) { size_t i; for (i = 0; i < n; i++) ((unsigned char *)buf)[i] = (unsigned char)rand(); }
    if (f) fclose(f);
#endif
}
void bbf_uuid_v4(char out[37]) {
    uint8_t b[16]; int i; char *o = out; static const char *hx = "0123456789abcdef";
    bbf_random_bytes(b, 16);
    b[6] = (uint8_t)((b[6] & 0x0f) | 0x40); b[8] = (uint8_t)((b[8] & 0x3f) | 0x80);
    for (i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10) *o++ = '-';
        *o++ = hx[b[i] >> 4]; *o++ = hx[b[i] & 15];
    }
    *o = 0;
}
int bbf_hex_decode(const char *hex, uint8_t *out, size_t n) {
    size_t i;
    if (!hex || strlen(hex) != n * 2) return -1;
    for (i = 0; i < n; i++) {
        int v = 0, k;
        for (k = 0; k < 2; k++) {
            char c = hex[i * 2 + k]; int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else return -1;
            v = v * 16 + d;
        }
        out[i] = (uint8_t)v;
    }
    return 0;
}
void bbf_hex_encode(const uint8_t *in, size_t n, char *out) {
    static const char *hx = "0123456789abcdef"; size_t i;
    for (i = 0; i < n; i++) { out[i * 2] = hx[in[i] >> 4]; out[i * 2 + 1] = hx[in[i] & 15]; }
    out[n * 2] = 0;
}
