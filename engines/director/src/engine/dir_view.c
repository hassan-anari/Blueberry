/* PH05-M-ADOPT01 — director_view@1 (CONTRACT_DELTA §9 declarations) over the engine-internal interactive session.
 * See dir_view.h. */
#include "dir_view.h"
#include "dir_engine.h"
#include "dir_assets.h"
#include "dir_render.h"
#include "dir_gpu_rt.h"
#include "../core/bb3d_json.h"
#include "../core/bb3d_sys.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VIEW_MAGIC 0x44564931u   /* "DVI1" */

struct bbf_director_session {
    uint32_t magic;
    bbf_module_inst *owner;
    dir_session *ss;
    dir_gpu_rt *rt;               /* PH05-M-GPU01: verified GPU runtime, held from the first "gpu" request until close() */
    dir_gpu *gpu;                 /* open while the Studio uses the GPU backend ("backend":"gpu") */
    int gpu_refused, gpu_status;  /* GPU unusable for the rest of this session, last bbf status */
    char gpu_why[240];            /* why the GPU path is not used (refusal / fallback), engineering text */
    /* PH05-DS-I02 (C2): what the LAST successful render really used (frame_info) */
    int last_gpu, last_req_gpu, last_status, last_budget, gpu_budget;
    int rendered;                 /* A1 (0.8.2): 1 after the first successful render() of the session */
    char last_why[240];
    struct bbf_director_session *next;
};

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
void dir_view_unload(void) { pthread_mutex_destroy(&g_mu); { pthread_mutex_t z = PTHREAD_MUTEX_INITIALIZER; g_mu = z; } }   /* see bb3d_sys_unload */
static struct bbf_director_session *g_sessions;
/* PH05-DS-I02 (C3): the verified GPU runtime is held per engine LOAD GENERATION (module instance), not per session:
 * sessions borrow it; GPU renderers take their own reference (dir_gpu_rt_open). Studio session churn then never maps /
 * unmaps opengl32 + the ICD per session (run 48643086342 G021: +1 OS handle per session cycle with session residency);
 * the lease goes at destroy() (engine unload - the Studio unloads the idle engine when its page is hidden), after which
 * the host unmaps backend, opengl32 and the driver. Within a session (CPU<->GPU switches) nothing changes (F4 path). */
#define RT_SLOTS 8
static struct { bbf_module_inst *owner; dir_gpu_rt *rt; } g_rt[RT_SLOTS];
static dir_gpu_rt *instance_rt(bbf_module_inst *m, int *status, char *why, size_t wc) {
    int i, free_slot = -1; dir_gpu_rt *rt = NULL;
    pthread_mutex_lock(&g_mu);
    for (i = 0; i < RT_SLOTS; i++) { if (g_rt[i].owner == m && g_rt[i].rt) { rt = g_rt[i].rt; break; } if (!g_rt[i].owner && free_slot < 0) free_slot = i; }
    if (!rt) pthread_mutex_unlock(&g_mu);
    if (rt) { dir_gpu_rt_retain(rt); pthread_mutex_unlock(&g_mu); if (status) *status = BBF_OK; return rt; }
    rt = dir_gpu_rt_acquire(dir_engine_asset_src(m), status, why, wc);   /* host call (may map): outside the lock */
    if (!rt) return NULL;
    pthread_mutex_lock(&g_mu);
    for (i = 0; i < RT_SLOTS; i++) if (g_rt[i].owner == m && g_rt[i].rt) break;
    if (i < RT_SLOTS) { dir_gpu_rt *won = g_rt[i].rt; dir_gpu_rt_retain(won); pthread_mutex_unlock(&g_mu); dir_gpu_rt_release(rt); return won; }   /* another session won */
    else if (free_slot >= 0 && !g_rt[free_slot].owner) { g_rt[free_slot].owner = m; g_rt[free_slot].rt = rt; dir_gpu_rt_retain(rt); }   /* the generation's + the session's reference */
    else { pthread_mutex_unlock(&g_mu); dir_gpu_rt_release(rt); if (status) *status = BBF_E_BUSY; snprintf(why, wc, "too many engine generations hold a GPU runtime"); return NULL; }
    pthread_mutex_unlock(&g_mu);
    return rt;
}
/* destroy(): the generation's runtime reference goes (renderers still open keep theirs until they return) */
void dir_view_release_runtime(bbf_module_inst *m) {
    int i; dir_gpu_rt *rt = NULL;
    pthread_mutex_lock(&g_mu);
    for (i = 0; i < RT_SLOTS; i++) if (g_rt[i].owner == m) { rt = g_rt[i].rt; g_rt[i].owner = NULL; g_rt[i].rt = NULL; }
    pthread_mutex_unlock(&g_mu);
    if (rt) dir_gpu_rt_release(rt);
}
static int g_frames;   /* producer-owned frames not yet released */

