/* See bbm_host.h. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbm_host.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <malloc.h>
#include <process.h>
#else
#include <dlfcn.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#endif

/* ------------------------------------------------------------------ log capture */
static FILE *g_logf;
static int g_echo = 1;
#define RING 256
static char g_ring[RING][256];
static int g_ring_n;
#ifdef _WIN32
static SRWLOCK g_log_lock = SRWLOCK_INIT;
#define LOCK() AcquireSRWLockExclusive(&g_log_lock)
#define UNLOCK() ReleaseSRWLockExclusive(&g_log_lock)
#else
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&g_log_lock)
#define UNLOCK() pthread_mutex_unlock(&g_log_lock)
#endif

void bbm_host_set_log(FILE *f, int echo) { g_logf = f; g_echo = echo; }
static void host_log(int level, const char *id, const char *msg) {
    LOCK();
    snprintf(g_ring[g_ring_n % RING], sizeof g_ring[0], "%s", msg);
    g_ring_n++;
    if (g_echo) fprintf(stderr, "  [module %s L%d] %s\n", id, level, msg);
    if (g_logf) { fprintf(g_logf, "[%s L%d] %s\n", id, level, msg); fflush(g_logf); }
    UNLOCK();
}
int bbm_host_log_contains(const char *needle) {
    int i, n, hit = 0;
    LOCK();
    n = g_ring_n < RING ? g_ring_n : RING;
    for (i = 0; i < n && !hit; i++) hit = strstr(g_ring[i], needle) != NULL;
    UNLOCK();
    return hit;
}
int bbm_host_log_find(const char *needle, char *out, size_t cap) {
    int i, hit = 0;
    LOCK();
    for (i = g_ring_n - 1; i >= 0 && i >= g_ring_n - RING && !hit; i--)
        if (strstr(g_ring[i % RING], needle)) { snprintf(out, cap, "%s", g_ring[i % RING]); hit = 1; }
    UNLOCK();
    return hit;
}
void bbm_host_log_clear(void) { LOCK(); g_ring_n = 0; UNLOCK(); }

static const void *host_require(const char *mid, const char *cap, bbf_module_inst **p) { (void)mid; (void)cap; if (p) *p = NULL; return NULL; }
static const char *host_path(int kind) { (void)kind; return ""; }
static const char *host_locale(void) { return "en"; }
static int host_net(void) { return 0; }   /* the media module must never need the network */

/* ------------------------------------------------------------------ module load */
int bbm_host_load(bbm_host *h, const char *module_path, const char *runtime_dir, char *err, size_t cap) {
    bbf_module_entry_fn entry;
    char e2[512] = "";
    double t0 = bbm_now_ms();
    int rc;
    memset(h, 0, sizeof *h);
#ifdef _WIN32
    {
        wchar_t w[2048];
        static int once;
        if (!once) { SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS); once = 1; }
        if (runtime_dir && *runtime_dir) {
            MultiByteToWideChar(CP_UTF8, 0, runtime_dir, -1, w, 2048);
            if (!AddDllDirectory(w)) { snprintf(err, cap, "AddDllDirectory(%s) failed: %lu", runtime_dir, GetLastError()); return BBF_E_MODULE; }
        }
        MultiByteToWideChar(CP_UTF8, 0, module_path, -1, w, 2048);
        h->dll = LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!h->dll) { snprintf(err, cap, "LoadLibraryExW(%s) failed: error %lu", module_path, GetLastError()); return BBF_E_MODULE; }
        entry = (bbf_module_entry_fn)(void (*)(void))GetProcAddress((HMODULE)h->dll, BBF_MODULE_ENTRY_SYMBOL);
    }
#else
    (void)runtime_dir;   /* POSIX dev hosts: runtime found through the module's rpath / LD_LIBRARY_PATH */
    h->dll = dlopen(module_path, RTLD_NOW | RTLD_LOCAL);
    if (!h->dll) { snprintf(err, cap, "dlopen: %s", dlerror()); return BBF_E_MODULE; }
    *(void **)&entry = dlsym(h->dll, BBF_MODULE_ENTRY_SYMBOL);
#endif
    h->load_ms = bbm_now_ms() - t0;
    if (!entry) { snprintf(err, cap, "missing %s", BBF_MODULE_ENTRY_SYMBOL); bbm_host_unload(h, NULL); return BBF_E_MODULE; }
    h->desc = entry(BBF_MODULE_ABI);
    /* negotiation rules of bbf_module_negotiate (bbf_module.h) */
    if (!h->desc || h->desc->abi != BBF_MODULE_ABI || h->desc->size < BBF_MODULE_DESC_MIN_SIZE ||
        h->desc->core_api_min > 1 || h->desc->core_api_max < 1) {
        snprintf(err, cap, "descriptor incompatible"); bbm_host_unload(h, NULL); return BBF_E_INCOMPATIBLE;
    }
    if (!h->desc->id || !h->desc->version || !h->desc->create || !h->desc->destroy || !h->desc->query ||
        !h->desc->active_work || !h->desc->cancel_all || !h->desc->resources) {
        snprintf(err, cap, "descriptor incomplete"); bbm_host_unload(h, NULL); return BBF_E_FORMAT;
    }
    h->api.abi = BBF_MODULE_ABI;
    h->api.size = sizeof h->api;
    h->api.core_api = 1;
    h->api.log = host_log;
    h->api.require = host_require;
    h->api.path = host_path;
    h->api.locale = host_locale;
    h->api.network_available = host_net;
    t0 = bbm_now_ms();
    rc = h->desc->create(&h->api, "", &h->inst, e2, sizeof e2);
    h->create_ms = bbm_now_ms() - t0;
    if (rc != BBF_OK) { snprintf(err, cap, "create: %d %s", rc, e2); h->desc = NULL; bbm_host_unload(h, NULL); return rc; }
    h->media = (const bbf_media_v1 *)h->desc->query(h->inst, BBF_CAP_MEDIA_V1);
    /* bbf_cap_table_check(table, BBF_INTEROP_ABI, BBF_MEDIA_V1_MIN_SIZE) */
    if (!h->media || h->media->abi != BBF_INTEROP_ABI || h->media->size < BBF_MEDIA_V1_MIN_SIZE) {
        snprintf(err, cap, "media@1 table missing or too small");
        bbm_host_unload(h, NULL);
        return BBF_E_INCOMPATIBLE;
    }
    return BBF_OK;
}

