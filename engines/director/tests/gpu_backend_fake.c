/* Deterministic test double for the GPU backend boundary v2 (never staged into a package). It renders with the CPU
 * rasteriser so every host path can be exercised without a GPU. Behaviour is selected by environment variables:
 *   BB3D_FAKE_MODE   ok (default) | precheck_fail | create_fail | render_fail | hang
 *   BB3D_FAKE_HANG_AT  1-based render call that blocks (mode hang), BB3D_FAKE_HANG_MS how long (default 6000)
 * Live-object accounting mirrors the real backend (context + 2 render targets + cached meshes). */
#include "director_3d_gpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#define FAKE_EXPORT __declspec(dllexport)
static void fsleep(int ms) { Sleep((DWORD)ms); }
#else
#include <time.h>
#define FAKE_EXPORT __attribute__((visibility("default")))
static void fsleep(int ms) { struct timespec ts; ts.tv_sec = ms / 1000; ts.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&ts, NULL); }
#endif

struct bb3d_gpu { int w, h, calls, live, recreations[2], slot_w[2], slot_h[2]; };
static const char *mode(void) { const char *m = getenv("BB3D_FAKE_MODE"); return m ? m : "ok"; }

static int precheck(bb3d_gpu_caps *c, char *err, size_t ec) {
    memset(c, 0, sizeof *c);
    snprintf(c->vendor, sizeof c->vendor, "Blueberry test"); snprintf(c->renderer, sizeof c->renderer, "fake backend (CPU raster)");
    snprintf(c->version, sizeof c->version, "3.3 fake"); c->gl_major = 3; c->gl_minor = 3; c->cube_map_array = 1; c->software = 1;
    if (!strcmp(mode(), "precheck_fail")) { snprintf(err, ec, "fake precheck refusal"); return -1; }
    return 0;
}
static bb3d_gpu *create(int w, int h, char *err, size_t ec) {
    bb3d_gpu *g;
    if (!strcmp(mode(), "create_fail")) { snprintf(err, ec, "fake context failure"); return NULL; }
    g = (bb3d_gpu *)calloc(1, sizeof *g);
    if (g) { g->w = w; g->h = h; g->live = 1; }
    return g;
}
static int target(bb3d_gpu *g, int slot, int w, int h) {
    if (g->slot_w[slot] != w || g->slot_h[slot] != h) { if (!g->slot_w[slot]) g->live++; g->slot_w[slot] = w; g->slot_h[slot] = h; g->recreations[slot]++; }
    return 0;
}
static int maybe_hang_or_fail(bb3d_gpu *g) {
    const char *at = getenv("BB3D_FAKE_HANG_AT"), *ms = getenv("BB3D_FAKE_HANG_MS");
    g->calls++;
    if (!strcmp(mode(), "render_fail")) return -1;
    if (!strcmp(mode(), "hang") && g->calls == (at ? atoi(at) : 3)) fsleep(ms ? atoi(ms) : 6000);
    return 0;
}
static void fill_stats(bb3d_gpu *g, int slot, bb3d_frame *out, bb3d_gpu_stats *st) {
    if (!st) return;
    st->target_slot = slot; st->target_w = out->w; st->target_h = out->h;
    st->target_recreations[0] = g->recreations[0]; st->target_recreations[1] = g->recreations[1];
}
static int render(bb3d_gpu *g, bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, int presentation, bb3d_frame *out, bb3d_gpu_stats *st) {
    (void)presentation;
    if (maybe_hang_or_fail(g)) return -1;
    if (!out->rgba) return -1;
    target(g, 0, out->w, out->h);
    bb3d_render(w, s, o, out);
    fill_stats(g, 0, out, st);
    return 0;
}
static int render_shot(bb3d_gpu *g, bb3d_world *w, const bb3d_scene *s, int shot, float t, int long_px, unsigned extra, bb3d_frame *out, bb3d_gpu_stats *st) {
    bb3d_render_opts o; bb3d_cam_state cs; int W, H;
    (void)extra;
    if (maybe_hang_or_fail(g)) return -1;
    if (shot < 0 || shot >= s->n_shots) return -1;
    bb3d_shot_camera(s, &s->shots[shot], t, &cs);
    if (cs.aspect < 1) { H = long_px; W = (int)(long_px * cs.aspect + 0.5f); } else { W = long_px; H = (int)(long_px / cs.aspect + 0.5f); }
    if (!out->rgba || out->w != W || out->h != H) { bb3d_frame_free(out); if (bb3d_frame_alloc(out, W, H)) return -1; }
    target(g, 1, W, H);
    memset(&o, 0, sizeof o); bb3d_view_shot(&o.view, &cs); o.flags = BB3D_DRAW_SHOT; o.shot = shot; o.exclude_camera = shot;
    bb3d_render(w, s, &o, out);
    fill_stats(g, 1, out, st);
    return 0;
}
static void trim(bb3d_gpu *g) { (void)g; }
static int live_objects(const bb3d_gpu *g) { return g ? g->live : 0; }
static void destroy(bb3d_gpu *g) { if (g) { g->live = 0; free(g); } }

static const bb3d_gpu_backend BACKEND = { BB3D_GPU_API_VERSION, "fake-cpu-raster-test-double", precheck, create, render, render_shot, trim, live_objects, destroy };
FAKE_EXPORT const bb3d_gpu_backend *bb3d_gpu_get_backend(void) { return &BACKEND; }
