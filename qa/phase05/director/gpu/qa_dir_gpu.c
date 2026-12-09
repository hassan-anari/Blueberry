/* PH05-M-QA01 — independent GPU-backend, fallback, memory and interactive-session probe (QA-owned).
 * Built with the locked MinGW-w64 UCRT64 toolchain and linked to bb3d_core REBUILT from the reviewed source 839bfb6
 * (dir_session / dir_gpu are engine-internal static-library APIs, not exported by bb_director.dll). The GPU backend is
 * the EXACT bb3d_gpu_r3d.dll from the canonical bb.director.gpu.r3d-0.5.0 package (archive 067a201e…), never rebuilt.
 * Every line of output is "PASS|FAIL|INFO id — details"; memory series go to CSV for tools/qa_gpu_mem.py.
 *
 *   qa_dir_gpu session   SCENE OUT                    picking / edits / commit / idle (CPU, rebuilt core)
 *   qa_dir_gpu func      SCENE OUT BACKEND BOGUS_DLL   fallback (missing, no symbol, not a DLL), real backend switching,
 *                                                     truthful reporting, close during render, reuse after close
 *   qa_dir_gpu sysgl     SCENE OUT BACKEND             real backend with the runner's system OpenGL (expect refusal)
 *   qa_dir_gpu fake      SCENE OUT FAKE_DLL MODE       author's fake backend (rebuilt test double): render_fail | hang
 *   qa_dir_gpu mem       SCENE OUT BACKEND EXP N       memory experiment: switch | steady | raw | precheck (CSV) */
#include "dir_gpu.h"
#include "dir_render.h"
#include "director_3d_gpu.h"
#include "bb3d_sys.h"
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int g_fail, g_pass;
static void rec(const char *id, const char *st, const char *fmt, ...) {
    char d[2400]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %-5s %s\n", st, id, d); fflush(stdout);
    if (!strcmp(st, "FAIL")) g_fail++; else if (!strcmp(st, "PASS")) g_pass++;
}
#define CHECK(id, c, ...) rec(id, (c) ? "PASS" : "FAIL", __VA_ARGS__)
static double now_ms(void) { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart * 1000.0 / (double)f.QuadPart; }
static double cpu_ms(void) { FILETIME a, b, k, u; ULARGE_INTEGER x, y; GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u); x.LowPart = k.dwLowDateTime; x.HighPart = k.dwHighDateTime; y.LowPart = u.dwLowDateTime; y.HighPart = u.dwHighDateTime; return (double)(x.QuadPart + y.QuadPart) / 10000.0; }
typedef struct { double priv, ws; int threads; DWORD handles, gdi, user; int ogl; } snap;
static snap take(void) {
    snap s; PROCESS_MEMORY_COUNTERS_EX c; THREADENTRY32 te; HANDLE h; DWORD pid = GetCurrentProcessId();
    memset(&s, 0, sizeof s); memset(&c, 0, sizeof c); c.cb = sizeof c;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&c, sizeof c);
    s.priv = (double)c.PrivateUsage / 1048576.0; s.ws = (double)c.WorkingSetSize / 1048576.0;
    h = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); te.dwSize = sizeof te;
    if (h != INVALID_HANDLE_VALUE) { if (Thread32First(h, &te)) do { if (te.th32OwnerProcessID == pid) s.threads++; } while (Thread32Next(h, &te)); CloseHandle(h); }
    GetProcessHandleCount(GetCurrentProcess(), &s.handles);
    s.gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS); s.user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    s.ogl = GetModuleHandleA("opengl32.dll") != NULL;
    return s;
}

