/* gh_plat.c — see gh_plat.h */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "gh_plat.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <process.h>
#else
#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

/* ---------------------------------------------------------------- log */
static FILE *g_logf;
#define RING 512
static char g_ring[RING][240];
static int g_ring_n;
#ifdef _WIN32
static SRWLOCK g_lock = SRWLOCK_INIT;
#define LOCK() AcquireSRWLockExclusive(&g_lock)
#define UNLOCK() ReleaseSRWLockExclusive(&g_lock)
#else
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&g_lock)
#define UNLOCK() pthread_mutex_unlock(&g_lock)
#endif
void gh_set_log(void *f) { g_logf = (FILE *)f; }
static void host_log(int level, const char *id, const char *msg) {
    LOCK();
    snprintf(g_ring[g_ring_n % RING], sizeof g_ring[0], "%s", msg ? msg : "");
    g_ring_n++;
    if (g_logf) { fprintf(g_logf, "[%s L%d] %s\n", id ? id : "?", level, msg ? msg : ""); fflush(g_logf); }
    UNLOCK();
}
int gh_log_contains(const char *needle) {
    int i, n, hit = 0;
    LOCK();
    n = g_ring_n < RING ? g_ring_n : RING;
    for (i = 0; i < n && !hit; i++) hit = strstr(g_ring[i], needle) != NULL;
    UNLOCK();
    return hit;
}

/* ---------------------------------------------------------------- host api */
static char g_packages_root[1024];
static const void *host_require(const char *mid, const char *cap, bbf_module_inst **p) { (void)mid; (void)cap; if (p) *p = NULL; return NULL; }
static const char *host_path(int kind) { return kind == BBF_ROOT_PACKAGES ? g_packages_root : ""; }
static const char *host_locale(void) { return "fa"; }
static int host_net(void) { return 0; }   /* local-first: neither engine may need the network */

/* ---------------------------------------------------------------- time, memory */
double gh_now_ms(void) {
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
#endif
}
void gh_sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}
void gh_mem_now(gh_mem *m) {
    memset(m, 0, sizeof *m);
#ifdef _WIN32
    {
        PROCESS_MEMORY_COUNTERS_EX pc;
        DWORD hc = 0;
        memset(&pc, 0, sizeof pc);
        pc.cb = sizeof pc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pc, sizeof pc)) {
            m->private_bytes = (int64_t)pc.PrivateUsage;
            m->working_set = (int64_t)pc.WorkingSetSize;
            m->peak_working_set = (int64_t)pc.PeakWorkingSetSize;
            m->peak_private = (int64_t)pc.PeakPagefileUsage;
        }
        if (GetProcessHandleCount(GetCurrentProcess(), &hc)) m->handles = hc;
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
            if (sscanf(line, "Threads: %lld", &v) == 1) m->threads = v;
        }
        if (f) fclose(f);
        m->peak_private = m->private_bytes;
    }
#endif
}

/* ---------------------------------------------------------------- runtime pinning */
#define MAXPIN 32
static char g_pinned_dirs[4][1024];
static int g_pinned_n;
int gh_runtime_pin(const char *dir, int *pinned, char *err, size_t cap) {
    int i, n = 0;
    if (pinned) *pinned = 0;
    for (i = 0; i < g_pinned_n; i++)
        if (!strcmp(g_pinned_dirs[i], dir)) return BBF_OK;   /* already pinned: never reloaded in this process */
#ifdef _WIN32
    {
        static int once;
        wchar_t w[1100], pat[1100];
        WIN32_FIND_DATAW fd;
        HANDLE fh;
        if (!once) { SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS); once = 1; }
        MultiByteToWideChar(CP_UTF8, 0, dir, -1, w, 1100);
        if (!AddDllDirectory(w)) {   /* stays on the search path for the process lifetime */
            snprintf(err, cap, "AddDllDirectory(%s) failed: %lu", dir, GetLastError());
            return BBF_E_MODULE;
        }
        _snwprintf(pat, 1100, L"%ls\\*.dll", w);
        fh = FindFirstFileW(pat, &fd);
        if (fh == INVALID_HANDLE_VALUE) { snprintf(err, cap, "no DLLs in %s", dir); return BBF_E_MODULE; }
        do {
            wchar_t full[1300];
            HMODULE hm;
            _snwprintf(full, 1300, L"%ls\\%ls", w, fd.cFileName);
            hm = LoadLibraryExW(full, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            if (!hm) { snprintf(err, cap, "pin %ls failed: %lu", fd.cFileName, GetLastError()); FindClose(fh); return BBF_E_MODULE; }
            n++;   /* handle intentionally never freed: process-lifetime pin */
        } while (FindNextFileW(fh, &fd));
        FindClose(fh);
    }
#else
    (void)err; (void)cap;
#endif
    if (g_pinned_n < 4) snprintf(g_pinned_dirs[g_pinned_n++], sizeof g_pinned_dirs[0], "%s", dir);
    if (pinned) *pinned = n;
    return BBF_OK;
}

int gh_dll_is_loaded(const char *path) {
#ifdef _WIN32
    wchar_t w[1100];
    HMODULE h;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1100);
    h = GetModuleHandleW(w);
    return h != NULL;
#else
    void *h = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (h) dlclose(h);
    return h != NULL;
#endif
}

