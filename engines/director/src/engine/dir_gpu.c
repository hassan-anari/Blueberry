#include "dir_gpu.h"
#include "director_3d_gpu.h"
#include "bbf/bbf_core.h"
#include "../core/bb3d_material.h"
#include "../core/bb3d_sys.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(_WIN32)
#include <windows.h>
#endif
enum { CMD_NONE = 0, CMD_PRECHECK, CMD_CREATE, CMD_VIEW, CMD_SHOT, CMD_DESTROY, CMD_QUIT };

typedef struct gpu_shared {
    pthread_mutex_t mu; pthread_cond_t cv_cmd, cv_done;
    int cmd, seq, done_seq, result, abandoned, quit;
    /* command payload (owned by the thread once posted) */
    bb3d_scene *scene; bb3d_render_opts opts; int w, h, shot, long_px;
    bb3d_frame frame; bb3d_gpu_stats stats; bb3d_gpu_caps caps; char err[256];
    /* thread-owned */
    dir_gpu_release_fn rel; void *rel_user; const bb3d_gpu_backend *be; bb3d_gpu *ctx; bb3d_world *world; bb3d_matlib *mat;
    char pack_dirs[16][520]; int n_pack_dirs;
    int live_after_destroy;
} gpu_shared;

struct dir_gpu {
    gpu_shared *sh; pthread_t th; int timeout_ms; dir_gpu_state state; dir_gpu_info info;
    volatile int inflight;    /* a host call is inside the backend */
    pthread_mutex_t hostmu;   /* serialises host calls; close() from another thread waits for an in-flight frame (bounded) */
};
static volatile int g_hung_once;   /* a backend that hung once is not used again in this process */
/* PH05-DS-I02: a driver the backend's precheck refused (no OpenGL 3.3+) is not probed again in this process: each probe
 * maps and unmaps opengl32 + the ICD (one OS handle per cycle on Windows, run 48598081727 G012 sysgl); new sessions get
 * the same refusal without acquiring the runtime. A restart (or a new engine generation) probes again. */
static volatile int g_refused_once;
static char g_refused_why[240];
int dir_gpu_process_refusal(char *why, size_t wc) {
    if (g_hung_once) { if (why && wc) snprintf(why, wc, "GPU backend stalled earlier in this process: CPU renderer until restart"); return BBF_E_TIMEOUT; }
    if (g_refused_once) { if (why && wc) snprintf(why, wc, "%s (refused earlier in this process; CPU until restart)", g_refused_why); return BBF_E_UNSUPPORTED; }
    return 0;
}

static volatile int g_threads_alive, g_backends_held;
/* PH05-M-GPU01 F4 diagnosis switches (set only by the ENGINEERING build from BB_DIR_GPU_DIAG; product builds never call
 * dir_gpu_diag_set): attribution of the switch-path growth, never an acceptance configuration */
static unsigned g_diag; static bb3d_gpu_caps g_diag_caps; static int g_diag_caps_ok;
void dir_gpu_diag_set(unsigned flags) { g_diag = flags; }
int dir_gpu_threads_alive(void) { return g_threads_alive; }
int dir_gpu_budget_ms(int w, int h) {
    long long px = (long long)(w > 0 ? w : 0) * (long long)(h > 0 ? h : 0), ms = 2000 + px / 1000;
    return (int)(ms > 8000 ? 8000 : ms);
}
int dir_gpu_backends_held(void) { return g_backends_held; }
static void backend_release(gpu_shared *s) {   /* exactly once, after the last backend call */
    dir_gpu_release_fn rel = s->rel;
    if (!rel) return;
    s->rel = NULL; s->be = NULL;
    rel(s->rel_user);
    __sync_sub_and_fetch(&g_backends_held, 1);
}

