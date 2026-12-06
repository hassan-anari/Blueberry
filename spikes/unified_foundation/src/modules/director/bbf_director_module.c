/* Director module (bbf_director.dll): adapter from the module ABI to the PR #6 Director 3D engine.
 *
 * Upgrade boundary: the engine stays PR #6's own binary (director_3d.dll, built unchanged from 1bb1044) behind its
 * own versioned table bb3d_api (BB3D_API_VERSION 1, symbol bb3d_get_api). This adapter loads it from the same
 * package and refuses any other table version, so a refined PR #6 revision can replace director_3d.dll inside the
 * package without touching the host, as long as it keeps bb3d_api v1 (or this adapter is updated with it). */
#include "bbf/bbf_module.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_core.h"
#include "director_3d_api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SCENES 8
struct bbf_director_scene { bb3d_scene *s; bb3d_world *w; char dir[1024]; };
struct bbf_module_inst {
    const bbf_host_api *host;
    void *lib; const bb3d_api *api;
    bbf_director_scene *open[MAX_SCENES]; int nopen;
    volatile int active;
    uint64_t frame_bytes;
};

static bbf_director_scene *scene_open(bbf_module_inst *m, const char *path, char *err, size_t el) {
    bbf_director_scene *d; bb3d_errors e; char *sl;
    if (m->nopen >= MAX_SCENES) { snprintf(err, el, "too many open scenes"); return NULL; }
    d = (bbf_director_scene *)calloc(1, sizeof *d);
    d->s = m->api->scene_new(); d->w = m->api->world_create();
    memset(&e, 0, sizeof e);
    if (m->api->scene_load(d->s, path, &e)) {
        snprintf(err, el, "invalid scene: %s", e.n ? e.msg[0] : "?");
        m->api->scene_free(d->s); m->api->world_destroy(d->w); free(d); return NULL;
    }
    bbf_strlcpy(d->dir, path, sizeof d->dir);
    sl = strrchr(d->dir, '/'); { char *s2 = strrchr(d->dir, '\\'); if (s2 > sl) sl = s2; } if (sl) *sl = 0;
    m->api->world_set_base_dir(d->w, d->dir);
    m->open[m->nopen++] = d;
    return d;
}
static void scene_close(bbf_module_inst *m, bbf_director_scene *d) {
    int i;
    if (!d) return;
    for (i = 0; i < m->nopen; i++) if (m->open[i] == d) { m->open[i] = m->open[--m->nopen]; break; }
    m->api->world_destroy(d->w); m->api->scene_free(d->s); free(d);
}
static int scene_save(bbf_module_inst *m, bbf_director_scene *d, const char *path, char *err, size_t el) {
    char tmp[1100]; bb3d_errors e; memset(&e, 0, sizeof e);
    if (m->api->scene_validate(d->s, &e)) { snprintf(err, el, "scene invalid: %s", e.n ? e.msg[0] : "?"); return -4; }
    snprintf(tmp, sizeof tmp, "%s.part", path);
    if (m->api->scene_save(d->s, tmp)) { snprintf(err, el, "write failed"); return -2; }
    return bbf_rename(tmp, path) ? -2 : 0;      /* atomic replace: the previous scene file survives a crash */
}
static char *summary(bbf_module_inst *m, bbf_director_scene *d) {
    char *b = (char *)malloc(8192); size_t u = 0; int i;
    u += (size_t)snprintf(b + u, 8192 - u, "{\"scene_id\":\"%s\",\"revision\":%d,\"title_en\":\"%s\",\"title_fa\":\"%s\",\"hash\":\"%016llx\",\"actors\":%d,\"objects\":%d,\"lights\":%d,\"cameras\":%d,\"shots\":[",
                          d->s->scene_id, d->s->revision, d->s->title.en, d->s->title.fa, (unsigned long long)m->api->scene_hash(d->s),
                          d->s->n_actors, d->s->n_objects, d->s->n_lights, d->s->n_cameras);
    for (i = 0; i < d->s->n_shots && u < 7800; i++) u += (size_t)snprintf(b + u, 8192 - u, "%s\"%s\"", i ? "," : "", d->s->shots[i].id);
    snprintf(b + u, 8192 - u, "]}");
    return b;
}
static int render_shot_rgba(bbf_module_inst *m, bbf_director_scene *d, int shot, float t, int long_px, uint8_t **rgba, int *w, int *h, char *err, size_t el) {
    bb3d_frame f; int rc;
    memset(&f, 0, sizeof f);
    if (shot < 0 || shot >= d->s->n_shots) { snprintf(err, el, "no shot %d", shot); return -1; }
    bbf_atomic_add(&m->active, 1);
    rc = m->api->render_shot(d->w, d->s, shot, t, long_px, 0, &f);
    if (!rc) {
        size_t n = (size_t)f.w * (size_t)f.h * 4;
        *rgba = (uint8_t *)malloc(n); memcpy(*rgba, f.rgba, n); *w = f.w; *h = f.h;
        m->frame_bytes = n;
    } else snprintf(err, el, "render failed (%d)", rc);
    m->api->frame_free(&f);
    bbf_atomic_add(&m->active, -1);
    return rc ? -99 : 0;
}
static int move_actor(bbf_module_inst *m, bbf_director_scene *d, int idx, float dx, float dy) {
    (void)m;
    if (idx < 0 || idx >= d->s->n_actors) return -1;
    d->s->actors[idx].pos[0] += dx; d->s->actors[idx].pos[1] += dy;
    d->s->revision++;
    return 0;
}
static uint64_t scene_hash(bbf_module_inst *m, bbf_director_scene *d) { return m->api->scene_hash(d->s); }
static const char *build_info(bbf_module_inst *m) { return m->api->build_info; }
static void free_mem(void *p) { free(p); }
static const bbf_director_v1 DIR = { 1, sizeof(bbf_director_v1), scene_open, scene_save, scene_close, summary, render_shot_rgba, move_actor, scene_hash, build_info, free_mem };