int bbm_host_unload(bbm_host *h, double *teardown_ms) {
    double t0 = bbm_now_ms();
    if (h->desc && h->inst) {
        if (h->desc->active_work(h->inst) != 0) return BBF_E_BUSY;   /* never unload under live work */
        h->desc->destroy(h->inst);
    }
    h->inst = NULL;
    h->media = NULL;
    h->desc = NULL;
    if (h->dll) {
#ifdef _WIN32
        FreeLibrary((HMODULE)h->dll);
#else
        dlclose(h->dll);
#endif
    }
    h->dll = NULL;
    if (teardown_ms) *teardown_ms = bbm_now_ms() - t0;
    return BBF_OK;
}

/* ------------------------------------------------------------------ platform helpers */
double bbm_now_ms(void) {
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
void bbm_sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}
void bbm_mem_now(bbm_mem *m) {
    memset(m, 0, sizeof *m);
#ifdef _WIN32
    {
        PROCESS_MEMORY_COUNTERS_EX pc;
        memset(&pc, 0, sizeof pc);
        pc.cb = sizeof pc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pc, sizeof pc)) {
            m->private_bytes = (int64_t)pc.PrivateUsage;
            m->working_set = (int64_t)pc.WorkingSetSize;
            m->peak_working_set = (int64_t)pc.PeakWorkingSetSize;
        }
    }
#else
    {
        FILE *f = fopen("/proc/self/status", "r");
        char line[256];
        while (f && fgets(line, sizeof line, f)) {
            long long v;
            if (sscanf(line, "VmRSS: %lld kB", &v) == 1) m->working_set = v * 1024;
            if (sscanf(line, "VmHWM: %lld kB", &v) == 1) m->peak_working_set = v * 1024;
            if (sscanf(line, "VmData: %lld kB", &v) == 1) m->private_bytes = v * 1024;
        }
        if (f) fclose(f);
    }
#endif
}
void bbm_heap_trim(void) {
#ifdef _WIN32
    _heapmin();
    HeapCompact(GetProcessHeap(), 0);
#endif
}
double bbm_cpu_ms(void) {
#ifdef _WIN32
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
    return ((double)(((uint64_t)k.dwHighDateTime << 32) | k.dwLowDateTime) + (double)(((uint64_t)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 1e4;
#else
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec * 1000.0 + ru.ru_utime.tv_usec / 1000.0 + ru.ru_stime.tv_sec * 1000.0 + ru.ru_stime.tv_usec / 1000.0;
#endif
}

struct bbm_thread {
#ifdef _WIN32
    HANDLE h;
#else
    pthread_t t;
#endif
    void (*fn)(void *);
    void *arg;
};
#ifdef _WIN32
static unsigned __stdcall tramp(void *p) { bbm_thread *t = (bbm_thread *)p; t->fn(t->arg); return 0; }
#else
static void *tramp(void *p) { bbm_thread *t = (bbm_thread *)p; t->fn(t->arg); return NULL; }
#endif
bbm_thread *bbm_thread_start(void (*fn)(void *), void *arg) {
    bbm_thread *t = (bbm_thread *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->fn = fn;
    t->arg = arg;
#ifdef _WIN32
    t->h = (HANDLE)_beginthreadex(NULL, 0, tramp, t, 0, NULL);
    if (!t->h) { free(t); return NULL; }
#else
    if (pthread_create(&t->t, NULL, tramp, t)) { free(t); return NULL; }
#endif
    return t;
}
void bbm_thread_join(bbm_thread *t) {
    if (!t) return;
#ifdef _WIN32
    WaitForSingleObject(t->h, INFINITE);
    CloseHandle(t->h);
#else
    pthread_join(t->t, NULL);
#endif
    free(t);
}
int bbm_file_exists(const char *p) {
#ifdef _WIN32
    wchar_t w[2048];
    MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 2048);
    return GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
#else
    return access(p, F_OK) == 0;
#endif
}
int bbm_setenv(const char *k, const char *v) {
#ifdef _WIN32
    return SetEnvironmentVariableA(k, v) ? 0 : -1;
#else
    return v ? setenv(k, v, 1) : unsetenv(k);
#endif
}

void bbm_getenv(const char *k, char *out, size_t cap) {
#ifdef _WIN32
    if (!GetEnvironmentVariableA(k, out, (DWORD)cap)) out[0] = 0;
#else
    const char *v = getenv(k);
    snprintf(out, cap, "%s", v ? v : "");
#endif
}

void bbm_pin_runtime(const char *runtime_dir) {
#ifdef _WIN32
    static const char *dlls[] = { "avutil-60.dll", "swresample-6.dll", "swscale-9.dll", "avcodec-62.dll", "avformat-62.dll", NULL };
    int i;
    for (i = 0; dlls[i]; i++) {
        char p[1200];
        wchar_t w[1200];
        snprintf(p, sizeof p, "%s\\%s", runtime_dir, dlls[i]);
        MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 1200);
        if (!LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)) fprintf(stderr, "pin %s failed\n", p);
    }
#else
    (void)runtime_dir;
#endif
}