static void shared_free(gpu_shared *s) {
    if (s->world) bb3d_world_destroy(s->world);
    if (s->mat) bb3d_matlib_free(s->mat);
    bb3d_frame_free(&s->frame);
    free(s->scene);
    backend_release(s);
    pthread_mutex_destroy(&s->mu); pthread_cond_destroy(&s->cv_cmd); pthread_cond_destroy(&s->cv_done);
    free(s);
}

/* PH05-M02 R2: every exit of dir_gpu_open / dir_gpu_close that frees the handle object releases its host mutex too.
 * winpthreads backs an initialised mutex with a kernel object, so the refused-open path (no backend installed: the CPU-only
 * product path) leaked one handle per call (+497 handles over 500 iterations in the cpu control of run 48365714262). */
static void handle_free(dir_gpu *g) {
    if (!g) return;
    pthread_mutex_destroy(&g->hostmu);
    free(g);
}

/* PH05-M-GPU01 F4 correction (b): after a GPU renderer is torn down (thread joined, context, render targets, meshes,
 * textures and the CPU-side material library freed), coalesce the process heap and return its free pages to the OS.
 * Diagnosis (run 48591720667): the per-session peak is flat but the committed residual after close is bimodal (~70 MB or
 * 125-160 MB) and its upper mode drifts upward - freed GPU-session memory kept committed by the CRT/process heap - while
 * the same loop without OpenGL stays flat. Only the serialized process heap (the UCRT heap of the engine, the backend and
 * the driver) is compacted; it runs on the closing thread, never inside a frame. */
static void heap_return(void) {
#if defined(_WIN32)
    HeapCompact(GetProcessHeap(), 0);
#endif
}

static int do_cmd(gpu_shared *s, int cmd) {
    int r = -1; char err[256]; err[0] = 0;
    switch (cmd) {
    case CMD_PRECHECK:
        r = s->be->precheck(&s->caps, err, sizeof err);
        break;
    case CMD_CREATE: {
        int i; char e2[256];
        s->world = bb3d_world_create();
        for (i = 0; i < s->n_pack_dirs; i++) {
            e2[0] = 0;
            if (!s->mat) s->mat = bb3d_matlib_load(s->pack_dirs[i], e2, sizeof e2);
            else bb3d_matlib_add_pack(s->mat, s->pack_dirs[i], e2, sizeof e2);
        }
        if (s->world) bb3d_world_set_materials(s->world, s->mat);
        s->ctx = s->world ? s->be->create(s->w, s->h, err, sizeof err) : NULL;
        r = s->ctx ? 0 : -1;
        break; }
    case CMD_VIEW:
        bb3d_world_sync(s->world, s->scene, -1, 0, NULL);
        memset(&s->stats, 0, sizeof s->stats);
        r = s->be->render(s->ctx, s->world, s->scene, &s->opts, 1, &s->frame, &s->stats);
        break;
    case CMD_SHOT:
        bb3d_world_sync(s->world, s->scene, s->shot, 0, NULL);
        memset(&s->stats, 0, sizeof s->stats);
        r = s->be->render_shot(s->ctx, s->world, s->scene, s->shot, 0, s->long_px, 0, &s->frame, &s->stats);
        break;
    case CMD_DESTROY:
        if (s->ctx) { s->be->destroy(s->ctx); s->ctx = NULL; }
        s->live_after_destroy = 0;
        r = 0;
        break;
    default: break;
    }
    if (err[0]) snprintf(s->err, sizeof s->err, "%s", err);
    return r;
}

