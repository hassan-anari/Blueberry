/* PH05-M-QA02 (QA-owned) - focused checks that need engine-internal APIs (dir_gpu_open / dir_session_*), which
 * bb_director.dll does not export. Built with the locked MinGW-w64 UCRT64 toolchain against bb3d_core REBUILT from the
 * unmodified tested source 757e2da0a37efa19cf375346f1fcf5704809a813 (declared rebuild, diagnostic only; never used to
 * accept the engine). The DLLs it opens are the EXACT canonical ones: bb_director.dll (no backend symbol) and
 * bb3d_gpu_r3d.dll (refused by its precheck on the runner's system OpenGL 1.1). Reuses qa/phase05/director/gpu/qa_dir_gpu.c
 * (PH05-M-QA01, unchanged) by inclusion.
 *
 *   qa_delta_core refuse OUT ENGINE_DLL BACKEND_DLL CORRUPT_DLL   CPU handle ownership: refused GPU opens release resources
 *   qa_delta_core idle   SCENE OUT                                bounded I013 experiment with per-thread attribution */
#define main qa01_gpu_main_unused
#include "../gpu/qa_dir_gpu.c"
#undef main

typedef LONG (WINAPI *dq_ntqit_fn)(HANDLE, int, PVOID, ULONG, PULONG);
static int thread_report(char *out, size_t cap, double *cpu_other) {
    DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId(); THREADENTRY32 te; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    dq_ntqit_fn q = (dq_ntqit_fn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread"); size_t n = 0; int k = 0;
    out[0] = 0; if (cpu_other) *cpu_other = 0; if (s == INVALID_HANDLE_VALUE) return -1;
    te.dwSize = sizeof te;
    if (Thread32First(s, &te)) do {
        HANDLE h; void *start = NULL; HMODULE mod = NULL; char path[MAX_PATH] = "?", *base; FILETIME a, b, kt, ut; double ms = 0;
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        k++;
        h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (h && q) q(h, 9, &start, sizeof start, NULL);
        if (h && GetThreadTimes(h, &a, &b, &kt, &ut)) { ULARGE_INTEGER x, y; x.LowPart = kt.dwLowDateTime; x.HighPart = kt.dwHighDateTime; y.LowPart = ut.dwLowDateTime; y.HighPart = ut.dwHighDateTime; ms = (double)(x.QuadPart + y.QuadPart) / 10000.0; }
        if (h) CloseHandle(h);
        if (cpu_other) *cpu_other += ms;
        if (start && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)start, &mod)) GetModuleFileNameA(mod, path, sizeof path);
        base = strrchr(path, '\\'); base = base ? base + 1 : path;
        if (n + 1 < cap) n += (size_t)snprintf(out + n, cap - n, "%s[tid %lu %s+0x%llx cpu %.1f ms]", n ? " " : "", (unsigned long)te.th32ThreadID, base,
                                               (unsigned long long)(mod ? (ULONG_PTR)start - (ULONG_PTR)mod : (ULONG_PTR)start), ms);
    } while (Thread32Next(s, &te));
    CloseHandle(s);
    return k;
}
static double thread_cpu_self(void) { FILETIME a, b, k, u; ULARGE_INTEGER x, y; GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u); x.LowPart = k.dwLowDateTime; x.HighPart = k.dwHighDateTime; y.LowPart = u.dwLowDateTime; y.HighPart = u.dwHighDateTime; return (double)(x.QuadPart + y.QuadPart) / 10000.0; }