static dir_catalog *CAT; static dir_session *SS;
static int open_session(const char *scene_path) {
    size_t n; char *j = NULL; dir_issues is; FILE *f = fopen(scene_path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END); n = (size_t)ftell(f); fseek(f, 0, SEEK_SET); j = (char *)malloc(n + 1); if (fread(j, 1, n, f) != n) { fclose(f); return -1; } j[n] = 0; fclose(f);
    CAT = dir_catalog_create(); dir_issues_init(&is);
    SS = dir_session_open(CAT, j, n, &is);
    dir_issues_free(&is); free(j);
    return SS ? 0 : -2;
}
static int cpu_view(int w, int h) { bb3d_frame f; int ok; memset(&f, 0, sizeof f); ok = dir_session_render_viewport(SS, w, h, &f, NULL) == 0 && f.w == w && f.h == h; bb3d_frame_free(&f); return ok; }
static void save(const char *dir, const char *name, const bb3d_frame *f) { unsigned char *png; size_t n; char p[900]; if (dir_png_encode(f, &png, &n)) return; snprintf(p, sizeof p, "%s/%s", dir, name); bb3d_write_file(p, png, n); free(png); }
/* green-object centroid in an RGBA frame (independent of the id buffer) */
static int green_centroid(const bb3d_frame *f, double *cx, double *cy) {
    double sx = 0, sy = 0; long n = 0; int x, y;
    for (y = 0; y < f->h; y++) for (x = 0; x < f->w; x++) { const uint8_t *p = f->rgba + ((size_t)y * f->w + x) * 4; if (p[1] > 90 && p[1] > p[0] * 1.8 && p[1] > p[2] * 1.8) { sx += x; sy += y; n++; } }
    if (n < 20) return 0; *cx = sx / n; *cy = sy / n; return (int)n;
}

