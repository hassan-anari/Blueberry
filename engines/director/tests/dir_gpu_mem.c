/* PH05-M02 F4 — GPU memory experiments for the frozen criterion (docs/.../M-DIRECTOR/GPU_MEMORY_ACCEPTANCE_M02.md).
 * One experiment per process; one CSV row per iteration, analysed by tools/director/gpu_mem_rule.py.
 *   usage: dir_gpu_mem <repo_root> <out_dir> <backend_dll|-> <experiment> <iterations>
 *   experiment = switch | switch_pinned | raw | raw_threads | precheck | cpu | steady
 *     switch         product path: dir_gpu_open (load DLL, GL thread, precheck, create) -> viewport, 9:16 shot,
 *                    16:9 shot, resized viewport -> dir_gpu_close -> one CPU frame                 (acceptance series)
 *     switch_pinned  as switch, but the harness keeps the backend DLL mapped (LoadLibrary once), so dir_gpu's
 *                    FreeLibrary does not unmap it                                                 (diagnostic)
 *     raw            backend create -> render -> destroy on the calling thread, DLL loaded once     (control)
 *     raw_threads    as raw, each iteration on a fresh thread                                      (diagnostic)
 *     precheck       backend precheck only: WGL context churn on the driver, no raylib/R3D           (negative control)
 *     cpu            the switch loop with no backend (refused at open, CPU frame)                   (negative control)
 *     steady         one GPU session, frames with orbit changes                                    (reference)
 * Windows only (the metrics are Win32 process counters).
 * PH05-M02 R1 validity record: besides the CSV the harness writes mem_<exp>.json with the iterations requested/recorded, the
 * iterations whose every operation succeeded, the operation failures, the first failure reason, the renderer reported by the
 * backend (vendor | renderer | GL x.y), the path of the opengl32.dll actually mapped during a GPU operation, and whether
 * opengl32 was ever mapped (cpu control). A GPU experiment whose backend precheck refuses the driver before the loop
 * (e.g. GDI Generic OpenGL 1.1 instead of Mesa) stops with exit 3 and "invalid_setup" instead of running a meaningless
 * series; the raw / raw_threads controls are never driven into backend create on a refused driver. Exit 0 only when every
 * operation of every iteration succeeded. */
#include "dir_testlib.h"
#include "dir_testdl.h"
#include "dir_gpu.h"
#include "dir_render.h"
#include "director_3d_gpu.h"
#include "../src/core/bb3d_sys.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