static void put_err(char *err, size_t cap, const char *m) { if (err && cap) snprintf(err, cap, "%s", m); }
static int session_ok(const bbf_director_session *s) {
    const bbf_director_session *p; int ok = 0;
    if (!s) return 0;
    pthread_mutex_lock(&g_mu);
    for (p = g_sessions; p; p = p->next) if (p == s && p->magic == VIEW_MAGIC) { ok = 1; break; }
    pthread_mutex_unlock(&g_mu);
    return ok;
}
static char *dupstr(const char *s) { size_t n = strlen(s) + 1; char *d = (char *)malloc(n); if (d) memcpy(d, s, n); return d; }
static int parse(bj_doc *d, const char *json) {
    bj_limits lim; bj_default_limits(&lim); lim.max_bytes = 64u << 10; memset(d, 0, sizeof *d);
    if (!json || bj_parse(d, json, strlen(json), &lim) || bj_root(d)->type != BJ_OBJ) { bj_free(d); return -1; }
    return 0;
}
static const char *jstr(const bj_doc *d, const char *k) { const bj_node *n = bj_get(d, bj_root(d), k); return n && n->type == BJ_STR ? n->str : NULL; }
static int jnum(const bj_doc *d, const char *k, double *v) { const bj_node *n = bj_get(d, bj_root(d), k); if (!n || n->type != BJ_NUM) return -1; *v = n->num; return 0; }
static int jvec3(const bj_doc *d, const char *k, double v[3]) {
    const bj_node *a = bj_get(d, bj_root(d), k), *e; int i;
    if (!a || a->type != BJ_ARR || a->count != 3) return -1;
    for (i = 0; i < 3; i++) { if (!(e = bj_child(d, a, i)) || e->type != BJ_NUM) return -1; v[i] = e->num; }
    return 0;
}

/* ------------------------------------------------------------------ open / close */
static int v_open(bbf_module_inst *m, const char *scene_json, bbf_director_session **out, char *err, size_t errcap) {
    const struct dir_asset_src *src; dir_issues is; bbf_director_session *s; int st = BBF_E_INTERNAL; char msg[300] = "";
    if (out) *out = NULL;
    if (!m || !scene_json || !out) { put_err(err, errcap, "NULL argument"); return BBF_E_ARG; }
    if (!(src = dir_engine_asset_src(m))) { put_err(err, errcap, "host offers no asset services (director_view@1 needs a native contract 1.5.0 host)"); return BBF_E_UNAVAILABLE; }
    if (!(s = (bbf_director_session *)calloc(1, sizeof *s))) return BBF_E_INTERNAL;
    if (dir_issues_init(&is)) { free(s); return BBF_E_INTERNAL; }
    s->ss = dir_session_open_src(src, scene_json, strlen(scene_json), &is, &st, msg, sizeof msg);
    if (!s->ss) {
        if (st == BBF_E_FORMAT && is.n) snprintf(msg, sizeof msg, "scene invalid: %.200s %.48s", is.v[0].pointer, is.v[0].code);
        put_err(err, errcap, msg[0] ? msg : "session open failed");
        dir_issues_free(&is); free(s); return st;
    }
    dir_issues_free(&is);
    s->magic = VIEW_MAGIC; s->owner = m;
    pthread_mutex_lock(&g_mu); s->next = g_sessions; g_sessions = s; pthread_mutex_unlock(&g_mu);
    *out = s;
    return BBF_OK;
}
static void v_close(bbf_director_session *s) {
    bbf_director_session **pp; int found = 0;
    if (!s) return;
    pthread_mutex_lock(&g_mu);
    for (pp = &g_sessions; *pp; pp = &(*pp)->next) if (*pp == s && s->magic == VIEW_MAGIC) { *pp = s->next; found = 1; break; }
    pthread_mutex_unlock(&g_mu);
    if (!found) return;                       /* unknown / already closed: never touched */
    s->magic = 0;
    if (s->gpu) { dir_gpu_close(s->gpu, 0); s->gpu = NULL; }   /* GPU first: its thread read the leased packs */
    if (s->rt) { dir_gpu_rt_release(s->rt); s->rt = NULL; }   /* the session's reference; the generation keeps the lease (destroy) */
    dir_session_close(s->ss);                 /* releases the session's leases and mounts */
    free(s);
}
int dir_view_open_sessions(bbf_module_inst *m) {
    const bbf_director_session *p; int n = 0;
    pthread_mutex_lock(&g_mu);
    for (p = g_sessions; p; p = p->next) if (p->owner == m) n++;
    pthread_mutex_unlock(&g_mu);
    return n;
}
void dir_view_close_all(bbf_module_inst *m) {
    for (;;) {
        bbf_director_session *p, *hit = NULL;
        pthread_mutex_lock(&g_mu);
        for (p = g_sessions; p; p = p->next) if (p->owner == m) { hit = p; break; }
        pthread_mutex_unlock(&g_mu);
        if (!hit) return;
        v_close(hit);
    }
}

