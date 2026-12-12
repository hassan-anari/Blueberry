/* Engineering host for subtitle@1 (see bbsub_host.h). Windows + POSIX. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbsub_host.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static bbsub_host *g_host;
static void h_log(int level, const char *module_id, const char *msg) {
    if (g_host) { g_host->log_lines++; if (level >= 3) g_host->log_errors++; }
    if (getenv("BBSUB_VERBOSE")) fprintf(stderr, "[%s %d] %s\n", module_id, level, msg);
}
static const char *h_path(int kind) { return g_host && kind == 2 /* BBF_ROOT_PACKAGES */ ? g_host->packages_root : NULL; }
static const char *h_locale(void) { return "fa"; }
static int h_net(void) { return 0; }
static const void *h_require(const char *a, const char *b, bbf_module_inst **p) { (void)a; (void)b; if (p) *p = NULL; return NULL; }

#ifdef _WIN32
static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0); wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n); return w;
}
#endif

int bbsub_load(bbsub_host *h, const char *path, const char *packages_root, char *err, size_t cap) {
    memset(h, 0, sizeof *h);
    g_host = h;
    snprintf(h->packages_root, sizeof h->packages_root, "%s", packages_root ? packages_root : "");
    snprintf(h->module_path, sizeof h->module_path, "%s", path);
#ifdef _WIN32
    wchar_t *w = wide(path); h->lib = LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH); free(w);
    if (!h->lib) { snprintf(err, cap, "LoadLibrary failed (%lu)", GetLastError()); return BBF_E_MODULE; }
    bbf_module_entry_fn entry = (bbf_module_entry_fn)(void (*)(void))GetProcAddress((HMODULE)h->lib, BBF_MODULE_ENTRY_SYMBOL);
#else
    h->lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h->lib) { snprintf(err, cap, "dlopen failed: %s", dlerror()); return BBF_E_MODULE; }
    bbf_module_entry_fn entry;
    *(void **)(&entry) = dlsym(h->lib, BBF_MODULE_ENTRY_SYMBOL);
#endif
    if (!entry) { snprintf(err, cap, "no %s export", BBF_MODULE_ENTRY_SYMBOL); bbsub_unload(h); return BBF_E_MODULE; }
    const bbf_module_desc *d = entry(BBF_MODULE_ABI);
    if (!d || d->abi != BBF_MODULE_ABI || d->size < BBF_MODULE_DESC_MIN_SIZE || !d->id || !d->version || !d->create || !d->destroy ||
        !d->query || !d->active_work || !d->cancel_all || !d->resources || d->core_api_min > 1 || d->core_api_max < 1) {
        snprintf(err, cap, "descriptor rejected (negotiation rules of bbf_module_negotiate)"); bbsub_unload(h); return BBF_E_INCOMPATIBLE; }
    h->desc = d;
    h->api.abi = BBF_MODULE_ABI; h->api.size = (uint32_t)sizeof h->api; h->api.core_api = 1;
    h->api.log = h_log; h->api.require = h_require; h->api.path = h_path; h->api.locale = h_locale; h->api.network_available = h_net;
    char e2[256] = "";
    int rc = d->create(&h->api, ".", &h->inst, e2, sizeof e2);
    if (rc) { snprintf(err, cap, "create failed %d: %s", rc, e2); h->desc = NULL; bbsub_unload(h); return rc; }
    const bbf_engine_v1 *t = (const bbf_engine_v1 *)d->query(h->inst, BBF_CAP_SUBTITLE_V1);
    if (!t || t->abi != BBF_INTEROP_ABI || t->size < BBF_ENGINE_V1_MIN_SIZE || !t->describe || !t->run || !t->free_mem) {
        snprintf(err, cap, "subtitle@1 table rejected"); bbsub_unload(h); return BBF_E_INCOMPATIBLE; }
    h->eng = t;
    return BBF_OK;
}

int bbsub_unload(bbsub_host *h) {
    int aw = 0;
    if (h->desc && h->inst) {
        aw = h->desc->active_work(h->inst);
        h->desc->destroy(h->inst);
    }
    h->inst = NULL; h->eng = NULL; h->desc = NULL;
    if (h->lib) {
#ifdef _WIN32
        FreeLibrary((HMODULE)h->lib);
#else
        dlclose(h->lib);
#endif
    }
    h->lib = NULL;
    if (g_host == h) g_host = NULL;
    return aw;
}

int bbsub_run(bbsub_host *h, const char *req, const char *const *paths, int npaths, const bbf_progress *pr, bbsub_res *r) {
    memset(r, 0, sizeof *r);
    char *out = NULL;
    double t0 = bbsub_now();
    r->status = h->eng->run(h->inst, req, paths, npaths, pr, &out, r->err, sizeof r->err);
    r->ms = (bbsub_now() - t0) * 1000;
    if (out) {
        size_t n = strlen(out);
        r->json = (char *)malloc(n + 1);
        if (r->json) memcpy(r->json, out, n + 1);
        h->eng->free_mem(out);
    }
    return r->status;
}
void bbsub_res_free(bbsub_res *r) { free(r->json); r->json = NULL; }

double bbsub_now(void) {
#ifdef _WIN32
    static LARGE_INTEGER f; LARGE_INTEGER c; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
#endif
}
void bbsub_sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L}; nanosleep(&ts, NULL);
#endif
}
uint64_t bbsub_private_bytes(void) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX pmc; memset(&pmc, 0, sizeof pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc);
    return pmc.PrivateUsage;