typedef struct { double priv, ws; int threads, modules; DWORD handles, gdi, user; int ogl, be; } snap;
static wchar_t BACKEND_W[1024];
static snap take(void) {
    snap s; PROCESS_MEMORY_COUNTERS_EX c; THREADENTRY32 te; MODULEENTRY32W me; HANDLE h; DWORD pid = GetCurrentProcessId();
    memset(&s, 0, sizeof s); memset(&c, 0, sizeof c); c.cb = sizeof c;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&c, sizeof c);
    s.priv = (double)c.PrivateUsage / 1048576.0; s.ws = (double)c.WorkingSetSize / 1048576.0;
    h = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); te.dwSize = sizeof te;
    if (h != INVALID_HANDLE_VALUE) { if (Thread32First(h, &te)) do { if (te.th32OwnerProcessID == pid) s.threads++; } while (Thread32Next(h, &te)); CloseHandle(h); }
    h = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid); me.dwSize = sizeof me;
    if (h != INVALID_HANDLE_VALUE) { if (Module32FirstW(h, &me)) do { s.modules++; } while (Module32NextW(h, &me)); CloseHandle(h); }
    GetProcessHandleCount(GetCurrentProcess(), &s.handles);
    s.gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS); s.user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    s.ogl = GetModuleHandleW(L"opengl32.dll") != NULL;
    s.be = BACKEND_W[0] && GetModuleHandleW(BACKEND_W) != NULL;
    return s;
}
static FILE *CSV;
static int OGL_EVER;   /* opengl32.dll seen mapped in any row */
static char GL_DLL[1100], GL_ICD[1100], RENDERER[400], FIRST_FAIL[400];
static int SOFTWARE = -1;
static void note_gl(void) {
    if (!GL_DLL[0]) t_gl_module(GL_DLL, sizeof GL_DLL);
    if (!GL_ICD[0]) {   /* PH05-M-GPU01: Mesa as the machine's OpenGL ICD (System32 mesadrv.dll), the OD-7 test control */
        HMODULE m = GetModuleHandleW(L"mesadrv.dll"); wchar_t w[1024]; DWORD n; char *u;
        if (m && (n = GetModuleFileNameW(m, w, 1023)) > 0) { w[n] = 0; if ((u = bb3d_wide_to_utf8(w)) != NULL) { snprintf(GL_ICD, sizeof GL_ICD, "%s", u); free(u); } }
    }
}
static void note_fail(int i, const char *what) { if (!FIRST_FAIL[0]) snprintf(FIRST_FAIL, sizeof FIRST_FAIL, "iteration %d: %.360s", i, what); }
static void jstr(FILE *f, const char *k, const char *v, int last) {
    fprintf(f, " \"%s\": \"", k);
    for (; *v; v++) { if (*v == '\\' || *v == '"') fputc('\\', f); if ((unsigned char)*v >= 0x20) fputc(*v, f); }
    fprintf(f, "\"%s\n", last ? "" : ",");
}
static void write_summary(const char *out, const char *exp, int requested, int recorded, int ok_iters, int fails, const char *setup, int code) {
    char p[1200]; FILE *f; snprintf(p, sizeof p, "%s/mem_%s.json", out, exp);
    if (!(f = bb3d_fopen(p, "w"))) return;
    fprintf(f, "{\n \"experiment\": \"%s\", \"iterations_requested\": %d, \"iterations_recorded\": %d, \"ok_iterations\": %d, \"operation_failures\": %d,\n", exp, requested, recorded, ok_iters, fails);
    fprintf(f, " \"software\": %d, \"opengl32_ever_mapped\": %d, \"exit_code\": %d,\n", SOFTWARE, OGL_EVER, code);
    jstr(f, "setup", setup, 0); jstr(f, "renderer", RENDERER, 0); jstr(f, "gl_dll", GL_DLL, 0); jstr(f, "first_failure", FIRST_FAIL, 1);
    fprintf(f, "}\n"); fclose(f);
}
static void row(const char *phase, int i, double ms) {
    snap s = take();
    OGL_EVER |= s.ogl;
    fprintf(CSV, "%s,%d,%.1f,%.2f,%.2f,%d,%lu,%lu,%lu,%d,%d,%d\n", phase, i, ms, s.priv, s.ws, s.threads, (unsigned long)s.handles, (unsigned long)s.gdi, (unsigned long)s.user, s.modules, s.ogl, s.be);
    fflush(CSV);
}

static dir_catalog *CAT; static dir_session *SS; static const char *PACKS[DIR_MAX_PACKAGES * 2]; static int NPACKS;
static const bb3d_gpu_backend *BE; static bb3d_frame F;
static int cpu_frame(void) { bb3d_frame f; int ok; memset(&f, 0, sizeof f); ok = dir_session_render_viewport(SS, 1280, 720, &f, NULL) == 0; bb3d_frame_free(&f); return ok; }
static int wait_threads(int ms) { double t0 = t_now_ms(); while (dir_gpu_threads_alive() && t_now_ms() - t0 < ms) t_sleep_ms(10); return dir_gpu_threads_alive() == 0; }
static int raw_once(void) {
    char err[256]; bb3d_gpu *g; bb3d_gpu_stats st; bb3d_render_opts o; dir_render_ctx *rc = dir_session_render_ctx(SS); int f = 0;
    err[0] = 0; g = BE->create(1280, 720, err, sizeof err);
    if (!g) { note_fail(-1, err[0] ? err : "backend create failed"); return 1; }
    note_gl();
    dir_session_orbit_view(SS, 1280, 720, &o);
    if (!F.rgba && bb3d_frame_alloc(&F, 1280, 720)) { BE->destroy(g); return 1; }
    f += BE->render(g, rc->world, rc->bs, &o, 1, &F, &st) != 0;
    BE->destroy(g);
    return f;
}
static void *raw_thread(void *a) { *(int *)a = raw_once(); return NULL; }