/* ------------------------------------------------------------------ frames */
typedef struct { bbf_video_frame f; uint8_t *px; } view_frame;
static void frame_release(bbf_video_frame *f) {
    view_frame *vf = f ? (view_frame *)f->producer : NULL;
    if (!vf) return;
    f->producer = NULL; f->planes[0] = NULL;
    free(vf->px); free(vf);
    pthread_mutex_lock(&g_mu); g_frames--; pthread_mutex_unlock(&g_mu);
}
static void frame_retain(bbf_video_frame *f) { (void)f; }   /* single delivery; retain is not offered (no-op) */
int dir_view_live_frames(void) { int n; pthread_mutex_lock(&g_mu); n = g_frames; pthread_mutex_unlock(&g_mu); return n; }

static void gpu_failed(bbf_director_session *s, int gr) {   /* a GPU frame failed or timed out: back to CPU for this session */
    if (s->gpu) { dir_gpu_close(s->gpu, 0); s->gpu = NULL; }
    if (s->rt) { dir_gpu_rt_release(s->rt); s->rt = NULL; }   /* a hung renderer keeps its own reference until it returns */
    s->gpu_refused = 1;
    s->gpu_status = gr == -2 ? BBF_E_TIMEOUT : BBF_E_UNAVAILABLE;
    snprintf(s->gpu_why, sizeof s->gpu_why, gr == -2 ? "GPU command exceeded its budget (stall): CPU for this session, GPU disabled until restart"
                                                     : "GPU renderer failed: CPU for this session");
}
static int v_render(bbf_director_session *s, const char *view_json, int32_t w, int32_t h, int32_t pf, const bbf_progress *pg, bbf_video_frame *out) {
    bj_doc d; const char *kind; bb3d_frame fr; int rc = -1, i, gr = 1, want_gpu = 0; view_frame *vf;
    if (!session_ok(s) || !out || !view_json) return BBF_E_ARG;
    if (out->size < (uint32_t)sizeof(bbf_video_frame)) return BBF_E_ARG;
    if (pf != BBF_PIX_BGRA8_PREMUL) return BBF_E_UNSUPPORTED;
    if (w < 16 || h < 16 || w > 8192 || h > 8192) return BBF_E_ARG;
    if (pg && pg->cancel && *pg->cancel) return BBF_CANCELLED;
    if (parse(&d, view_json) || !(kind = jstr(&d, "view"))) { bj_free(&d); return BBF_E_FORMAT; }
    memset(&fr, 0, sizeof fr);
    {   /* PH05-M-GPU01: engine-side IR-03 backend hint (DEF, not advertised): "cpu" (default) | "gpu". "gpu" acquires the
         * verified runtime once per session; any refusal or GPU failure renders this frame on the CPU (truthful fallback).
         * "cpu" after "gpu" is the CPU<->GPU switch: the backend is closed and its runtime lease released. */
        const char *be = jstr(&d, "backend");
        if (be && strcmp(be, "cpu") && strcmp(be, "gpu")) { bj_free(&d); return BBF_E_FORMAT; }
        want_gpu = be && !strcmp(be, "gpu");
        /* "cpu": the GPU renderer is closed (context, GL thread, GPU resources); the verified runtime stays leased for
         * the session (F4 correction (a)), a refusal is forgotten so the next "gpu" request asks the host again */
        /* a refusal (runtime refused, driver refused by precheck, create failed, renderer failed) holds for the rest of the
         * session: re-probing on every toggle would load and unload opengl32.dll + the driver each time (one OS handle
         * per cycle on Windows, run 48598081727 G012 sysgl). A new session asks again. */
        if (!want_gpu) { if (s->gpu) { dir_gpu_close(s->gpu, 0); s->gpu = NULL; } }
        else if (!s->gpu && !s->gpu_refused) {
            const dir_resolution *res = dir_session_resolution(s->ss); char why[320] = ""; const char *dirs[DIR_MAX_PACKAGES * 2]; int k;
            for (k = 0; k < res->n_pack_dirs && k < DIR_MAX_PACKAGES * 2; k++) dirs[k] = res->pack_dirs[k];   /* verified bbf-lease mounts */
            int pr = dir_gpu_process_refusal(why, sizeof why);
            if (pr) s->gpu_status = pr;
            else if (!s->rt) s->rt = instance_rt(s->owner, &s->gpu_status, why, sizeof why);
            if (!pr && s->rt) s->gpu = dir_gpu_rt_open(s->rt, dirs, k, w, h, s->gpu_budget = dir_gpu_budget_ms(w, h), why, sizeof why);
            if (!s->gpu) {
                s->gpu_refused = 1;   /* unusable here (refused runtime, precheck, create): nothing stays held */
                if (s->rt) { dir_gpu_rt_release(s->rt); s->rt = NULL; s->gpu_status = BBF_E_UNAVAILABLE; dir_view_release_runtime(s->owner); }   /* refused: nothing stays held */
                if (s->gpu_status == BBF_OK) s->gpu_status = BBF_E_UNAVAILABLE;
                snprintf(s->gpu_why, sizeof s->gpu_why, "%s", why[0] ? why : "GPU unavailable: CPU renderer");
                if (s->owner && dir_engine_host(s->owner) && dir_engine_host(s->owner)->log) dir_engine_host(s->owner)->log(1, DIR_MODULE_ID, why);
            }
        }
    }
    if (!strcmp(kind, "orbit")) {
        double yaw = 35, pitch = 32, dist = 0;
        jnum(&d, "yaw_deg", &yaw); jnum(&d, "pitch_deg", &pitch); jnum(&d, "dist_m", &dist);
        if (!(yaw >= -720 && yaw <= 720 && pitch >= -89 && pitch <= 89 && dist >= 0 && dist <= 1000)) { bj_free(&d); return BBF_E_ARG; }
        dir_session_set_orbit(s->ss, (float)yaw, (float)pitch, (float)dist);
        if (want_gpu && s->gpu) gr = dir_gpu_render_viewport(s->gpu, s->ss, w, h, &fr);
        if (gr != 0) { if (gr != 1) gpu_failed(s, gr); rc = dir_session_render_viewport(s->ss, w, h, &fr, NULL); } else rc = 0;
    } else if (!strcmp(kind, "shot")) {
        const char *shot = jstr(&d, "shot_id"); double q = 0;
        jnum(&d, "quality", &q);
        if (!shot || dir_scene_find_shot(dir_session_scene(s->ss), shot) < 0) { bj_free(&d); bb3d_frame_free(&fr); return BBF_E_NOT_FOUND; }
        if (want_gpu && s->gpu) {
            gr = dir_gpu_render_shot(s->gpu, s->ss, shot, h > w, w > h ? w : h, &fr);
            if (gr == 0 && (fr.w != w || fr.h != h)) { bb3d_frame_free(&fr); memset(&fr, 0, sizeof fr); gr = 1; }   /* aspect not 16:9 / 9:16: CPU */
        }
        if (gr != 0) { if (gr != 1) gpu_failed(s, gr); rc = dir_session_render_preview(s->ss, shot, w, h, q != 0, &fr, NULL); } else rc = 0;
    } else { bj_free(&d); return BBF_E_FORMAT; }
    bj_free(&d);
    if (rc == 1) { bb3d_frame_free(&fr); return BBF_CANCELLED; }
    if (rc != 0 || !fr.rgba) { bb3d_frame_free(&fr); return BBF_E_INTERNAL; }
    if ((rc = dir_session_read_status(s->ss)) != BBF_OK) { bb3d_frame_free(&fr); return rc; }   /* never a frame from unverified bytes */
    if (pg && pg->cancel && *pg->cancel) { bb3d_frame_free(&fr); return BBF_CANCELLED; }
    if (!(vf = (view_frame *)calloc(1, sizeof *vf)) || !(vf->px = (uint8_t *)malloc((size_t)w * (size_t)h * 4))) { free(vf); bb3d_frame_free(&fr); return BBF_E_INTERNAL; }
    for (i = 0; i < w * h; i++) {               /* RGBA (opaque renderer output) -> BGRA premultiplied */
        const uint8_t *p = (const uint8_t *)fr.rgba + (size_t)i * 4; uint8_t *q = vf->px + (size_t)i * 4; unsigned a = p[3];
        q[0] = (uint8_t)((p[2] * a + 127) / 255); q[1] = (uint8_t)((p[1] * a + 127) / 255); q[2] = (uint8_t)((p[0] * a + 127) / 255); q[3] = (uint8_t)a;
    }
    bb3d_frame_free(&fr);
    {   uint32_t abi = out->abi, size = out->size;
        memset(out, 0, sizeof *out); out->abi = abi ? abi : 1; out->size = size; }
    out->width = w; out->height = h; out->pixel_format = BBF_PIX_BGRA8_PREMUL;
    out->planes[0] = vf->px; out->strides[0] = w * 4;
    out->time.timebase.num = 1; out->time.timebase.den = 1; out->duration.timebase.num = 1; out->duration.timebase.den = 1;
    out->retain = frame_retain; out->release = frame_release; out->producer = vf;
    vf->f = *out;
    /* C2: the backend this frame was really rendered with, and why the GPU was not used when it was asked for */
    s->rendered = 1;
    s->last_req_gpu = want_gpu; s->last_gpu = want_gpu && gr == 0;
    s->last_status = s->last_gpu || !want_gpu ? BBF_OK : (s->gpu_status != BBF_OK ? s->gpu_status : BBF_E_UNSUPPORTED);
    s->last_budget = s->gpu ? s->gpu_budget : 0;
    snprintf(s->last_why, sizeof s->last_why, "%s", s->last_gpu || !want_gpu ? "" : (s->gpu_why[0] ? s->gpu_why : "GPU frame not used for this view (CPU)"));
    pthread_mutex_lock(&g_mu); g_frames++; pthread_mutex_unlock(&g_mu);
    return BBF_OK;
}