#else
    long pages = 0, rss = 0; FILE *f = fopen("/proc/self/statm", "r");
    if (f) { if (fscanf(f, "%ld %ld", &pages, &rss) != 2) pages = 0; fclose(f); }
    (void)rss;
    return (uint64_t)pages * 4096u;
#endif
}
uint64_t bbsub_working_set(void) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc; memset(&pmc, 0, sizeof pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc);
    return pmc.WorkingSetSize;
#else
    long pages = 0, rss = 0; FILE *f = fopen("/proc/self/statm", "r");
    if (f) { if (fscanf(f, "%ld %ld", &pages, &rss) != 2) rss = 0; fclose(f); }
    return (uint64_t)rss * 4096u;
#endif
}

static FILE *u8open(const char *p, const char *m) {
#ifdef _WIN32
    wchar_t *a = wide(p), *b = wide(m); FILE *f = _wfopen(a, b); free(a); free(b); return f;
#else
    return fopen(p, m);
#endif
}
char *bbsub_read(const char *path, size_t *len) {
    FILE *f = u8open(path, "rb"); if (!f) return NULL;
    size_t n = 0, c = 0, k; char *b = NULL, tmp[65536];
    while ((k = fread(tmp, 1, sizeof tmp, f)) > 0) {
        if (n + k + 1 > c) { c = (n + k + 1) * 2; char *nb = (char *)realloc(b, c); if (!nb) { free(b); fclose(f); return NULL; } b = nb; }
        memcpy(b + n, tmp, k); n += k;
    }
    fclose(f);
    if (!b) { b = (char *)malloc(1); if (!b) return NULL; }
    b[n] = 0; if (len) *len = n;
    return b;
}
int bbsub_write(const char *path, const void *data, size_t len) {
    FILE *f = u8open(path, "wb"); if (!f) return -1;
    size_t w = fwrite(data, 1, len, f); int rc = fclose(f);
    return w == len && !rc ? 0 : -1;
}
int bbsub_exists(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path); DWORD a = GetFileAttributesW(w); free(w); return a != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st; return stat(path, &st) == 0;
#endif
}
int bbsub_mkdir(const char *path) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) if (*p == '/' || *p == '\\') { char c = *p; *p = 0;
#ifdef _WIN32
        if (!(p == tmp + 2 && tmp[1] == ':')) { wchar_t *w = wide(tmp); CreateDirectoryW(w, NULL); free(w); }
#else
        mkdir(tmp, 0755);
#endif
        *p = c; }
#ifdef _WIN32
    wchar_t *w = wide(tmp); CreateDirectoryW(w, NULL); free(w);
#else
    mkdir(tmp, 0755);
#endif
    return bbsub_exists(path) ? 0 : -1;
}
void bbsub_join(char *out, size_t cap, const char *a, const char *b) {
    size_t n = strlen(a);
#ifdef _WIN32
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    if (n && (a[n - 1] == '/' || a[n - 1] == '\\')) snprintf(out, cap, "%s%s", a, b); else snprintf(out, cap, "%s%c%s", a, sep, b);
}
int bbsub_remove(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path); int r = DeleteFileW(w) ? 0 : -1; free(w); return r;
#else
    return unlink(path);
#endif
}
int bbsub_list_files(const char *dir, const char *prefix, char (*names)[256], int cap) {
    int n = 0; size_t pl = strlen(prefix);
#ifdef _WIN32
    char pat[1100]; bbsub_join(pat, sizeof pat, dir, "*");
    wchar_t *w = wide(pat); WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(w, &fd); free(w);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do { char nm[512]; WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, nm, sizeof nm, NULL, NULL);
        if (!strncmp(nm, prefix, pl) && n < cap) snprintf(names[n++], 256, "%s", nm); } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir); if (!d) return 0; struct dirent *e;
    while ((e = readdir(d))) if (!strncmp(e->d_name, prefix, pl) && n < cap) snprintf(names[n++], 256, "%s", e->d_name);
    closedir(d);
#endif
    return n;
}

struct bbsub_thread {
#ifdef _WIN32
    HANDLE h;
#else
    pthread_t t;
#endif
    void (*fn)(void *); void *arg;
};
#ifdef _WIN32
static DWORD WINAPI tramp(LPVOID p) { bbsub_thread *t = (bbsub_thread *)p; t->fn(t->arg); return 0; }
#else
static void *tramp(void *p) { bbsub_thread *t = (bbsub_thread *)p; t->fn(t->arg); return NULL; }
#endif
bbsub_thread *bbsub_thread_start(void (*fn)(void *), void *arg) {
    bbsub_thread *t = (bbsub_thread *)calloc(1, sizeof *t); if (!t) return NULL;
    t->fn = fn; t->arg = arg;
#ifdef _WIN32
    t->h = CreateThread(NULL, 0, tramp, t, 0, NULL); if (!t->h) { free(t); return NULL; }
#else
    if (pthread_create(&t->t, NULL, tramp, t)) { free(t); return NULL; }
#endif
    return t;
}
void bbsub_thread_join(bbsub_thread *t) {
    if (!t) return;
#ifdef _WIN32
    WaitForSingleObject(t->h, INFINITE); CloseHandle(t->h);
#else
    pthread_join(t->t, NULL);
#endif
    free(t);
}