/* ---------------------------------------------------------------- modules */
int gh_module_load(gh_module *m, const char *dll_path, const char *package_dir, const char *packages_root, const char *cap,
                   size_t min_size, char *err, size_t errcap) {
    bbf_module_entry_fn entry = NULL;
    char e2[512] = "";
    double t0 = gh_now_ms();
    int rc;
    memset(m, 0, sizeof *m);
    snprintf(m->path, sizeof m->path, "%s", dll_path);
    if (packages_root) snprintf(g_packages_root, sizeof g_packages_root, "%s", packages_root);
#ifdef _WIN32
    {
        wchar_t w[1100];
        static int once;
        if (!once) { SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS); once = 1; }
        MultiByteToWideChar(CP_UTF8, 0, dll_path, -1, w, 1100);
        m->dll = LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!m->dll) { snprintf(err, errcap, "LoadLibraryExW(%s) failed: %lu", dll_path, GetLastError()); return BBF_E_MODULE; }
        entry = (bbf_module_entry_fn)(void (*)(void))GetProcAddress((HMODULE)m->dll, BBF_MODULE_ENTRY_SYMBOL);
    }
#else
    m->dll = dlopen(dll_path, RTLD_NOW | RTLD_LOCAL);
    if (!m->dll) { snprintf(err, errcap, "dlopen: %s", dlerror()); return BBF_E_MODULE; }
    *(void **)&entry = dlsym(m->dll, BBF_MODULE_ENTRY_SYMBOL);
#endif
    m->load_ms = gh_now_ms() - t0;
    if (!entry) { snprintf(err, errcap, "missing %s", BBF_MODULE_ENTRY_SYMBOL); gh_module_unload(m, NULL); return BBF_E_MODULE; }
    m->desc = entry(BBF_MODULE_ABI);
    if (!m->desc || m->desc->abi != BBF_MODULE_ABI || m->desc->size < BBF_MODULE_DESC_MIN_SIZE || m->desc->core_api_min > 1 ||
        m->desc->core_api_max < 1 || !m->desc->create || !m->desc->destroy || !m->desc->query || !m->desc->active_work ||
        !m->desc->cancel_all || !m->desc->resources) {
        snprintf(err, errcap, "module descriptor incompatible");
        m->desc = NULL;
        gh_module_unload(m, NULL);
        return BBF_E_INCOMPATIBLE;
    }
    m->api.abi = BBF_MODULE_ABI;
    m->api.size = sizeof m->api;
    m->api.core_api = 1;
    m->api.log = host_log;
    m->api.require = host_require;
    m->api.path = host_path;
    m->api.locale = host_locale;
    m->api.network_available = host_net;
    t0 = gh_now_ms();
    rc = m->desc->create(&m->api, package_dir ? package_dir : "", &m->inst, e2, sizeof e2);
    m->create_ms = gh_now_ms() - t0;
    if (rc != BBF_OK) { snprintf(err, errcap, "create: %d %s", rc, e2); m->inst = NULL; gh_module_unload(m, NULL); return rc; }
    m->table = m->desc->query(m->inst, cap);
    if (!m->table || ((const uint32_t *)m->table)[0] != BBF_INTEROP_ABI || ((const uint32_t *)m->table)[1] < min_size) {
        snprintf(err, errcap, "%s table missing or too small", cap);
        gh_module_unload(m, NULL);
        return BBF_E_INCOMPATIBLE;
    }
    return BBF_OK;
}

int gh_module_unload(gh_module *m, int *still_mapped) {
    if (still_mapped) *still_mapped = 0;
    if (m->desc && m->inst) {
        if (m->desc->active_work(m->inst) != 0) return BBF_E_BUSY;
        m->desc->destroy(m->inst);
    }
    m->inst = NULL;
    m->desc = NULL;
    m->table = NULL;
    if (m->dll) {
#ifdef _WIN32
        FreeLibrary((HMODULE)m->dll);
#else
        dlclose(m->dll);
#endif
        m->dll = NULL;
        if (still_mapped) *still_mapped = gh_dll_is_loaded(m->path);
    }
    return BBF_OK;
}

/* ---------------------------------------------------------------- threads */
struct gh_thread {
    void (*fn)(void *);
    void *arg;
#ifdef _WIN32
    HANDLE h;
#else
    pthread_t t;
#endif
};
#ifdef _WIN32
static unsigned __stdcall tramp(void *p) { gh_thread *t = (gh_thread *)p; t->fn(t->arg); return 0; }
#else
static void *tramp(void *p) { gh_thread *t = (gh_thread *)p; t->fn(t->arg); return NULL; }
#endif
gh_thread *gh_thread_start(void (*fn)(void *), void *arg) {
    gh_thread *t = (gh_thread *)calloc(1, sizeof *t);
    t->fn = fn;
    t->arg = arg;
#ifdef _WIN32
    t->h = (HANDLE)_beginthreadex(NULL, 0, tramp, t, 0, NULL);
#else
    pthread_create(&t->t, NULL, tramp, t);
#endif
    return t;
}
void gh_thread_join(gh_thread *t) {
    if (!t) return;
#ifdef _WIN32
    WaitForSingleObject(t->h, INFINITE);
    CloseHandle(t->h);
#else
    pthread_join(t->t, NULL);
#endif
    free(t);
}
