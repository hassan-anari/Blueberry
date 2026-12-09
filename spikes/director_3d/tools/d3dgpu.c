/* d3dgpu — host-side driver of the OPTIONAL GPU renderer backend (Phase 01R-B renderer refinement).
 * Links only the CPU core; the GPU backend library is loaded at runtime (LoadLibrary/dlopen) exactly like the Director
 * module would, so a missing/failed backend always leaves the CPU renderer working.
 *
 *   d3dgpu views     <backend-lib> <plan.json> <out_dir> [--materials=DIR] [--overlays]   persp/iso/shot PNGs, GPU + CPU
 *   d3dgpu bench     <backend-lib> <plan.json> [--materials=DIR] [--frames=N] [--w=1280 --h=720]
 *   d3dgpu lifecycle <backend-lib> <plan1> <plan2> [--cycles=N] [--materials=DIR]         open/close + scene switching
 *   d3dgpu fallback  <backend-lib|missing> <plan.json>                                     precheck/load failure -> CPU
 * Exit codes: 0 pass, 1 fail, 5 = backend unusable and CPU fallback rendered (expected without a capable driver). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../include/director_3d_gpu.h"
#include "../src/core/bb3d_story.h"
#include "../src/core/bb3d_sys.h"
#include "../src/core/bb3d_material.h"
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
static void *lib_open(const char *p) { return (void *)LoadLibraryA(p); }
static void *lib_sym(void *h, const char *n) { return (void *)GetProcAddress((HMODULE)h, n); }
static void lib_close(void *h) { FreeLibrary((HMODULE)h); }
static double mem_mb(double *priv) { PROCESS_MEMORY_COUNTERS_EX pm; GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pm, sizeof pm); if (priv) *priv = pm.PrivateUsage / 1048576.0; return pm.WorkingSetSize / 1048576.0; }
#else
#include <dlfcn.h>
static void *lib_open(const char *p) { return dlopen(p, RTLD_NOW | RTLD_LOCAL); }
static void *lib_sym(void *h, const char *n) { return dlsym(h, n); }
static void lib_close(void *h) { dlclose(h); }
static double mem_mb(double *priv) { long rss = 0; FILE *f = fopen("/proc/self/statm", "r"); if (f) { long a; if (fscanf(f, "%ld %ld", &a, &rss) != 2) rss = 0; fclose(f); } if (priv) *priv = -1; return rss * 4096.0 / 1048576.0; }
#endif

static const char *g_mat_dir = NULL; static int g_overlays = 0, g_frames = 60, g_W = 1280, g_H = 720, g_cycles = 10;
static bb3d_matlib *g_lib = NULL; static int g_bench_fail = 0;

static bb3d_scene *load(const char *p) { bb3d_scene *s = (bb3d_scene *)malloc(sizeof *s); bb3d_errors e; bb3d_scene_init(s); memset(&e, 0, sizeof e);
    if (bb3d_scene_load(s, p, &e)) { fprintf(stderr, "invalid scene %s\n", p); free(s); return NULL; } return s; }
static bb3d_world *world_for(const bb3d_scene *s, const char *path) { bb3d_world *w = bb3d_world_create(); char d[700]; bb3d_dirname(d, sizeof d, path); bb3d_world_set_base_dir(w, d); if (g_lib) bb3d_world_set_materials(w, g_lib); (void)s; return w; }
static const bb3d_gpu_backend *open_backend(const char *path, void **h) {
    bb3d_gpu_get_backend_fn fn; const bb3d_gpu_backend *b;
    *h = lib_open(path); if (!*h) { printf("backend_load FAIL %s (CPU renderer stays active)\n", path); return NULL; }
    fn = (bb3d_gpu_get_backend_fn)lib_sym(*h, BB3D_GPU_GET_BACKEND_SYMBOL);
    b = fn ? fn() : NULL;
    if (!b || b->api_version != BB3D_GPU_API_VERSION) { printf("backend_api FAIL (CPU renderer stays active)\n"); lib_close(*h); *h = NULL; return NULL; }
    return b;
}
static void overview_opts(const bb3d_scene *s, const char *mode, int W, int H, bb3d_render_opts *o) {
    float ext = s->room.width > s->room.depth ? s->room.width : s->room.depth;
    memset(o, 0, sizeof *o);
    if (!strcmp(mode, "iso")) bb3d_view_iso(&o->view, v3make(0, 0, 0.8f), ext * 1.05f, (float)W / H);
    else bb3d_view_orbit(&o->view, v3make(0, s->room.indoor ? 0.3f : 1.0f, 0.9f), 28, 30, s->room.indoor ? ext * 1.25f : ext * 0.75f, 50, (float)W / H);
    o->flags = BB3D_DRAW_FIXTURES | BB3D_DRAW_CAMERAS | BB3D_DRAW_SHADOWS | BB3D_DRAW_QUALITY | (g_overlays ? BB3D_DRAW_OVERVIEW : 0);
    o->shot = 0; o->exclude_camera = -1;
}

static int cmd_views(const char *blib, const char *plan, const char *out) {
    void *h; const bb3d_gpu_backend *b = open_backend(blib, &h); bb3d_gpu_caps caps; char err[256], path[900]; bb3d_gpu *g; bb3d_scene *s; bb3d_world *w;
    bb3d_frame f; bb3d_gpu_stats st; double t0; int i; static const char *modes[2] = { "persp", "iso" };
    if (!b) return 1;
    memset(&f, 0, sizeof f);
    t0 = bb3d_now_ms();
    if (b->precheck(&caps, err, sizeof err)) { printf("precheck FAIL %s -> CPU fallback\n", err); lib_close(h); return 5; }
    printf("precheck PASS vendor=%s renderer=%s version=%s software=%d (%.1f ms)\n", caps.vendor, caps.renderer, caps.version, caps.software, bb3d_now_ms() - t0);
    t0 = bb3d_now_ms(); g = b->create(g_W, g_H, err, sizeof err);
    if (!g) { printf("create FAIL %s -> CPU fallback\n", err); lib_close(h); return 5; }
    printf("create_ms=%.1f\n", bb3d_now_ms() - t0);
    if (!(s = load(plan))) return 1;
    w = world_for(s, plan); bb3d_mkdirs(out);
    for (i = 0; i < 2; i++) {
        bb3d_render_opts o; overview_opts(s, modes[i], g_W, g_H, &o);
        bb3d_world_sync(w, s, 0, 0, NULL);
        if (bb3d_frame_alloc(&f, g_W, g_H)) return 1;
        if (b->render(g, w, s, &o, 1, &f, &st)) { printf("render FAIL\n"); return 1; }
        snprintf(path, sizeof path, "%s/gpu_%s.png", out, modes[i]); bb3d_png_write(path, &f);
        printf("view=%s %dx%d total_ms=%.1f render_ms=%.1f readback_ms=%.2f overlay_ms=%.2f draws=%d tris=%d meshes=%d materials=%d textures=%d vram_est_mb=%.1f target_recreated=%d\n",
               modes[i], g_W, g_H, st.total_ms, st.render_ms, st.readback_ms, st.overlay_ms, st.draws, st.tris, st.meshes_live, st.materials_live, st.textures_live, st.vram_est_bytes / 1048576.0, st.target_recreated);
        bb3d_render(w, s, &o, &f); snprintf(path, sizeof path, "%s/cpu_%s.png", out, modes[i]); bb3d_png_write(path, &f);
        bb3d_frame_free(&f);
    }
    if (s->n_shots > 0) {
        if (b->render_shot(g, w, s, 0, 0, 960, BB3D_DRAW_QUALITY, &f, &st)) { printf("render_shot FAIL\n"); return 1; }
        snprintf(path, sizeof path, "%s/gpu_shot.png", out); bb3d_png_write(path, &f);
        printf("view=shot %dx%d total_ms=%.1f readback_ms=%.2f draws=%d\n", f.w, f.h, st.total_ms, st.readback_ms, st.draws);
        bb3d_frame_free(&f);
        bb3d_render_shot(w, s, 0, 0, 960, BB3D_DRAW_QUALITY, &f); snprintf(path, sizeof path, "%s/cpu_shot.png", out); bb3d_png_write(path, &f); bb3d_frame_free(&f);
    }
    printf("live_objects_before_destroy=%d\n", b->live_objects(g));
    b->destroy(g); bb3d_world_destroy(w); free(s); lib_close(h);
    printf("RESULT gpu_views PASS\n");
    return 0;
}
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static int cmd_bench(const char *blib, const char *plan) {
    void *h; const bb3d_gpu_backend *b = open_backend(blib, &h); bb3d_gpu_caps caps; char err[256]; bb3d_gpu *g; bb3d_scene *s; bb3d_world *w; bb3d_frame f;
    bb3d_gpu_stats st; double *tg, *tr, *tc, *tp, t0, mb0, mb1, pv; int i, recreated = 0, warm_rec[2] = { 0, 0 }, warm_res = 0; float ext;
    if (!b) return 1;
    if (b->precheck(&caps, err, sizeof err)) { printf("precheck FAIL %s\n", err); return 5; }
    mb0 = mem_mb(&pv);
    t0 = bb3d_now_ms(); g = b->create(g_W, g_H, err, sizeof err); if (!g) { printf("create FAIL %s\n", err); return 5; }
    printf("renderer=%s software=%d init_ms=%.1f\n", caps.renderer, caps.software, bb3d_now_ms() - t0);
    s = load(plan); if (!s) return 1; w = world_for(s, plan); memset(&f, 0, sizeof f); bb3d_frame_alloc(&f, g_W, g_H);
    ext = s->room.width > s->room.depth ? s->room.width : s->room.depth;
    tg = (double *)malloc(sizeof(double) * g_frames); tr = (double *)malloc(sizeof(double) * g_frames); tc = (double *)malloc(sizeof(double) * g_frames); tp = (double *)malloc(sizeof(double) * g_frames);
    for (i = 0; i < g_frames; i++) {
        bb3d_render_opts o; memset(&o, 0, sizeof o);
        bb3d_view_orbit(&o.view, v3make(0, 0.3f, 0.9f), 28 + i * 3.0f, 30, ext * 1.25f, 50, (float)g_W / g_H);
        o.flags = BB3D_DRAW_FIXTURES | BB3D_DRAW_CAMERAS | BB3D_DRAW_SHADOWS | BB3D_DRAW_GRID | BB3D_DRAW_AXES; o.shot = 0; o.exclude_camera = -1;
        bb3d_world_sync(w, s, 0, 0, NULL);
        b->render(g, w, s, &o, 1, &f, &st); tg[i] = st.total_ms; tr[i] = st.readback_ms; recreated += st.target_recreated;
        t0 = bb3d_now_ms(); bb3d_render(w, s, &o, &f); tc[i] = bb3d_now_ms() - t0;
        t0 = bb3d_now_ms(); b->render_shot(g, w, s, 0, 0, 960, 0, &f, &st); tp[i] = st.total_ms;
        if (i == 0) { warm_rec[0] = st.target_recreations[0]; warm_rec[1] = st.target_recreations[1]; warm_res = st.internal_resizes; }   /* after warm-up */
        bb3d_frame_free(&f); bb3d_frame_alloc(&f, g_W, g_H);
    }
    mb1 = mem_mb(NULL);
    qsort(tg, g_frames, sizeof(double), cmpd); qsort(tr, g_frames, sizeof(double), cmpd); qsort(tc, g_frames, sizeof(double), cmpd); qsort(tp, g_frames, sizeof(double), cmpd);
    printf("bench frames=%d %dx%d gpu_viewport_median_ms=%.1f p95=%.1f readback_median_ms=%.2f | gpu_shot540x960_median_ms=%.1f p95=%.1f | cpu_viewport_median_ms=%.1f p95=%.1f | target_recreated=%d (1 = persistent)\n",
           g_frames, g_W, g_H, tg[g_frames / 2], tg[(int)(g_frames * 0.95)], tr[g_frames / 2], tp[g_frames / 2], tp[(int)(g_frames * 0.95)], tc[g_frames / 2], tc[(int)(g_frames * 0.95)], recreated);
    {   int sv = st.target_recreations[0] - warm_rec[0], sp = st.target_recreations[1] - warm_rec[1], sr = st.internal_resizes - warm_res;
        printf("targets viewport_recreations_total=%d preview_recreations_total=%d internal_resizes_total=%d internal=%dx%d | after warm-up (%d alternating viewport/preview pairs): viewport=%d preview=%d internal=%d\n",
               st.target_recreations[0], st.target_recreations[1], st.internal_resizes, st.internal_w, st.internal_h, g_frames - 1, sv, sp, sr);
        printf("RESULT gpu_persistent_targets %s\n", sv == 0 && sp == 0 && sr == 0 ? "PASS" : "FAIL");
        if (sv || sp || sr) g_bench_fail = 1;
    }
    printf("mem working_set_mb before_create=%.1f after_bench=%.1f private_mb_before=%.1f vram_est_mb=%.1f live_objects=%d\n", mb0, mb1, pv, st.vram_est_bytes / 1048576.0, b->live_objects(g));
    b->destroy(g); bb3d_frame_free(&f); bb3d_world_destroy(w); free(s); lib_close(h);
    printf("after_destroy working_set_mb=%.1f\nRESULT gpu_bench %s\n", mem_mb(NULL), g_bench_fail ? "FAIL" : "PASS");
    free(tg); free(tr); free(tc); free(tp); return g_bench_fail ? 1 : 0;
}
static int cmd_lifecycle(const char *blib, const char *p1, const char *p2) {
    int c, fail = 0; double m_first = 0, m_last = 0;
    for (c = 0; c < g_cycles; c++) {
        void *h; const bb3d_gpu_backend *b = open_backend(blib, &h); bb3d_gpu_caps caps; char err[256]; bb3d_gpu *g; int k, live_mid, live_trim;
        if (!b) return 1;
        if (b->precheck(&caps, err, sizeof err) || !(g = b->create(640, 360, err, sizeof err))) { printf("cycle %d create FAIL %s\n", c, err); lib_close(h); return 5; }
        for (k = 0; k < 2; k++) {   /* scene switching inside one session */
            const char *p = k ? p2 : p1; bb3d_scene *s = load(p); bb3d_world *w = world_for(s, p); bb3d_frame f; bb3d_render_opts o; bb3d_gpu_stats st;
            memset(&f, 0, sizeof f); bb3d_frame_alloc(&f, 640 + 32 * k, 360);   /* also a resize */
            bb3d_world_sync(w, s, 0, 0, NULL); overview_opts(s, "persp", f.w, f.h, &o);
            if (b->render(g, w, s, &o, 1, &f, &st)) fail++;
            bb3d_frame_free(&f); bb3d_world_destroy(w); free(s);
            b->trim(g);
        }
        live_mid = b->live_objects(g);
        b->trim(g); live_trim = b->live_objects(g);
        b->destroy(g); lib_close(h);
        if (c == 0) m_first = mem_mb(NULL);
        m_last = mem_mb(NULL);
        printf("cycle %d live_after_switch+trim=%d live_after_trim=%d ws_mb=%.1f\n", c, live_mid, live_trim, m_last);
    }
    printf("lifecycle cycles=%d failures=%d ws_after_first_close_mb=%.1f ws_after_last_close_mb=%.1f\n", g_cycles, fail, m_first, m_last);
    printf("RESULT gpu_lifecycle %s\n", fail ? "FAIL" : "PASS");
    return fail ? 1 : 0;
}
static int cmd_fallback(const char *blib, const char *plan) {
    void *h; const bb3d_gpu_backend *b = open_backend(blib, &h); bb3d_gpu_caps caps; char err[256] = ""; int gpu_ok = 0; bb3d_scene *s; bb3d_world *w; bb3d_frame f; bb3d_render_opts o;
    if (b) { if (b->precheck(&caps, err, sizeof err) == 0) gpu_ok = 1; else printf("precheck FAIL: %s\n", err); lib_close(h); }
    s = load(plan); if (!s) return 1; w = world_for(s, plan); memset(&f, 0, sizeof f); bb3d_frame_alloc(&f, 640, 360);
    bb3d_world_sync(w, s, 0, 0, NULL); overview_opts(s, "persp", 640, 360, &o); o.flags &= ~(unsigned)BB3D_DRAW_QUALITY;
    bb3d_render(w, s, &o, &f);
    printf("cpu_fallback_render pixel_hash=%016llx\n", (unsigned long long)bb3d_frame_hash(&f));
    bb3d_frame_free(&f); bb3d_world_destroy(w); free(s);
    printf("RESULT gpu_fallback PASS (gpu_usable=%d, CPU renderer rendered)\n", gpu_ok);
    return gpu_ok ? 0 : 5;
}

