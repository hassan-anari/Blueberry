/* CR-002 I01 (final) TEST-ONLY threaded runtime library T (LC-03; never staged, never shipped). Owner: A-CORE.
 * Models a GPU-like runtime that owns a worker thread: bbtestrt_t_start() starts it, bbtestrt_t_stop() stops and joins
 * it. With BB_TEST_ORDER_LOG set, events are appended to that file: "rt_started", "rt_joined" and, when the image is
 * unmapped, "runtime_unmapped live_threads=<n>" (n must be 0: the module joined the thread before destroy() returned). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#if defined(_WIN32)
#include <windows.h>
#define RT_EXPORT __declspec(dllexport)
#else
#include <pthread.h>
#include <time.h>
#define RT_EXPORT __attribute__((visibility("default")))
#endif

static volatile int g_run, g_live, g_ticks;
static void ev(const char *s, int n) {
    const char *p = getenv("BB_TEST_ORDER_LOG");
    FILE *f = p && *p ? fopen(p, "ab") : NULL;
    if (f) { if (n >= 0) fprintf(f, "%s live_threads=%d\n", s, n); else fprintf(f, "%s\n", s); fclose(f); }
}
static void tick(void) {
    while (g_run) {
        g_ticks++;
#if defined(_WIN32)
        Sleep(2);
#else
        { struct timespec ts; ts.tv_sec = 0; ts.tv_nsec = 2000000L; nanosleep(&ts, NULL); }
#endif
    }
}
#if defined(_WIN32)
static HANDLE g_t;
static DWORD WINAPI thr(LPVOID p) { (void)p; tick(); g_live = 0; return 0; }
#else
static pthread_t g_t;
static int g_have;
static void *thr(void *p) { (void)p; tick(); g_live = 0; return NULL; }
#endif

RT_EXPORT int bbtestrt_t_start(void);
RT_EXPORT int bbtestrt_t_stop(void);
RT_EXPORT int bbtestrt_get(void);
RT_EXPORT int bbtestrt_t_start(void) {
    if (g_live) return 0;
    g_run = 1;
    g_live = 1;
#if defined(_WIN32)
    g_t = CreateThread(NULL, 0, thr, NULL, 0, NULL);
    if (!g_t) { g_live = 0; return -1; }
#else
    if (pthread_create(&g_t, NULL, thr, NULL)) { g_live = 0; return -1; }
    g_have = 1;
#endif
    ev("rt_started", -1);
    return 0;
}
RT_EXPORT int bbtestrt_t_stop(void) {
    g_run = 0;
#if defined(_WIN32)
    if (g_t) { WaitForSingleObject(g_t, INFINITE); CloseHandle(g_t); g_t = NULL; }
#else
    if (g_have) { pthread_join(g_t, NULL); g_have = 0; }
#endif
    ev("rt_joined", -1);
    return 0;
}
RT_EXPORT int bbtestrt_get(void) { return g_ticks > 0 ? 1 : 0; }
#if defined(_WIN32)
BOOL WINAPI DllMain(HINSTANCE hi, DWORD why, LPVOID r);
BOOL WINAPI DllMain(HINSTANCE hi, DWORD why, LPVOID r) { (void)hi; (void)r; if (why == DLL_PROCESS_DETACH) ev("runtime_unmapped", g_live); return TRUE; }
#else
__attribute__((destructor)) static void on_unmap(void) { ev("runtime_unmapped", g_live); }
#endif