static void *gpu_thread(void *arg) {
    gpu_shared *s = (gpu_shared *)arg; int seen = 0, abandoned;
    pthread_mutex_lock(&s->mu);
    for (;;) {
        int cmd, r;
        while (s->seq == seen && !s->quit) pthread_cond_wait(&s->cv_cmd, &s->mu);   /* idle: blocked, no polling */
        if (s->seq == seen && s->quit) break;
        seen = s->seq; cmd = s->cmd;
        pthread_mutex_unlock(&s->mu);
        r = do_cmd(s, cmd);
        pthread_mutex_lock(&s->mu);
        s->result = r; s->done_seq = seen;
        pthread_cond_broadcast(&s->cv_done);
        if (cmd == CMD_QUIT || s->abandoned) break;
    }
    abandoned = s->abandoned;
    pthread_mutex_unlock(&s->mu);
    if (abandoned) {            /* host gave up waiting: this thread owns and releases everything */
        if (s->ctx) { s->be->destroy(s->ctx); s->ctx = NULL; }
        shared_free(s);
    }
    __sync_sub_and_fetch(&g_threads_alive, 1);
    return NULL;
}

/* posts a command and waits at most timeout_ms; -2 = timeout (backend abandoned) */
static int post(dir_gpu *g, int cmd, int timeout_ms) {
    gpu_shared *s = g->sh; struct timespec ts; int my, rc = 0, r;
    pthread_mutex_lock(&s->mu);
    s->cmd = cmd; my = ++s->seq;
    pthread_cond_signal(&s->cv_cmd);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeout_ms / 1000; ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    while (s->done_seq != my && rc != ETIMEDOUT) rc = pthread_cond_timedwait(&s->cv_done, &s->mu, &ts);
    if (s->done_seq != my) {
        s->abandoned = 1;          /* the thread frees shared state when (if) the call returns */
        pthread_mutex_unlock(&s->mu);
        pthread_detach(g->th);
        g->sh = NULL; g->state = DIR_GPU_HUNG; g->info.timeouts++; g_hung_once = 1;
        return -2;
    }
    r = s->result;
    pthread_mutex_unlock(&s->mu);
    return r;
}

dir_gpu *dir_gpu_open_backend(const bb3d_gpu_backend *be, dir_gpu_release_fn rel, void *rel_user, const char *const *pack_dirs,
                              int n_pack_dirs, int w, int h, int timeout_ms, char *why, size_t wc) {
    dir_gpu *g; gpu_shared *s; double t0 = bb3d_now_ms(); int i, r;
    if (why && wc) why[0] = 0;
    if (rel) __sync_add_and_fetch(&g_backends_held, 1);
    if (g_hung_once) { snprintf(why, wc, "GPU backend hung earlier in this process; CPU renderer until restart"); if (rel) { rel(rel_user); __sync_sub_and_fetch(&g_backends_held, 1); } return NULL; }
    g = (dir_gpu *)calloc(1, sizeof *g); s = (gpu_shared *)calloc(1, sizeof *s);
    if (!g || !s) { free(g); free(s); snprintf(why, wc, "out of memory"); if (rel) { rel(rel_user); __sync_sub_and_fetch(&g_backends_held, 1); } return NULL; }
    g->sh = s; g->timeout_ms = timeout_ms > 0 ? timeout_ms : 2000;
    pthread_mutex_init(&g->hostmu, NULL);
    pthread_mutex_init(&s->mu, NULL); pthread_cond_init(&s->cv_cmd, NULL); pthread_cond_init(&s->cv_done, NULL);
    s->rel = rel; s->rel_user = rel_user;
    if (!be) { snprintf(why, wc, "GPU backend not installed (CPU renderer)"); goto fail; }
    s->be = be;
    if (s->be->api_version != BB3D_GPU_API_VERSION || !s->be->precheck || !s->be->create || !s->be->render || !s->be->render_shot || !s->be->destroy) {
        snprintf(why, wc, "GPU backend api_version %u incompatible (need %d)", s->be->api_version, BB3D_GPU_API_VERSION); goto fail;
    }
    for (i = 0; i < n_pack_dirs && i < 16; i++) snprintf(s->pack_dirs[s->n_pack_dirs++], sizeof s->pack_dirs[0], "%s", pack_dirs[i]);
    s->w = w; s->h = h;
    g->info.load_ms = bb3d_now_ms() - t0;
    __sync_add_and_fetch(&g_threads_alive, 1);
    if (pthread_create(&g->th, NULL, gpu_thread, s)) { __sync_sub_and_fetch(&g_threads_alive, 1); snprintf(why, wc, "GPU thread could not start"); goto fail; }
    t0 = bb3d_now_ms();
    if (g_diag & DIR_GPU_DIAG_REUSE_PRECHECK && g_diag_caps_ok) { s->caps = g_diag_caps; r = 0; }   /* diagnostic only */
    else r = post(g, CMD_PRECHECK, g->timeout_ms);
    if (r == 0 && (g_diag & DIR_GPU_DIAG_REUSE_PRECHECK)) { g_diag_caps = s->caps; g_diag_caps_ok = 1; }
    g->info.precheck_ms = bb3d_now_ms() - t0;
    if (r == -2) { snprintf(why, wc, "GPU precheck timed out after %d ms (backend abandoned, CPU renderer)", g->timeout_ms); handle_free(g); return NULL; }
    snprintf(g->info.renderer, sizeof g->info.renderer, "%s | %s | GL %d.%d", s->caps.vendor, s->caps.renderer, s->caps.gl_major, s->caps.gl_minor);
    g->info.software = s->caps.software;
    if (r != 0) {
        snprintf(why, wc, "GPU precheck refused: %.200s", s->err[0] ? s->err : "unsupported");
        snprintf(g_refused_why, sizeof g_refused_why, "%s", why); g_refused_once = 1;
        dir_gpu_close(g, g->timeout_ms); return NULL;
    }
    t0 = bb3d_now_ms();
    r = post(g, CMD_CREATE, g->timeout_ms);
    g->info.create_ms = bb3d_now_ms() - t0;
    if (r == -2) { snprintf(why, wc, "GPU context creation timed out (backend abandoned, CPU renderer)"); handle_free(g); return NULL; }
    if (r != 0) { snprintf(why, wc, "GPU context creation failed: %.200s", s->err); dir_gpu_close(g, g->timeout_ms); return NULL; }
    g->state = DIR_GPU_READY;
    return g;
fail:
    shared_free(s); handle_free(g);
    return NULL;
}