/* ------------------------------------------------------------------ CPU handle ownership (R2) */
static int cmd_refuse(const char *out, const char *engine_dll, const char *backend_dll, const char *corrupt) {
    char missing[900], why[300], who[3000]; int k, i;
    struct { const char *id, *name, *path; int n; int strict_private; } c[5];
    snprintf(missing, sizeof missing, "%s/no_such_gpu_backend.dll", out);
    c[0].id = "Q12-01"; c[0].name = "no backend installed (NULL path; the CPU-only product path)"; c[0].path = NULL; c[0].n = 300; c[0].strict_private = 1;
    c[1].id = "Q12-02"; c[1].name = "missing file"; c[1].path = missing; c[1].n = 300; c[1].strict_private = 1;
    c[2].id = "Q12-03"; c[2].name = "exact bb_director.dll (a real DLL without bb3d_gpu_get_backend)"; c[2].path = engine_dll; c[2].n = 300; c[2].strict_private = 1;
    c[3].id = "Q12-04"; c[3].name = "corrupt .dll (not a PE image)"; c[3].path = corrupt; c[3].n = 300; c[3].strict_private = 1;
    c[4].id = "Q12-05"; c[4].name = "exact bb3d_gpu_r3d.dll on system OpenGL 1.1 (GPU thread started, precheck refuses)"; c[4].path = backend_dll; c[4].n = 60; c[4].strict_private = 0;
    { snap s = take(); thread_report(who, sizeof who, NULL); rec("Q12-00", "INFO", "process start: threads %d handles %lu private %.2f MB; other threads: %s", s.threads, s.handles, s.priv, who[0] ? who : "none"); }
    for (k = 0; k < 5; k++) {
        snap a, b; int refused = 0, opened = 0; double t0, ms;
        for (i = 0; i < 5; i++) { dir_gpu *g = dir_gpu_open(c[k].path, NULL, 0, 64, 64, 2000, why, sizeof why); if (g) dir_gpu_close(g, 2000); }
        { double tw = now_ms(); while (dir_gpu_threads_alive() > 0 && now_ms() - tw < 5000) Sleep(20); }
        Sleep(200); a = take(); t0 = now_ms();
        for (i = 0; i < c[k].n; i++) { dir_gpu *g = dir_gpu_open(c[k].path, NULL, 0, 64, 64, 2000, why, sizeof why); if (g) { opened++; dir_gpu_close(g, 2000); } else refused++; }
        ms = now_ms() - t0;
        { double tw = now_ms(); while (dir_gpu_threads_alive() > 0 && now_ms() - tw < 5000) Sleep(20); }
        Sleep(200); b = take();
        CHECK(c[k].id, refused == c[k].n && (long)b.handles - (long)a.handles <= 2 && b.threads - a.threads <= 0 && b.gdi == a.gdi && b.user == a.user && dir_gpu_threads_alive() == 0 && (!c[k].strict_private || b.priv - a.priv < 1.0),
              "%d opens of %s: refused %d (\"%.90s\"), %.1f ms each; handles %lu -> %lu (%+ld), threads %d -> %d, GDI %lu -> %lu, USER %lu -> %lu, private %.2f -> %.2f MB (%+.2f%s), GPU threads alive %d, opengl32 mapped %d",
              c[k].n, c[k].name, refused, why, ms / c[k].n, a.handles, b.handles, (long)b.handles - (long)a.handles, a.threads, b.threads, a.gdi, b.gdi, a.user, b.user, a.priv, b.priv, b.priv - a.priv,
              c[k].strict_private ? "; bound < 1 MB" : "; reported only", dir_gpu_threads_alive(), b.ogl);
        (void)opened;
    }
    printf("qa_delta_core refuse: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* ------------------------------------------------------------------ bounded I013 experiment */
static int cmd_idle(const char *scene, const char *out) {
    char who[3000], w2[3000]; snap a, b; double c0, c1, s0, s1, o0, o1, t0, tw; int i, nt; (void)out;
    { snap s = take(); thread_report(who, sizeof who, NULL); printf("INFO T000 process start (before any engine call): threads %d; other threads: %s\n", s.threads, who[0] ? who : "none"); }
    if (open_session(scene)) { printf("FAIL T001 session open\n"); return 1; }
    for (i = 0; i < 5; i++) cpu_view(960, 540);
    thread_report(who, sizeof who, NULL); printf("INFO T001 after session open + 5 viewport renders: threads %d; other threads: %s\n", take().threads, who[0] ? who : "none");
    /* the original I013 measurement, unchanged, immediately after the work */
    a = take(); c0 = cpu_ms(); s0 = thread_cpu_self(); thread_report(who, sizeof who, &o0); t0 = now_ms(); Sleep(3000); b = take(); c1 = cpu_ms(); s1 = thread_cpu_self(); nt = thread_report(w2, sizeof w2, &o1);
    printf("%s T010 [I013 criterion, as in PH05-M-QA01] idle 3 s with an open session: CPU %.1f ms over %.0f ms (bound < 30), threads %d / %d (bound 1); main thread CPU %.1f ms, other threads CPU %.1f ms; others at end: %s\n",
           c1 - c0 < 30 && a.threads == 1 && b.threads == 1 ? "PASS" : "FAIL", c1 - c0, now_ms() - t0, a.threads, b.threads, s1 - s0, o1 - o0, w2[0] ? w2 : "none");
    (void)nt;
    tw = now_ms(); while (take().threads > 1 && now_ms() - tw < 60000) Sleep(250);
    thread_report(who, sizeof who, NULL); printf("INFO T011 thread count %d after %.0f ms more idle (no engine call); remaining: %s\n", take().threads, now_ms() - tw, who[0] ? who : "none");
    /* the same criterion on a clean baseline: other threads settled first */
    a = take(); c0 = cpu_ms(); s0 = thread_cpu_self(); t0 = now_ms(); Sleep(3000); b = take(); c1 = cpu_ms(); s1 = thread_cpu_self(); thread_report(w2, sizeof w2, NULL);
    printf("%s T012 [I013 criterion, clean baseline] idle 3 s with the session still open: CPU %.1f ms over %.0f ms, threads %d / %d; main thread CPU %.1f ms; others: %s\n",
           c1 - c0 < 30 && a.threads == 1 && b.threads == 1 ? "PASS" : "FAIL", c1 - c0, now_ms() - t0, a.threads, b.threads, s1 - s0, w2[0] ? w2 : "none");
    printf("INFO T013 GPU threads alive (engine-owned threads) %d\n", dir_gpu_threads_alive());
    dir_session_close(SS); dir_catalog_free(CAT);
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 6 && !strcmp(argv[1], "refuse")) return cmd_refuse(argv[2], argv[3], argv[4], argv[5]);
    if (argc >= 4 && !strcmp(argv[1], "idle")) return cmd_idle(argv[2], argv[3]);
    fprintf(stderr, "usage: qa_delta_core refuse OUT ENGINE_DLL BACKEND_DLL CORRUPT_DLL | idle SCENE OUT\n");
    return 2;
}
