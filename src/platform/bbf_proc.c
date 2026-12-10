/* Dynamic loading, CSPRNG, process statistics. Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_platform.c @ e078bf7 — LoadLibraryExW with
 * LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS (PATH and CWD never searched), dlopen RTLD_LOCAL,
 * GetModuleHandle unmap check, PSAPI/Toolhelp counters, BCryptGenRandom. Adapted to the Phase 02 status contract. */
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   /* dladdr */
#endif
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <bcrypt.h>
#include <psapi.h>
#include <tlhelp32.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <link.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

#if defined(_WIN32)
static wchar_t *wide8(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n);
    return w;
}
#endif

void *bbf_dl_open(const char *path, bbf_error *err) {
    if (!path || !*path) { bbf_err(err, BBF_E_ARG, "platform", "no library path"); return NULL; }
#if defined(_WIN32)
    {
        wchar_t *w = wide8(path);
        HMODULE h;
        if (!w) { bbf_err(err, BBF_E_FORMAT, "platform", "library path is not valid UTF-8"); return NULL; }
        h = LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        free(w);
        if (!h) bbf_err(err, BBF_E_MODULE, "platform", "LoadLibraryExW failed (%lu)", (unsigned long)GetLastError());
        else bbf_err_clear(err);
        return (void *)h;
    }
#else
    {
        void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (!h) bbf_err(err, BBF_E_MODULE, "platform", "dlopen failed: %s", dlerror());
        else bbf_err_clear(err);
        return h;
    }
#endif
}

void *bbf_dl_open_ex(const char *path, int mode, bbf_error *err) {
    if (!path || !*path || (mode != BBF_DL_MODULE && mode != BBF_DL_RUNTIME)) { bbf_err(err, BBF_E_ARG, "platform", "no library path or bad mode"); return NULL; }
#if defined(_WIN32)
    {
        wchar_t *w = wide8(path);
        HMODULE h;
        DWORD fl = mode == BBF_DL_MODULE ? (LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32) : LOAD_LIBRARY_SEARCH_SYSTEM32;
        if (!w) { bbf_err(err, BBF_E_FORMAT, "platform", "library path is not valid UTF-8"); return NULL; }
        h = LoadLibraryExW(w, NULL, fl);
        free(w);
        if (!h) bbf_err(err, BBF_E_MODULE, "platform", "LoadLibraryExW failed (%lu)", (unsigned long)GetLastError());
        else bbf_err_clear(err);
        return (void *)h;
    }
#else
    {
        void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (!h) bbf_err(err, BBF_E_MODULE, "platform", "dlopen failed: %s", dlerror());
        else bbf_err_clear(err);
        return h;
    }
#endif
}

#if !defined(_WIN32)
typedef struct dl_enum_ctx { void (*fn)(void *, const char *); void *user; int n; } dl_enum_ctx;
static int dl_enum_cb(struct dl_phdr_info *info, size_t size, void *data) {
    dl_enum_ctx *c = (dl_enum_ctx *)data;
    (void)size;
    if (info->dlpi_name && info->dlpi_name[0]) { c->fn(c->user, info->dlpi_name); c->n++; }
    return 0;
}
#endif
int bbf_dl_enum(void (*fn)(void *user, const char *path), void *user) {
    if (!fn) return BBF_E_ARG;
#if defined(_WIN32)
    {
        HMODULE *mods = NULL;
        DWORD need = 0, i, cnt;
        int n = 0;
        HANDLE p = GetCurrentProcess();
        if (!EnumProcessModules(p, NULL, 0, &need) || !need) return BBF_E_IO;
        need += 64 * sizeof(HMODULE);
        mods = (HMODULE *)malloc(need);
        if (!mods) return BBF_E_INTERNAL;
        if (!EnumProcessModules(p, mods, need, &need)) { free(mods); return BBF_E_IO; }
        cnt = need / sizeof(HMODULE);
        for (i = 0; i < cnt; i++) {
            wchar_t w[32768];
            char u[4 * 1024];
            DWORD k = GetModuleFileNameW(mods[i], w, 32768);
            if (!k || k >= 32768) continue;
            if (WideCharToMultiByte(CP_UTF8, 0, w, -1, u, (int)sizeof u, NULL, NULL) <= 0) continue;
            fn(user, u);
            n++;
        }
        free(mods);
        return n;
    }
#else
    {
        dl_enum_ctx c;
        c.fn = fn; c.user = user; c.n = 0;
        dl_iterate_phdr(dl_enum_cb, &c);
        return c.n;
    }
#endif
}