int main(int argc, char **argv) {
    int a, n = 1; char *pos[8];
    for (a = 1; a < argc; a++) {
        if (!strncmp(argv[a], "--materials=", 12)) g_mat_dir = argv[a] + 12;
        else if (!strcmp(argv[a], "--overlays")) g_overlays = 1;
        else if (!strncmp(argv[a], "--frames=", 9)) g_frames = atoi(argv[a] + 9);
        else if (!strncmp(argv[a], "--cycles=", 9)) g_cycles = atoi(argv[a] + 9);
        else if (!strncmp(argv[a], "--w=", 4)) g_W = atoi(argv[a] + 4);
        else if (!strncmp(argv[a], "--h=", 4)) g_H = atoi(argv[a] + 4);
        else if (n < 8) pos[n++] = argv[a];
    }
    if (g_frames < 2) g_frames = 2;
    if (g_mat_dir) { char e[256] = "", list[2048], *tok; snprintf(list, sizeof list, "%s", g_mat_dir); tok = strtok(list, ",");
        g_lib = tok ? bb3d_matlib_load(tok, e, sizeof e) : NULL;
        while (g_lib && (tok = strtok(NULL, ",")) != NULL) if (bb3d_matlib_add_pack(g_lib, tok, e, sizeof e)) printf("pack %s: %s\n", tok, e);
        if (!g_lib) printf("material pack unusable (%s): flat colours\n", e);
        else printf("material packs %d (first %s %s): %d materials, %d textures, %d models, %d missing, %d hash mismatches\n", g_lib->npacks, g_lib->id, g_lib->version, g_lib->n, g_lib->ntex, g_lib->nmodels, g_lib->missing_textures, g_lib->hash_mismatches); }
    if (n >= 5 && !strcmp(pos[1], "views")) return cmd_views(pos[2], pos[3], pos[4]);
    if (n >= 4 && !strcmp(pos[1], "bench")) return cmd_bench(pos[2], pos[3]);
    if (n >= 5 && !strcmp(pos[1], "lifecycle")) return cmd_lifecycle(pos[2], pos[3], pos[4]);
    if (n >= 4 && !strcmp(pos[1], "fallback")) return cmd_fallback(pos[2], pos[3]);
    fprintf(stderr, "usage: d3dgpu views|bench|lifecycle|fallback <backend-lib> <plan> ... [--materials=DIR] [--overlays] [--frames=N] [--cycles=N]\n");
    return 2;
}