static int v_pick(bbf_director_session *s, const char *view_json, int32_t x, int32_t y, char **out_json) {
    int obj; char buf[160];
    (void)view_json;                              /* picking refers to the last orbit frame rendered by this session */
    if (out_json) *out_json = NULL;
    if (!session_ok(s) || !out_json) return BBF_E_ARG;
    obj = dir_session_pick(s->ss, x, y);
    if (obj >= 0) {
        dir_buf b; dir_buf_init(&b);
        dir_buf_printf(&b, "{\"object_index\":%d,\"object_id\":", obj); dir_buf_jstr(&b, dir_session_scene(s->ss)->objects[obj].id); dir_buf_put(&b, "}");
        *out_json = dir_buf_take(&b);
    } else { snprintf(buf, sizeof buf, "{\"object_index\":-1,\"object_id\":null}"); *out_json = dupstr(buf); }
    return *out_json ? BBF_OK : BBF_E_INTERNAL;
}

static int v_edit(bbf_director_session *s, const char *edit_json, char **out_json) {
    bj_doc d; const char *op; int st = BBF_OK; char buf[160];
    if (out_json) *out_json = NULL;
    if (!session_ok(s) || !out_json || !edit_json) return BBF_E_ARG;
    if (parse(&d, edit_json) || !(op = jstr(&d, "op"))) { bj_free(&d); return BBF_E_FORMAT; }
    if (!strcmp(op, "move_object")) {
        const char *id = jstr(&d, "object_id"); double p[3], r[3]; int i = id ? dir_scene_find_object(dir_session_scene(s->ss), id) : -1;
        if (i < 0) st = BBF_E_NOT_FOUND;
        else if (jvec3(&d, "pos", p) || jvec3(&d, "rot", r) || dir_session_move_object(s->ss, i, p, r)) st = BBF_E_ARG;
    } else if (!strcmp(op, "set_shot_camera")) {
        const char *id = jstr(&d, "shot_id"); double p[3], t[3], fov;
        if (!id || dir_scene_find_shot(dir_session_scene(s->ss), id) < 0) st = BBF_E_NOT_FOUND;
        else if (jvec3(&d, "pos", p) || jvec3(&d, "target", t) || jnum(&d, "fov_deg", &fov) || dir_session_set_shot_camera(s->ss, id, p, t, fov)) st = BBF_E_ARG;
    } else if (!strcmp(op, "set_light")) {
        double idx, p[3], inten, cct; const bj_node *en = bj_get(&d, bj_root(&d), "enabled"); float fp[3];
        if (jnum(&d, "index", &idx) || idx != (double)(int)idx || jvec3(&d, "pos", p) || jnum(&d, "intensity", &inten) || jnum(&d, "color_temp_k", &cct) || !en || en->type != BJ_BOOL) st = BBF_E_ARG;
        else { fp[0] = (float)p[0]; fp[1] = (float)p[1]; fp[2] = (float)p[2];
               if (dir_session_light_set(s->ss, (int)idx, fp, (float)inten, (float)cct, en->boolean)) st = BBF_E_ARG; }
    } else st = BBF_E_UNSUPPORTED;
    if (st == BBF_OK) { snprintf(buf, sizeof buf, "{\"applied\":true,\"op\":\"%s\",\"dirty\":true}", op); *out_json = dupstr(buf); if (!*out_json) st = BBF_E_INTERNAL; }
    bj_free(&d);
    return st;
}