static int frame_out(gpu_shared *s, bb3d_frame *out) {
    if (!s->frame.rgba) return -1;
    if (!out->rgba || out->w != s->frame.w || out->h != s->frame.h) { bb3d_frame_free(out); if (bb3d_frame_alloc(out, s->frame.w, s->frame.h)) return -1; }
    memcpy(out->rgba, s->frame.rgba, (size_t)s->frame.w * s->frame.h * 4);
    return 0;
}
static int snapshot(gpu_shared *s, dir_session *ss) {
    dir_render_ctx *rc = dir_session_render_ctx(ss);
    if (!s->scene && !(s->scene = (bb3d_scene *)malloc(sizeof(bb3d_scene)))) return -1;
    memcpy(s->scene, rc->bs, sizeof(bb3d_scene));
    return 0;
}
static int render_viewport_locked(dir_gpu *g, dir_session *ss, int w, int h, bb3d_frame *out);
static int render_shot_locked(dir_gpu *g, dir_session *ss, const char *shot_id, int vertical, int long_px, bb3d_frame *out);
int dir_gpu_render_viewport(dir_gpu *g, dir_session *ss, int w, int h, bb3d_frame *out) {
    int r; if (!g) return -1;
    pthread_mutex_lock(&g->hostmu); g->inflight = 1; r = render_viewport_locked(g, ss, w, h, out); g->inflight = 0; pthread_mutex_unlock(&g->hostmu);
    return r;
}
int dir_gpu_render_shot(dir_gpu *g, dir_session *ss, const char *shot_id, int vertical, int long_px, bb3d_frame *out) {
    int r; if (!g) return -1;
    pthread_mutex_lock(&g->hostmu); g->inflight = 1; r = render_shot_locked(g, ss, shot_id, vertical, long_px, out); g->inflight = 0; pthread_mutex_unlock(&g->hostmu);
    return r;
}
static int render_viewport_locked(dir_gpu *g, dir_session *ss, int w, int h, bb3d_frame *out) {
    int r; double t0;
    if (!g || g->state != DIR_GPU_READY) return -1;
    if (snapshot(g->sh, ss)) return -1;
    dir_session_orbit_view(ss, w, h, &g->sh->opts);
    if (!g->sh->frame.rgba || g->sh->frame.w != w || g->sh->frame.h != h) { bb3d_frame_free(&g->sh->frame); if (bb3d_frame_alloc(&g->sh->frame, w, h)) return -1; }
    t0 = bb3d_now_ms();
    r = post(g, CMD_VIEW, g->timeout_ms);
    if (r == -2) return -2;
    g->info.last_frame_ms = bb3d_now_ms() - t0;
    if (r != 0) { g->state = DIR_GPU_FAILED; g->info.failures++; return -1; }
    g->info.frames++;
    g->info.target_recreations[0] = g->sh->stats.target_recreations[0]; g->info.target_recreations[1] = g->sh->stats.target_recreations[1];
    return frame_out(g->sh, out);
}
static int render_shot_locked(dir_gpu *g, dir_session *ss, const char *shot_id, int vertical, int long_px, bb3d_frame *out) {
    int r, i = dir_scene_find_shot(dir_session_scene(ss), shot_id); double t0;
    if (!g || g->state != DIR_GPU_READY || i < 0) return -1;
    if (snapshot(g->sh, ss)) return -1;
    g->sh->scene->cameras[i].aspect_w = vertical ? 9 : 16; g->sh->scene->cameras[i].aspect_h = vertical ? 16 : 9;
    g->sh->shot = i; g->sh->long_px = long_px;
    t0 = bb3d_now_ms();
    r = post(g, CMD_SHOT, g->timeout_ms);
    if (r == -2) return -2;
    g->info.last_frame_ms = bb3d_now_ms() - t0;
    if (r != 0) { g->state = DIR_GPU_FAILED; g->info.failures++; return -1; }
    g->info.frames++;
    g->info.target_recreations[0] = g->sh->stats.target_recreations[0]; g->info.target_recreations[1] = g->sh->stats.target_recreations[1];
    return frame_out(g->sh, out);
}
int dir_gpu_inflight(const dir_gpu *g) { return g ? g->inflight : 0; }
dir_gpu_state dir_gpu_get_state(const dir_gpu *g) { return g ? g->state : DIR_GPU_OFF; }
void dir_gpu_get_info(const dir_gpu *g, dir_gpu_info *info) { if (g) *info = g->info; else memset(info, 0, sizeof *info); }

int dir_gpu_close(dir_gpu *g, int timeout_ms) {
    int r = 0, tmo = timeout_ms > 0 ? timeout_ms : (g ? g->timeout_ms : 2000);
    struct timespec ts;
    if (!g) return 0;
    /* a frame may be in flight on another host thread (window closed while rendering): wait for it, bounded */
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += tmo / 1000; ts.tv_nsec += (long)(tmo % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    if (pthread_mutex_timedlock(&g->hostmu, &ts) != 0) return -2;   /* the in-flight call abandons on its own timeout; caller retries close */
    pthread_mutex_unlock(&g->hostmu);
    if (g->sh) {
        gpu_shared *s = g->sh;
        if (post(g, CMD_DESTROY, tmo) == -2) { handle_free(g); return -2; }
        g->info.live_objects_after_destroy = (s->be && s->be->live_objects && s->ctx) ? s->be->live_objects(s->ctx) : 0;
        pthread_mutex_lock(&s->mu); s->quit = 1; pthread_cond_signal(&s->cv_cmd); pthread_mutex_unlock(&s->mu);
        pthread_join(g->th, NULL);
        shared_free(s);
        heap_return();
    }
    handle_free(g);
    return r;
}