#if defined(_WIN32)
static int prefix_ci(const char *s, const char *p) {
    for (; *p; s++, p++) {
        char a = *s, b = *p;
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a == '/') a = '\\';
        if (b == '/') b = '\\';
        if (a != b) return 0;
    }
    return 1;
}
#endif
int bbf_dl_is_system_path(const char *path) {
    if (!path || !*path) return 0;
#if defined(_WIN32)
    {
        wchar_t w[MAX_PATH + 1];
        char sys[3 * MAX_PATH + 8], win[3 * MAX_PATH + 16];
        UINT n = GetSystemDirectoryW(w, MAX_PATH);
        const char *p = path;
        if (!strncmp(p, "\\\\?\\", 4)) p += 4;
        if (!n || n >= MAX_PATH || WideCharToMultiByte(CP_UTF8, 0, w, -1, sys, (int)sizeof sys, NULL, NULL) <= 0) return 0;
        strcat(sys, "\\");
        if (prefix_ci(p, sys) && !strchr(p + strlen(sys), '\\')) return 1;
        n = GetWindowsDirectoryW(w, MAX_PATH);
        if (!n || n >= MAX_PATH || WideCharToMultiByte(CP_UTF8, 0, w, -1, win, (int)sizeof win, NULL, NULL) <= 0) return 0;
        strcat(win, "\\WinSxS\\");
        return prefix_ci(p, win);
    }
#else
    {
        static const char *const dirs[] = { "/lib/", "/lib64/", "/usr/lib/", "/usr/lib64/", NULL };
        int i;
        if (strstr(path, "/../")) return 0;
        for (i = 0; dirs[i]; i++) if (!strncmp(path, dirs[i], strlen(dirs[i]))) return 1;
        return 0;
    }
#endif
}

int bbf_dl_system_has(const char *base_name) {
    if (!base_name || !*base_name || strchr(base_name, '/') || strchr(base_name, '\\')) return 0;
#if defined(_WIN32)
    {
        wchar_t w[MAX_PATH + 1], *b;
        UINT n = GetSystemDirectoryW(w, MAX_PATH);
        DWORD a;
        size_t k;
        if (!n || n >= MAX_PATH - 2) return 0;
        b = wide8(base_name);
        if (!b) return 0;
        k = wcslen(w);
        if (k + 1 + wcslen(b) >= MAX_PATH) { free(b); return 0; }
        w[k] = L'\\'; w[k + 1] = 0;
        wcscat(w, b);
        free(b);
        a = GetFileAttributesW(w);
        return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
    }
#else
    {
        static const char *const dirs[] = { "/lib/", "/lib64/", "/usr/lib/", "/usr/lib64/", "/lib/x86_64-linux-gnu/",
                                            "/usr/lib/x86_64-linux-gnu/", "/lib/aarch64-linux-gnu/", "/usr/lib/aarch64-linux-gnu/", NULL };
        int i;
        char p[1024];
        for (i = 0; dirs[i]; i++) {
            snprintf(p, sizeof p, "%s%s", dirs[i], base_name);
            if (access(p, F_OK) == 0) return 1;
        }
        return 0;
    }
#endif
}

void *bbf_dl_sym(void *lib, const char *name) {
    if (!lib || !name) return NULL;
#if defined(_WIN32)
    {
        FARPROC f = GetProcAddress((HMODULE)lib, name);
        void *p;
        memcpy(&p, &f, sizeof p);   /* function -> object pointer without a pedantic cast */
        return p;
    }
#else
    return dlsym(lib, name);
#endif
}

int bbf_dl_path(void *lib, const char *symbol, char *out, size_t cap) {
    if (!lib || !out || cap < 8) return BBF_E_ARG;
    out[0] = 0;
#if defined(_WIN32)
    (void)symbol;
    {
        wchar_t w[32768];
        DWORD n = GetModuleFileNameW((HMODULE)lib, w, 32768);
        int m;
        if (!n || n >= 32768) return BBF_E_IO;
        m = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
        return m > 0 ? BBF_OK : BBF_E_ARG;
    }
#else
    {
        Dl_info di;
        void *s = symbol ? dlsym(lib, symbol) : NULL;
        if (!s || !dladdr(s, &di) || !di.dli_fname || strlen(di.dli_fname) >= cap) return BBF_E_IO;
        memcpy(out, di.dli_fname, strlen(di.dli_fname) + 1);
        return BBF_OK;
    }
#endif
}

int bbf_dl_close(void *lib) {
    if (!lib) return BBF_E_ARG;
#if defined(_WIN32)
    return FreeLibrary((HMODULE)lib) ? BBF_OK : BBF_E_MODULE;
#else
    return dlclose(lib) == 0 ? BBF_OK : BBF_E_MODULE;
#endif
}