static int v_commit(bbf_director_session *s, const char *base_ref_json, char **out_scene_json) {
    bj_doc d; const char *sid; double rev; const dir_scene *sc;
    if (out_scene_json) *out_scene_json = NULL;
    if (!session_ok(s) || !out_scene_json || !base_ref_json) return BBF_E_ARG;
    if (parse(&d, base_ref_json) || !(sid = jstr(&d, "scene_id")) || jnum(&d, "revision", &rev) || rev != (double)(long long)rev) { bj_free(&d); return BBF_E_FORMAT; }
    sc = dir_session_scene(s->ss);
    if (strcmp(sid, sc->scene_id)) { bj_free(&d); return BBF_E_ARG; }
    if ((long long)rev != (long long)sc->revision) { bj_free(&d); return BBF_E_CONFLICT; }   /* stale base revision */
    bj_free(&d);
    *out_scene_json = dir_session_commit(s->ss);
    return *out_scene_json ? BBF_OK : BBF_E_INTERNAL;
}

static void v_free(void *p) { free(p); }

static int v_frame_info(bbf_director_session *s, char **out_json) {
    dir_buf b;
    if (out_json) *out_json = NULL;
    if (!session_ok(s) || !out_json) return BBF_E_ARG;
    if (!s->rendered) return BBF_E_STATE;   /* A1 / QA02-F2: no successful render() yet in this session, *out_json NULL */
    dir_buf_init(&b);
    dir_buf_printf(&b, "{\"backend\":\"%s\",\"requested\":\"%s\",\"status\":%d,\"budget_ms\":%d,\"reason\":", s->last_gpu ? "gpu" : "cpu",
                   s->last_req_gpu ? "gpu" : "cpu", s->last_status, s->last_budget);
    dir_buf_jstr(&b, s->last_why); dir_buf_put(&b, "}");
    *out_json = dir_buf_take(&b);
    return *out_json ? BBF_OK : BBF_E_INTERNAL;
}

static const bbf_director_view_v1 VIEW = {
    1, (uint32_t)sizeof(bbf_director_view_v1), v_open, v_render, v_pick, v_edit, v_commit, v_close, v_free, v_frame_info
};
const bbf_director_view_v1 *dir_view_v1(void) { return &VIEW; }