int main(int argc, char **argv) {
    const char *root, *out, *dll, *exp; int n, i, fails = 0, ok_iters = 0, recorded = 0; char p[1200], why[300], *scene; size_t len; dir_issues is; const dir_resolution *res; HMODULE pin = NULL, lib = NULL;
    t_utf8_args(&argc, &argv);
    if (argc < 6) { fprintf(stderr, "usage: dir_gpu_mem <repo_root> <out_dir> <backend_dll|-> <experiment> <iterations>\n"); return 2; }
    root = argv[1]; out = argv[2]; dll = strcmp(argv[3], "-") ? argv[3] : NULL; exp = argv[4]; n = atoi(argv[5]);
    bb3d_mkdirs(out);
    if (dll) { wchar_t *w = bb3d_utf8_to_wide(dll); const wchar_t *b; if (w) { b = wcsrchr(w, L'\\'); if (!b || (wcsrchr(w, L'/') > b)) b = wcsrchr(w, L'/'); wcsncpy(BACKEND_W, b ? b + 1 : w, 1023); free(w); } }
    CAT = dir_catalog_create();
    snprintf(p, sizeof p, "%s/engines/director/packs", root); dir_catalog_add_root(CAT, p);
    snprintf(p, sizeof p, "%s/contracts/v1/fixtures/native/director-scene-cafe.json", root);
    scene = t_read(p, &len); dir_issues_init(&is);
    if (!scene || !(SS = dir_session_open(CAT, scene, len, &is))) { fprintf(stderr, "session open failed\n"); return 2; }
    res = dir_session_resolution(SS); for (i = 0; i < res->n_pack_dirs; i++) PACKS[NPACKS++] = res->pack_dirs[i];
    memset(&F, 0, sizeof F);
    cpu_frame();
    snprintf(p, sizeof p, "%s/mem_%s.csv", out, exp); CSV = bb3d_fopen(p, "w");
    fprintf(CSV, "phase,i,ms,private_mb,ws_mb,threads,handles,gdi,user,modules,opengl32_mapped,backend_mapped\n");
    row("baseline", -1, 0);
    if (!strcmp(exp, "switch_pinned") && dll) pin = (HMODULE)dir_test_dl_open(dll);
    if ((!strcmp(exp, "raw") || !strcmp(exp, "raw_threads") || !strcmp(exp, "precheck")) && dll) {
        bb3d_gpu_get_backend_fn gb;
        lib = (HMODULE)dir_test_dl_open(dll);
        if (!lib || !(gb = (bb3d_gpu_get_backend_fn)(void *)GetProcAddress(lib, BB3D_GPU_GET_BACKEND_SYMBOL)) || !(BE = gb())) { fprintf(stderr, "backend load failed\n"); return 2; }
        {   /* R1: the controls only measure something on a driver the backend accepts; never create on a refused driver */
            bb3d_gpu_caps caps; char err[256]; err[0] = 0; memset(&caps, 0, sizeof caps);
            if (BE->precheck(&caps, err, sizeof err) != 0) {
                snprintf(RENDERER, sizeof RENDERER, "%s | %s | GL %d.%d", caps.vendor, caps.renderer, caps.gl_major, caps.gl_minor);
                note_fail(-1, err); row("after_close", -1, 0); fclose(CSV);
                printf("dir_gpu_mem %s: INVALID SETUP — backend precheck refused the driver before the series: %s (renderer %s)\n", exp, err, RENDERER);
                write_summary(out, exp, n, 0, 0, 0, "invalid_setup", 3);
                return 3;
            }
            snprintf(RENDERER, sizeof RENDERER, "%s | %s | GL %d.%d", caps.vendor, caps.renderer, caps.gl_major, caps.gl_minor); SOFTWARE = caps.software;
            note_gl();
        }
    }
    if (!strcmp(exp, "switch") || !strcmp(exp, "switch_pinned") || !strcmp(exp, "cpu")) {
        const char *use = !strcmp(exp, "cpu") ? NULL : dll;
        for (i = 0; i < n; i++) {
            double t0 = t_now_ms(); int f0 = fails; dir_gpu *g = dir_test_gpu_open_path(use, PACKS, NPACKS, 1280, 720, 8000, why, sizeof why);
            if (g) {
                dir_gpu_info info;
                fails += dir_gpu_render_viewport(g, SS, 1280, 720, &F) != 0;
                if (!RENDERER[0]) { dir_gpu_get_info(g, &info); snprintf(RENDERER, sizeof RENDERER, "%s", info.renderer); SOFTWARE = info.software; note_gl(); }
                fails += dir_gpu_render_shot(g, SS, "wide", 1, 1280, &F) != 0;
                fails += dir_gpu_render_shot(g, SS, "close_product", 0, 1280, &F) != 0;
                fails += dir_gpu_render_viewport(g, SS, 960, 540, &F) != 0;
                if (fails != f0) note_fail(i, "a GPU frame failed");
                fails += dir_gpu_close(g, 8000) != 0;
            } else if (use) { fails++; note_fail(i, why); }
            fails += !cpu_frame(); fails += !wait_threads(8000);
            if (fails != f0) note_fail(i, "close / CPU frame / thread join failed");
            ok_iters += fails == f0;
            row("cycle", i, t_now_ms() - t0); recorded++;
        }
    } else if (!strcmp(exp, "raw") || !strcmp(exp, "raw_threads") || !strcmp(exp, "precheck")) {
        for (i = 0; i < n; i++) {
            double t0 = t_now_ms(); int f0 = fails;
            if (!strcmp(exp, "precheck")) { bb3d_gpu_caps caps; char err[256]; err[0] = 0; if (BE->precheck(&caps, err, sizeof err) != 0) { fails++; note_fail(i, err); } }
            else if (!strcmp(exp, "raw")) fails += raw_once();
            else { pthread_t th; int r = 1; pthread_create(&th, NULL, raw_thread, &r); pthread_join(th, NULL); fails += r; }
            ok_iters += fails == f0;
            row("cycle", i, t_now_ms() - t0); recorded++;
        }
    } else if (!strcmp(exp, "steady")) {
        dir_gpu *g = dir_test_gpu_open_path(dll, PACKS, NPACKS, 1280, 720, 8000, why, sizeof why);
        if (!g) { fprintf(stderr, "open: %s\n", why); note_fail(-1, why); fclose(CSV); write_summary(out, exp, n, 0, 0, 1, "invalid_setup", 3); return 3; }
        { dir_gpu_info info; dir_gpu_get_info(g, &info); snprintf(RENDERER, sizeof RENDERER, "%s", info.renderer); SOFTWARE = info.software; note_gl(); }
        for (i = 0; i < n; i++) {
            double t0 = t_now_ms(); int f0 = fails; dir_session_set_orbit(SS, (float)(i * 7 % 360), 20.0f + (float)(i % 30), 0);
            fails += dir_gpu_render_viewport(g, SS, 1280, 720, &F) != 0;
            if (i % 10 == 9) fails += dir_gpu_render_shot(g, SS, "wide", 1, 1280, &F) != 0;
            ok_iters += fails == f0;
            row("frame", i, t_now_ms() - t0); recorded++;
        }
        fails += dir_gpu_close(g, 8000) != 0; wait_threads(8000);
    } else { fprintf(stderr, "unknown experiment %s\n", exp); return 2; }
    if (lib) FreeLibrary(lib);
    if (pin) FreeLibrary(pin);
    t_sleep_ms(2000);
    row("after_close", -1, 0);
    fclose(CSV);
    printf("dir_gpu_mem %s: %d iterations, %d fully successful, %d operation failures (series: %s/mem_%s.csv)\n", exp, n, ok_iters, fails, out, exp);
    printf("RENDERER %s\nGL_DLL %s\nGL_ICD %s\nOPENGL32_EVER_MAPPED %d\n%s%s\n", RENDERER[0] ? RENDERER : "(none)", GL_DLL[0] ? GL_DLL : "(none)", GL_ICD[0] ? GL_ICD : "(none)", OGL_EVER, FIRST_FAIL[0] ? "FIRST_FAILURE " : "", FIRST_FAIL);
    write_summary(out, exp, n, recorded, ok_iters, fails, "ran", fails ? 1 : 0);
    bb3d_frame_free(&F); dir_session_close(SS); dir_catalog_free(CAT); dir_issues_free(&is); free(scene);
    return fails ? 1 : 0;
}
#else
int main(void) { fprintf(stderr, "dir_gpu_mem: Windows only\n"); return 0; }
#endif