static int create(const bbf_host_api *host, const char *dir, bbf_module_inst **out, char *err, size_t el) {
    bbf_module_inst *m; char p[1200]; bb3d_get_api_fn get;
    if (!host || host->abi != BBF_MODULE_ABI) { snprintf(err, el, "host ABI mismatch"); return -7; }
    m = (bbf_module_inst *)calloc(1, sizeof *m);
    m->host = host;
#ifdef _WIN32
    bbf_path_join(p, sizeof p, dir, "director_3d.dll");
#else
    bbf_path_join(p, sizeof p, dir, "libdirector_3d.so");
#endif
    m->lib = bbf_dl_open(p, err, el);
    if (!m->lib) { free(m); return -19; }
    get = (bb3d_get_api_fn)bbf_dl_sym(m->lib, BB3D_GET_API_SYMBOL);
    m->api = get ? get() : NULL;
    if (!m->api || m->api->api_version != BB3D_API_VERSION) {
        snprintf(err, el, "director_3d engine table %s (adapter expects bb3d_api v%d)", m->api ? "has another version" : "missing", BB3D_API_VERSION);
        bbf_dl_close(m->lib); free(m); return -7;
    }
    *out = m;
    return 0;
}
static void destroy(bbf_module_inst *m) {
    while (m->nopen) scene_close(m, m->open[0]);
    bbf_dl_close(m->lib);
    free(m);
}
static const void *query(bbf_module_inst *m, const char *cap) { (void)m; return !strcmp(cap, BBF_CAP_DIRECTOR) ? &DIR : NULL; }
static int active_work(bbf_module_inst *m) { return bbf_atomic_get(&m->active); }
static void cancel_all(bbf_module_inst *m) { (void)m; }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) {
    r->open_handles = m->nopen; r->worker_threads = 0; r->bytes_reserved = m->frame_bytes;
    r->rendering = 0;   /* the engine renders on demand only (render-on-dirty); nothing runs while idle */
}
static const bbf_module_desc DESC = { BBF_MODULE_ABI, sizeof(bbf_module_desc), "director3d", "0.1.0", 1, 1,
    BBF_CAP_DIRECTOR, "", create, destroy, query, active_work, cancel_all, resources };
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &DESC : NULL; }