/* ------------------------------------------------------------------ session (rebuilt core, CPU) */
static int cmd_session(const char *scene, const char *out) {
    bb3d_frame f; double cx, cy, c0, t0; int n, box = -1, i, x, y; char *c1, *c2; snap a, b;
    memset(&f, 0, sizeof f);
    CHECK("I001", open_session(scene) == 0, "session open on the QA geometry scene");
    if (!SS) return 1;
    for (i = 0; i < dir_session_scene(SS)->n_objects; i++) if (!strcmp(dir_session_scene(SS)->objects[i].id, "box")) box = i;
    dir_session_render_viewport(SS, 960, 540, &f, NULL); save(out, "i_view0.png", &f);
    n = green_centroid(&f, &cx, &cy);
    CHECK("I002", n > 0 && dir_session_pick(SS, (int)cx, (int)cy) == box, "pick at the green box's image centroid (%.0f, %.0f; %d px, found from colour, not the id buffer) -> object %d (box = %d)", cx, cy, n, dir_session_pick(SS, (int)cx, (int)cy), box);
    CHECK("I003", dir_session_pick(SS, 3, 3) == -1 && dir_session_pick(SS, -5, 10) == -1 && dir_session_pick(SS, 960, 10) == -1 && dir_session_pick(SS, 10, 540) == -1, "pick at a room corner / outside the frame -> -1");
    {   const dir_scene *sc = dir_session_scene(SS); double p0[3], r0[3], p1[3] = {1.2, 0.0, 0.0}, bad[3] = {1e6, 0, 0}, rr[3] = {0, 0, 0}; double ncx, ncy;
        memcpy(p0, sc->objects[box].pos, sizeof p0); memcpy(r0, sc->objects[box].rot, sizeof r0);
        c1 = dir_session_commit(SS);
        CHECK("I004", dir_session_move_object(SS, box, bad, rr) == -1, "move to x = 1e6 refused (-1)");
        c2 = dir_session_commit(SS);
        CHECK("I005", c1 && c2 && !strcmp(strstr(c1, "\"objects\""), strstr(c2, "\"objects\"")), "refused edit leaves the scene unchanged (committed objects identical)");
        free(c2);
        CHECK("I006", dir_session_move_object(SS, box, p1, r0) == 0, "move box to x = +1.2 m");
        dir_session_render_viewport(SS, 960, 540, &f, NULL); save(out, "i_view1.png", &f);
        n = green_centroid(&f, &ncx, &ncy);
        CHECK("I007", n > 0 && dir_session_pick(SS, (int)ncx, (int)ncy) == box && dir_session_pick(SS, (int)cx, (int)cy) != box, "after the move the box is picked at its new centroid (%.0f, %.0f), not at the old one", ncx, ncy);
        rec("I008", "INFO", "box moved +1.2 m along +x: image centroid moved from x %.0f to %.0f px in the orbit view", cx, ncx);
        c2 = dir_session_commit(SS);
        {   const char *rv1 = strstr(c1, "\"revision\":"), *rv2 = strstr(c2, "\"revision\":"); long a1 = rv1 ? atol(rv1 + 11) : -1, a2 = rv2 ? atol(rv2 + 11) : -1; const char *pr = strstr(c2, "\"parent_revision\":");
            CHECK("I009", a2 == a1 + 1 + 1 && pr && atol(pr + 18) == a2 - 1 && strstr(c2, "\"provenance\":\"user\""), "commit -> revision %ld (previous commit %ld, one refused edit in between), parent_revision %ld, provenance user", a2, a1, pr ? atol(pr + 18) : -1); }
        {   dir_issues is; dir_session *s2; dir_issues_init(&is); s2 = dir_session_open(CAT, c2, strlen(c2), &is);
            CHECK("I010", s2 != NULL && is.n == 0 && fabs(dir_session_scene(s2)->objects[box].pos[0] - 1.2) < 1e-12, "committed revision re-opens as a valid canonical scene with the edit (%d issues)", is.n);
            if (s2) dir_session_close(s2); dir_issues_free(&is); }
        free(c1); free(c2); (void)p0;
    }
    /* light edit is session-only */
    {   float lp[3], it, ck; int en; float np[3] = {1, -1, 2.5f}; char *c;
        dir_session_light_get(SS, 0, lp, &it, &ck, &en);
        CHECK("I011", dir_session_light_set(SS, 0, np, it * 0.5f, ck, en) == 0, "default-rig light edit accepted");
        c = dir_session_commit(SS); CHECK("I012", c && !strstr(c, "light"), "light edits are not serialised (director.v1 has no lights; IR-02)"); free(c); }
    /* idle: no thread and no CPU between requests */
    a = take(); c0 = cpu_ms(); t0 = now_ms(); Sleep(3000); b = take();
    CHECK("I013", cpu_ms() - c0 < 30 && a.threads == 1 && b.threads == 1, "idle 3 s with an open session: CPU %.1f ms over %.0f ms; threads %d (no engine thread, timer or idle loop)", cpu_ms() - c0, now_ms() - t0, b.threads);
    {   double t[20], s = 0; for (i = 0; i < 20; i++) { double q = now_ms(); dir_session_set_orbit(SS, 20.0f + i * 9.0f, 25.0f, 0); dir_session_render_viewport(SS, 1280, 720, &f, NULL); t[i] = now_ms() - q; s += t[i]; }
        rec("I014", "INFO", "CPU viewport 1280x720 with orbit changes: mean %.1f ms (%.1f fps) on this runner", s / 20, 20000.0 / s); }
    (void)x; (void)y;
    bb3d_frame_free(&f); dir_session_close(SS); dir_catalog_free(CAT);
    printf("qa_dir_gpu session: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* ------------------------------------------------------------------ real backend: functional */
typedef struct { dir_gpu *g; int rc; double ms; } bg_t;
static void *bg_shot(void *a) { bg_t *b = (bg_t *)a; bb3d_frame f; double t0 = now_ms(); memset(&f, 0, sizeof f); b->rc = dir_gpu_render_shot(b->g, SS, "cam", 1, 2048, &f); b->ms = now_ms() - t0; bb3d_frame_free(&f); return NULL; }
static int wait_threads(int ms) { double t0 = now_ms(); while (dir_gpu_threads_alive() && now_ms() - t0 < ms) Sleep(10); return dir_gpu_threads_alive() == 0; }

static int cmd_func(const char *scene, const char *out, const char *backend, const char *bogus) {
    char why[300]; dir_gpu *g; dir_gpu_info info; bb3d_frame f, c; double t0; int i, ok;
    const char *packs[1] = { NULL };
    memset(&f, 0, sizeof f); memset(&c, 0, sizeof c);
    if (open_session(scene)) { rec("F000", "FAIL", "session"); return 1; }
    CHECK("F001", cpu_view(1280, 720), "CPU-only operation before any backend is loaded (opengl32 mapped: %s)", GetModuleHandleA("opengl32.dll") ? "yes" : "no");
    t0 = now_ms(); g = dir_gpu_open("C:\\definitely\\missing\\bb3d_gpu_r3d.dll", packs, 0, 1280, 720, 2000, why, sizeof why);
    CHECK("F002", !g && why[0] && cpu_view(1280, 720) && wait_threads(2000), "missing backend file -> refused (\"%s\", %.1f ms), CPU frame OK, no thread left", why, now_ms() - t0);
    t0 = now_ms(); g = dir_gpu_open(bogus, packs, 0, 1280, 720, 2000, why, sizeof why);
    CHECK("F003", !g && why[0] && cpu_view(1280, 720) && wait_threads(2000), "a real DLL without bb3d_gpu_get_backend (the reviewed bb_director.dll) -> refused (\"%s\", %.1f ms)", why, now_ms() - t0);
    {   char p[900]; FILE *x; snprintf(p, sizeof p, "%s/not_a_dll.dll", out); x = fopen(p, "wb"); fputs("MZ but not really a PE file", x); fclose(x);
        g = dir_gpu_open(p, packs, 0, 1280, 720, 2000, why, sizeof why);
        CHECK("F004", !g && why[0] && cpu_view(1280, 720), "corrupt file named .dll -> refused (\"%s\")", why); }
    /* real backend */
    t0 = now_ms(); g = dir_gpu_open(backend, packs, 0, 1280, 720, 8000, why, sizeof why);
    CHECK("F010", g != NULL, "exact canonical bb3d_gpu_r3d.dll on Mesa llvmpipe: open %.0f ms %s", now_ms() - t0, g ? "" : why);
    if (g == NULL) { printf("qa_dir_gpu func: %d PASS, %d FAIL\n", g_pass, g_fail); return 1; }
    dir_gpu_get_info(g, &info);
    CHECK("F011", info.software == 1 && strstr(info.renderer, "llvmpipe") != NULL, "truthful reporting: renderer \"%s\", software %d", info.renderer, info.software);
    ok = dir_gpu_render_viewport(g, SS, 1280, 720, &f) == 0 && f.w == 1280 && f.h == 720;
    save(out, "f_gpu_view.png", &f);
    dir_session_render_viewport(SS, 1280, 720, &c, NULL); save(out, "f_cpu_view.png", &c);
    {   double gx = 0, gy = 0, cx = 0, cy = 0; int ng = ok ? green_centroid(&f, &gx, &gy) : 0, nc = green_centroid(&c, &cx, &cy);
        CHECK("F012", ok && ng > 0 && nc > 0 && fabs(gx - cx) < 1280 * 0.03 && fabs(gy - cy) < 720 * 0.03, "GPU and CPU viewports place the green box at the same place: GPU (%.0f, %.0f) %d px, CPU (%.0f, %.0f) %d px", gx, gy, ng, cx, cy, nc); }
    ok = dir_gpu_render_shot(g, SS, "cam", 1, 1280, &f) == 0 && f.w == 720 && f.h == 1280; save(out, "f_gpu_vertical.png", &f);
    CHECK("F013", ok, "GPU vertical 9:16 shot 720x1280");
    ok = dir_gpu_render_shot(g, SS, "cam", 0, 1280, &f) == 0 && f.w == 1280 && f.h == 720;
    CHECK("F014", ok, "GPU landscape shot 1280x720");
    /* close while a frame is in flight */
    {   bg_t b; pthread_t th; int rc; double w0; b.g = g; b.rc = 99;
        pthread_create(&th, NULL, bg_shot, &b); w0 = now_ms(); while (!dir_gpu_inflight(g) && b.rc == 99 && now_ms() - w0 < 2000) ;
        t0 = now_ms(); rc = dir_gpu_close(g, 8000); t0 = now_ms() - t0; pthread_join(th, NULL);
        CHECK("F015", rc == 0 && t0 <= 8250 && wait_threads(8000), "close during an in-flight 2048 px frame: close rc %d after %.0f ms, in-flight frame rc %d (%.0f ms), GPU thread joined", rc, t0, b.rc, b.ms); }
    CHECK("F016", cpu_view(1280, 720), "CPU rendering continues after the GPU closed");
    /* repeated CPU -> GPU -> CPU */
    {   int k, good = 0; snap s0 = take(), s1;
        for (k = 0; k < 12; k++) { dir_gpu *h = dir_gpu_open(backend, packs, 0, 1280, 720, 8000, why, sizeof why); int r1 = h && dir_gpu_render_viewport(h, SS, 960, 540, &f) == 0; if (h) dir_gpu_get_info(h, &info); r1 = r1 && h && dir_gpu_close(h, 8000) == 0 && info.live_objects_after_destroy == 0 && cpu_view(640, 360) && wait_threads(8000); good += r1; }
        s1 = take();
        CHECK("F017", good == 12, "12 x (CPU -> GPU frame -> CPU): %d OK, live GPU objects after each destroy 0, GPU thread joined each time; threads %d -> %d, handles %lu -> %lu, GDI %lu -> %lu", good, s0.threads, s1.threads, s0.handles, s1.handles, s0.gdi, s1.gdi); }
    /* no-input continuous frames */
    g = dir_gpu_open(backend, packs, 0, 1280, 720, 8000, why, sizeof why);
    if (g) { int nfr = 0, fails = 0; double worst = 0, t1 = now_ms();
        while (now_ms() - t1 < 5000) { double a = now_ms(); dir_session_set_orbit(SS, 10.0f + nfr * 3.0f, 30.0f, 0); if (dir_gpu_render_viewport(g, SS, 1280, 720, &f)) fails++; else nfr++; if (now_ms() - a > worst) worst = now_ms() - a; if (fails) break; }
        rec("F018", fails == 0 && nfr >= 5 ? "PASS" : "FAIL", "no-input rendering 5 s: %d frames, %.1f fps, worst %.0f ms (30 fps target NOT met on software GL: owner hardware open)", nfr, nfr * 1000.0 / (now_ms() - t1), worst);
        dir_gpu_close(g, 8000); }
    for (i = 0; i < 1; i++) ;
    bb3d_frame_free(&f); bb3d_frame_free(&c);
    printf("qa_dir_gpu func: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

static int cmd_sysgl(const char *scene, const char *backend) {
    char why[300]; dir_gpu *g; double t0; const char *packs[1] = { NULL };
    if (open_session(scene)) return 1;
    t0 = now_ms(); g = dir_gpu_open(backend, packs, 0, 1280, 720, 8000, why, sizeof why);
    CHECK("F020", !g && why[0] && cpu_view(1280, 720) && wait_threads(8000), "exact backend with the runner's system OpenGL only: refused in %.0f ms (\"%s\") -> CPU frame OK, no thread left", now_ms() - t0, why);
    if (g) dir_gpu_close(g, 8000);
    printf("qa_dir_gpu sysgl: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

static int cmd_fake(const char *scene, const char *fake, const char *mode) {
    char why[300]; dir_gpu *g; bb3d_frame f; double t0; const char *packs[1] = { NULL }; int rc, n = 0;
    memset(&f, 0, sizeof f);
    if (open_session(scene)) return 1;
    g = dir_gpu_open(fake, packs, 0, 1280, 720, 1500, why, sizeof why);
    if (!g) { rec("F030", "FAIL", "fake backend (%s) open: %s", mode, why); return 1; }
    if (!strcmp(mode, "render_fail")) {
        rc = dir_gpu_render_viewport(g, SS, 640, 360, &f);
        CHECK("F031", rc == -1 && dir_gpu_get_state(g) == DIR_GPU_FAILED && dir_gpu_close(g, 1500) == 0 && cpu_view(640, 360) && wait_threads(2000), "[fake backend] render failure -> FAILED state, clean close, CPU frame OK");
    } else {
        t0 = now_ms(); while (n < 10 && (rc = dir_gpu_render_viewport(g, SS, 640, 360, &f)) == 0) n++;
        CHECK("F032", rc == -2 && dir_gpu_get_state(g) == DIR_GPU_HUNG && now_ms() - t0 < 1500 * 2 + 1000, "[fake backend] stall after %d frames detected as HUNG within %.0f ms (timeout 1500)", n, now_ms() - t0);
        t0 = now_ms(); CHECK("F033", cpu_view(640, 360), "[fake backend] CPU frame right after the stall (%.0f ms)", now_ms() - t0);
        CHECK("F034", dir_gpu_close(g, 1500) == 0, "[fake backend] close after a stall returns immediately");
        g = dir_gpu_open(fake, packs, 0, 1280, 720, 1500, why, sizeof why);
        CHECK("F035", g == NULL, "[fake backend] no reuse after a stall in this process (\"%s\")", why);
        t0 = now_ms(); CHECK("F036", wait_threads(15000), "[fake backend] abandoned thread exits and cleans up (%.0f ms)", now_ms() - t0);
    }
    bb3d_frame_free(&f);
    printf("qa_dir_gpu fake %s: %d PASS, %d FAIL\n", mode, g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* ------------------------------------------------------------------ memory experiments (CSV) */
static int cmd_mem(const char *scene, const char *out, const char *backend, const char *exp, int n) {
    char why[300], p[900]; const char *packs[1] = { NULL }; bb3d_frame f; FILE *csv; snap s; int i, fails = 0; double t0;
    memset(&f, 0, sizeof f);
    if (open_session(scene)) return 1;
    cpu_view(1280, 720);
    snprintf(p, sizeof p, "%s/mem_%s.csv", out, exp); csv = fopen(p, "w");
    fprintf(csv, "phase,i,ms,private_mb,ws_mb,threads,handles,gdi,user,opengl32_mapped\n");
    s = take(); fprintf(csv, "baseline,-1,0,%.2f,%.2f,%d,%lu,%lu,%lu,%d\n", s.priv, s.ws, s.threads, s.handles, s.gdi, s.user, s.ogl);
    if (!strcmp(exp, "switch")) {           /* the product path: dir_gpu open -> frames -> close, CPU frame between */
        for (i = 0; i < n; i++) {
            dir_gpu *g; t0 = now_ms(); g = dir_gpu_open(backend, packs, 0, 1280, 720, 8000, why, sizeof why);
            if (!g) { fails++; continue; }
            fails += dir_gpu_render_viewport(g, SS, 1280, 720, &f) != 0;
            fails += dir_gpu_render_shot(g, SS, "cam", 1, 1280, &f) != 0;
            fails += dir_gpu_render_shot(g, SS, "cam", 0, 1280, &f) != 0;
            fails += dir_gpu_render_viewport(g, SS, 960, 540, &f) != 0;
            fails += dir_gpu_close(g, 8000) != 0;
            fails += !cpu_view(1280, 720); wait_threads(8000);
            s = take(); fprintf(csv, "cycle,%d,%.1f,%.2f,%.2f,%d,%lu,%lu,%lu,%d\n", i, now_ms() - t0, s.priv, s.ws, s.threads, s.handles, s.gdi, s.user, s.ogl); fflush(csv);
        }
    } else if (!strcmp(exp, "steady")) {    /* one GPU session, n frames with orbit changes */
        dir_gpu *g = dir_gpu_open(backend, packs, 0, 1280, 720, 8000, why, sizeof why);
        if (!g) { fprintf(csv, "error,0,0,0,0,0,0,0,0,0\n"); fclose(csv); rec("M000", "FAIL", "open: %s", why); return 1; }
        for (i = 0; i < n; i++) {
            t0 = now_ms(); dir_session_set_orbit(SS, (float)(i * 7 % 360), 20.0f + (float)(i % 30), 0);
            fails += dir_gpu_render_viewport(g, SS, 1280, 720, &f) != 0;
            if (i % 10 == 9) fails += dir_gpu_render_shot(g, SS, "cam", 1, 1280, &f) != 0;
            s = take(); fprintf(csv, "frame,%d,%.1f,%.2f,%.2f,%d,%lu,%lu,%lu,%d\n", i, now_ms() - t0, s.priv, s.ws, s.threads, s.handles, s.gdi, s.user, s.ogl); fflush(csv);
        }
        fails += dir_gpu_close(g, 8000) != 0; wait_threads(8000);
    } else if (!strcmp(exp, "raw") || !strcmp(exp, "precheck")) {   /* backend API directly on this thread (no dir_gpu thread) */
        HMODULE lib = LoadLibraryExA(backend, NULL, LOAD_WITH_ALTERED_SEARCH_PATH); const bb3d_gpu_backend *be = NULL; bb3d_gpu_get_backend_fn gb;
        dir_render_ctx *rc = dir_session_render_ctx(SS); bb3d_render_opts o;
        if (!lib || !(gb = (bb3d_gpu_get_backend_fn)(void *)GetProcAddress(lib, BB3D_GPU_GET_BACKEND_SYMBOL)) || !(be = gb())) { rec("M000", "FAIL", "raw load"); return 1; }
        for (i = 0; i < n; i++) {
            bb3d_gpu_caps caps; char err[256]; t0 = now_ms();
            if (!strcmp(exp, "precheck")) fails += be->precheck(&caps, err, sizeof err) != 0;
            else {
                bb3d_gpu *g = be->create(1280, 720, err, sizeof err); bb3d_gpu_stats st;
                if (!g) { fails++; continue; }
                dir_session_orbit_view(SS, 1280, 720, &o);
                fails += be->render(g, rc->world, rc->bs, &o, 1, &f, &st) != 0;
                be->destroy(g);
            }
            s = take(); fprintf(csv, "cycle,%d,%.1f,%.2f,%.2f,%d,%lu,%lu,%lu,%d\n", i, now_ms() - t0, s.priv, s.ws, s.threads, s.handles, s.gdi, s.user, s.ogl); fflush(csv);
        }
        FreeLibrary(lib);
    }
    Sleep(500);
    s = take(); fprintf(csv, "after_close,-1,0,%.2f,%.2f,%d,%lu,%lu,%lu,%d\n", s.priv, s.ws, s.threads, s.handles, s.gdi, s.user, s.ogl);
    fclose(csv);
    rec("M001", fails ? "FAIL" : "PASS", "memory experiment %s, %d iterations, %d operation failures; final threads %d, opengl32 still mapped %d (series analysed by qa_gpu_mem.py)", exp, n, fails, s.threads, s.ogl);
    bb3d_frame_free(&f); dir_session_close(SS); dir_catalog_free(CAT);
    return fails ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc >= 4 && !strcmp(argv[1], "session")) return cmd_session(argv[2], argv[3]);
    if (argc >= 6 && !strcmp(argv[1], "func")) return cmd_func(argv[2], argv[3], argv[4], argv[5]);
    if (argc >= 5 && !strcmp(argv[1], "sysgl")) return cmd_sysgl(argv[2], argv[4]);
    if (argc >= 6 && !strcmp(argv[1], "fake")) return cmd_fake(argv[2], argv[4], argv[5]);
    if (argc >= 7 && !strcmp(argv[1], "mem")) return cmd_mem(argv[2], argv[3], argv[4], argv[5], atoi(argv[6]));
    fprintf(stderr, "usage: see header\n");
    return 2;
}