int bbf_dl_is_loaded(const char *basename) {
    if (!basename || !*basename) return 0;
#if defined(_WIN32)
    {
        wchar_t *w = wide8(basename);
        HMODULE h;
        if (!w) return 0;
        h = GetModuleHandleW(w);
        free(w);
        return h != NULL;
    }
#else
    {
        FILE *f = fopen("/proc/self/maps", "r");
        char line[1400];
        size_t bn = strlen(basename);
        int found = 0;
        if (!f) return 0;
        while (!found && fgets(line, sizeof line, f)) {
            size_t n = strlen(line);
            while (n && (line[n - 1] == '\n' || line[n - 1] == ' ')) line[--n] = 0;
            if (n >= bn + 1 && line[n - bn - 1] == '/' && strcmp(line + n - bn, basename) == 0) found = 1;
        }
        fclose(f);
        return found;
    }
#endif
}

int bbf_random_bytes(void *buf, size_t n) {
    if (!buf && n) return BBF_E_ARG;
    if (!n) return BBF_OK;
#if defined(_WIN32)
    return BCRYPT_SUCCESS(BCryptGenRandom(NULL, (PUCHAR)buf, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) ? BBF_OK : BBF_E_INTERNAL;
#else
    {
        int fd = open("/dev/urandom", O_RDONLY);
        size_t got = 0;
        if (fd < 0) return BBF_E_INTERNAL;
        while (got < n) {
            ssize_t k = read(fd, (char *)buf + got, n - got);
            if (k <= 0) { close(fd); return BBF_E_INTERNAL; }
            got += (size_t)k;
        }
        close(fd);
        return BBF_OK;
    }
#endif
}

int bbf_proc_stats_get(bbf_proc_stats *s) {
    if (!s) return BBF_E_ARG;
    if (s->size < (uint32_t)sizeof *s) return BBF_E_INCOMPATIBLE;
    {
        uint32_t abi = s->abi, size = s->size;
        memset(s, 0, sizeof *s);
        s->abi = abi; s->size = size;
    }
#if defined(_WIN32)
    {
        HANDLE p = GetCurrentProcess();
        PROCESS_MEMORY_COUNTERS_EX pm;
        DWORD hc = 0, me = GetCurrentProcessId();
        FILETIME c, e, k, u;
        HMODULE mods[1024];
        DWORD needed = 0;
        HANDLE snap;
        memset(&pm, 0, sizeof pm);
        pm.cb = sizeof pm;
        if (GetProcessMemoryInfo(p, (PROCESS_MEMORY_COUNTERS *)&pm, sizeof pm)) {
            s->working_set = pm.WorkingSetSize; s->peak_working_set = pm.PeakWorkingSetSize;
            s->private_bytes = pm.PrivateUsage; s->peak_private_bytes = pm.PeakPagefileUsage;
        }
        if (GetProcessHandleCount(p, &hc)) s->handles = (int)hc;
        if (GetProcessTimes(p, &c, &e, &k, &u)) {
            s->cpu_kernel_s = (double)(((uint64_t)k.dwHighDateTime << 32) | k.dwLowDateTime) / 1e7;
            s->cpu_user_s = (double)(((uint64_t)u.dwHighDateTime << 32) | u.dwLowDateTime) / 1e7;
        }
        if (EnumProcessModules(p, mods, sizeof mods, &needed)) s->loaded_modules = (int)(needed / sizeof(HMODULE));
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            THREADENTRY32 te;
            te.dwSize = sizeof te;
            if (Thread32First(snap, &te)) do { if (te.th32OwnerProcessID == me) s->threads++; } while (Thread32Next(snap, &te));
            CloseHandle(snap);
        }
    }
    return BBF_OK;
#else
    {
        FILE *f = fopen("/proc/self/status", "r");
        char line[256];
        DIR *d;
        struct dirent *e;
        struct rusage ru;
        if (f) {
            while (fgets(line, sizeof line, f)) {
                unsigned long long v;
                if (sscanf(line, "VmRSS: %llu", &v) == 1) s->working_set = v * 1024u;
                else if (sscanf(line, "VmHWM: %llu", &v) == 1) s->peak_working_set = v * 1024u;
                else if (sscanf(line, "RssAnon: %llu", &v) == 1) s->private_bytes = v * 1024u;
                else if (sscanf(line, "Threads: %llu", &v) == 1) s->threads = (int)v;
            }
            fclose(f);
        }
        d = opendir("/proc/self/fd");
        if (d) { while ((e = readdir(d)) != NULL) if (e->d_name[0] != '.') s->handles++; closedir(d); }
        f = fopen("/proc/self/maps", "r");
        if (f) { while (fgets(line, sizeof line, f)) if (strstr(line, ".so")) s->loaded_modules++; fclose(f); }
        if (getrusage(RUSAGE_SELF, &ru) == 0) {
            s->cpu_user_s = (double)ru.ru_utime.tv_sec + (double)ru.ru_utime.tv_usec / 1e6;
            s->cpu_kernel_s = (double)ru.ru_stime.tv_sec + (double)ru.ru_stime.tv_usec / 1e6;
        }
    }
    return BBF_OK;
#endif
}
