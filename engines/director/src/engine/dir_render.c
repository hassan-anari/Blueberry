#include "dir_render.h"
#include "dir_assets.h"
#include "../core/bb3d_material.h"
#include "../core/bb3d_math.h"
#include "../core/bb3d_sys.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBIW_ASSERT(x) ((void)0)
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static void copy_id(char *dst, size_t cap, const char *src) { snprintf(dst, cap, "%s", src); }

static void default_rig(bb3d_scene *b) {
    float w = b->room.width, d = b->room.depth, h = b->room.height > 0 ? b->room.height : 3;
    struct { const char *id; bb3d_light_type t; bb3d_light_role r; float pos[3], tgt[3], inten, cct; } rig[DIR_RIG_LIGHTS] = {
        { "rig_key",  BB3D_LIGHT_SOFTBOX, BB3D_ROLE_KEY,  { -0.30f, -0.35f, 0.72f }, { 0, 0.10f, 0.40f }, 1.0f, 5600 },
        { "rig_fill", BB3D_LIGHT_PANEL,   BB3D_ROLE_FILL, {  0.32f, -0.30f, 0.60f }, { 0, 0.10f, 0.40f }, 0.45f, 5200 },
        { "rig_back", BB3D_LIGHT_SPOT,    BB3D_ROLE_BACK, {  0.10f,  0.40f, 0.85f }, { 0, 0.00f, 0.40f }, 0.55f, 4800 } };
    int i;
    for (i = 0; i < DIR_RIG_LIGHTS && b->n_lights < BB3D_MAX_LIGHTS; i++) {
        bb3d_light *l = &b->lights[b->n_lights++];
        memset(l, 0, sizeof *l);
        copy_id(l->id, sizeof l->id, rig[i].id);
        l->type = rig[i].t; l->role = rig[i].r;
        l->pos[0] = rig[i].pos[0] * w; l->pos[1] = rig[i].pos[1] * d; l->pos[2] = rig[i].pos[2] * h;
        l->target[0] = rig[i].tgt[0] * w; l->target[1] = rig[i].tgt[1] * d; l->target[2] = rig[i].tgt[2] * h;
        l->intensity = rig[i].inten; l->color_temp_k = rig[i].cct; l->size[0] = 0.6f; l->size[1] = 0.9f; l->cone_deg = 60;
        l->enabled = 1; l->show_fixture = 0;
    }
}

int dir_render_build(dir_render_ctx *rc, const dir_scene *s, const dir_resolution *r) {
    bb3d_scene *b; int i; char err[256];
    memset(rc, 0, sizeof *rc);
    if (s->n_objects > BB3D_MAX_OBJECTS || s->n_shots > BB3D_MAX_SHOTS || s->n_shots > BB3D_MAX_CAMERAS) return -1;
    b = (bb3d_scene *)malloc(sizeof *b);
    if (!b) return -1;
    bb3d_scene_init(b);
    copy_id(b->scene_id, sizeof b->scene_id, "scene");
    b->revision = (int)(s->revision > 2000000000 ? 2000000000 : s->revision);
    b->room.indoor = !strcmp(s->room_type, "indoor");
    b->room.width = (float)s->room_w; b->room.depth = (float)s->room_d; b->room.height = (float)s->room_h;
    b->room.certainty = !strcmp(s->room_certainty, "measured") ? BB3D_CERT_MEASURED : !strcmp(s->room_certainty, "estimated") ? BB3D_CERT_ESTIMATED : BB3D_CERT_UNKNOWN;
    b->room.wall_north = b->room.wall_south = b->room.wall_east = b->room.wall_west = b->room.indoor;
    if (!b->room.indoor) { b->room.floor_color[0] = 0.48f; b->room.floor_color[1] = 0.50f; b->room.floor_color[2] = 0.46f; }
    for (i = 0; i < s->n_objects; i++) {
        const dir_object *o = &s->objects[i]; bb3d_object *t = &b->objects[b->n_objects++]; int k;
        memset(t, 0, sizeof *t);
        copy_id(t->id, sizeof t->id, o->id);
        copy_id(t->asset, sizeof t->asset, r && r->ref ? r->ref[i] : o->asset);
        for (k = 0; k < 3; k++) { t->pos[k] = (float)o->pos[k]; t->scale[k] = (float)o->scale[k]; }
        t->rot[0] = (float)o->rot[2];   /* yaw   = about Z (up)      */
        t->rot[1] = (float)o->rot[0];   /* pitch = about X           */
        t->rot[2] = (float)o->rot[1];   /* roll  = about Y (forward) */
        if (o->has_color) { t->has_color = 1; for (k = 0; k < 3; k++) t->color[k] = (float)o->color[k]; }
        if (r && r->kind && r->kind[i] == DIR_ASSET_PLACEHOLDER) {
            /* missing asset: a marked 0.4 m block at the object's place, never silently dropped */
            t->has_color = 1; t->color[0] = 0.95f; t->color[1] = 0.20f; t->color[2] = 0.75f;
            for (k = 0; k < 3; k++) t->scale[k] = 0.4f * (float)o->scale[k];
        }
    }
    for (i = 0; i < s->n_shots; i++) {
        const dir_shot *sh = &s->shots[i]; bb3d_camera *c = &b->cameras[b->n_cameras++]; bb3d_shot *t = &b->shots[b->n_shots++]; int k;
        memset(c, 0, sizeof *c); memset(t, 0, sizeof *t);
        snprintf(c->id, sizeof c->id, "c_%.40s", sh->id);
        for (k = 0; k < 3; k++) { c->pos[k] = (float)sh->cam_pos[k]; c->target[k] = (float)sh->cam_target[k]; }
        c->fov_v_deg = (float)sh->fov_deg; c->aspect_w = 16; c->aspect_h = 9;
        copy_id(t->id, sizeof t->id, sh->id);
        copy_id(t->camera, sizeof t->camera, c->id);
        t->framing = BB3D_FRAMING_CUSTOM; t->move.type = BB3D_MOVE_STATIC;
        t->duration_s = sh->has_duration ? (float)(sh->duration_us / 1e6) : 0;
    }
    default_rig(b);
    rc->bs = b;
    if (!(rc->world = bb3d_world_create())) { dir_render_free(rc); return -1; }
    if (r) for (i = 0; i < r->n_pack_dirs; i++) {
        err[0] = 0;
        if (!rc->lib) { rc->lib = bb3d_matlib_load(r->pack_dirs[i], err, sizeof err); }
        else if (bb3d_matlib_add_pack(rc->lib, r->pack_dirs[i], err, sizeof err)) { /* pack unusable: placeholders/flat colours remain */ }
        if (err[0]) snprintf(rc->lib_msg, sizeof rc->lib_msg, "%s", err);
    }
    bb3d_world_set_materials(rc->world, rc->lib);
    return 0;
}
void dir_render_free(dir_render_ctx *rc) {
    if (rc->world) bb3d_world_destroy(rc->world);
    if (rc->lib) bb3d_matlib_free(rc->lib);
    free(rc->bs);
    memset(rc, 0, sizeof *rc);
}

static void shot_state(const dir_scene *s, int i, int w, int h, bb3d_cam_state *cs) {
    int k;
    memset(cs, 0, sizeof *cs);
    for (k = 0; k < 3; k++) { cs->pos[k] = (float)s->shots[i].cam_pos[k]; cs->target[k] = (float)s->shots[i].cam_target[k]; }
    cs->fov_v_deg = (float)s->shots[i].fov_deg; cs->aspect = (float)w / (float)h; cs->roll = 0;
}

int dir_render_shot(dir_render_ctx *rc, const dir_scene *s, int shot_index, int w, int h, int quality,
                    volatile int *ca, volatile int *cb, bb3d_frame *out) {
    return dir_render_shot_deadline(rc, s, shot_index, w, h, quality, ca, cb, 0, out);
}
int dir_render_shot_deadline(dir_render_ctx *rc, const dir_scene *s, int shot_index, int w, int h, int quality,
                             volatile int *ca, volatile int *cb, double deadline_abs_ms, bb3d_frame *out) {
    bb3d_render_opts o; bb3d_cam_state cs; int r;
#define DIR_DEADLINE_PASSED() (deadline_abs_ms > 0 && bb3d_now_ms() > deadline_abs_ms)
    if (!rc->bs || shot_index < 0 || shot_index >= s->n_shots || w < 1 || h < 1) return -1;
    if (!out->rgba || out->w != w || out->h != h) { bb3d_frame_free(out); if (bb3d_frame_alloc(out, w, h)) return -1; }
    if ((ca && *ca) || (cb && *cb)) return 1;
    if (DIR_DEADLINE_PASSED()) return 2;
    bb3d_world_sync(rc->world, rc->bs, shot_index, 0, NULL);
    if ((ca && *ca) || (cb && *cb)) return 1;
    if (DIR_DEADLINE_PASSED()) return 2;
    shot_state(s, shot_index, w, h, &cs);
    memset(&o, 0, sizeof o);
    bb3d_view_shot(&o.view, &cs);
    o.flags = BB3D_DRAW_SHOT | (quality ? BB3D_DRAW_QUALITY : 0); o.shot = shot_index; o.time_s = 0; o.exclude_camera = shot_index;
    bb3d_world_set_cancel_flags(rc->world, ca, cb);
    bb3d_world_set_deadline(rc->world, deadline_abs_ms);
    bb3d_render(rc->world, rc->bs, &o, out);
    bb3d_world_set_cancel_flags(rc->world, NULL, NULL);
    bb3d_world_set_deadline(rc->world, 0);
    r = !bb3d_world_render_cancelled(rc->world) ? 0 : bb3d_world_render_timed_out(rc->world) ? 2 : 1;
    return r;
#undef DIR_DEADLINE_PASSED
}

typedef struct { unsigned char *p; size_t n, cap; int failed; } membuf;
static void mem_write(void *ctx, void *data, int size) {
    membuf *m = (membuf *)ctx;
    if (m->failed || size <= 0) return;
    if (m->n + (size_t)size > m->cap) {
        size_t nc = m->cap ? m->cap * 2 : 65536; unsigned char *np;
        while (nc < m->n + (size_t)size) nc *= 2;
        if (!(np = (unsigned char *)realloc(m->p, nc))) { m->failed = 1; return; }
        m->p = np; m->cap = nc;
    }
    memcpy(m->p + m->n, data, (size_t)size); m->n += (size_t)size;
}
int dir_png_encode(const bb3d_frame *f, unsigned char **png, size_t *len) {
    membuf m; memset(&m, 0, sizeof m);
    if (!stbi_write_png_to_func(mem_write, &m, f->w, f->h, 4, f->rgba, f->w * 4) || m.failed) { free(m.p); return -1; }
    *png = m.p; *len = m.n;
    return 0;
}

/* ------------------------------------------------------------------ session */
struct dir_session {
    const dir_catalog *cat;
    dir_leases *ls;                /* PH05-M-ADOPT01: session-owned verified asset leases (released by close) */
    dir_scene scene; dir_resolution res; dir_render_ctx rc;
    float yaw, pitch, dist;
    bb3d_view last_view; int last_w, last_h; uint32_t *last_ids; size_t ids_cap;
    float light_saved[DIR_RIG_LIGHTS][6]; int light_enabled[DIR_RIG_LIGHTS]; int light_edits;
    dir_session_stats st;
};

static int session_rebuild(dir_session *ss) {
    int i, rig0;
    /* keep light edits across rebuilds (object/camera edits rebuild the derived scene) */
    if (ss->rc.bs) {
        rig0 = ss->rc.bs->n_lights - DIR_RIG_LIGHTS;
        for (i = 0; i < DIR_RIG_LIGHTS && rig0 >= 0; i++) {
            const bb3d_light *l = &ss->rc.bs->lights[rig0 + i];
            ss->light_saved[i][0] = l->pos[0]; ss->light_saved[i][1] = l->pos[1]; ss->light_saved[i][2] = l->pos[2];
            ss->light_saved[i][3] = l->intensity; ss->light_saved[i][4] = l->color_temp_k; ss->light_enabled[i] = l->enabled;
        }
    }
    dir_render_free(&ss->rc);
    dir_resolution_free(&ss->res);
    if (dir_catalog_resolve(ss->cat, &ss->scene, &ss->res)) return -1;
    if (dir_render_build(&ss->rc, &ss->scene, &ss->res)) return -1;
    if (ss->light_edits) {
        rig0 = ss->rc.bs->n_lights - DIR_RIG_LIGHTS;
        for (i = 0; i < DIR_RIG_LIGHTS; i++) {
            bb3d_light *l = &ss->rc.bs->lights[rig0 + i];
            l->pos[0] = ss->light_saved[i][0]; l->pos[1] = ss->light_saved[i][1]; l->pos[2] = ss->light_saved[i][2];
            l->intensity = ss->light_saved[i][3]; l->color_temp_k = ss->light_saved[i][4]; l->enabled = ss->light_enabled[i];
        }
    }
    ss->st.rebuilds++;
    return 0;
}

dir_session *dir_session_open(const dir_catalog *cat, const char *json, size_t len, dir_issues *is) {
    dir_session *ss = (dir_session *)calloc(1, sizeof *ss);
    if (!ss) return NULL;
    ss->cat = cat; ss->yaw = 35; ss->pitch = 32; ss->dist = 0;
    if (dir_scene_parse(&ss->scene, json, len, is) != 0) { dir_session_close(ss); return NULL; }
    if (session_rebuild(ss)) { dir_session_close(ss); return NULL; }
    return ss;
}
void dir_session_close(dir_session *ss) {
    if (!ss) return;
    dir_render_free(&ss->rc); dir_resolution_free(&ss->res); dir_scene_free(&ss->scene); free(ss->last_ids);
    dir_leases_release(ss->ls);    /* after the renderer that read through the mounts is gone */
    free(ss);
}
dir_session *dir_session_open_src(const struct dir_asset_src *src, const char *json, size_t len, dir_issues *is, int *status, char *msg, size_t mc) {
    dir_session *ss = (dir_session *)calloc(1, sizeof *ss); dir_resolution r; int st;
    if (status) *status = BBF_E_INTERNAL;
    if (msg && mc) msg[0] = 0;
    if (!ss) return NULL;
    ss->yaw = 35; ss->pitch = 32; ss->dist = 0;
    if (dir_scene_parse(&ss->scene, json, len, is) != 0) { if (status) *status = BBF_E_FORMAT; dir_session_close(ss); return NULL; }
    if ((st = dir_leases_resolve(src, &ss->scene, &ss->ls, &r, msg, mc)) != BBF_OK) { if (status) *status = st; dir_session_close(ss); return NULL; }
    st = dir_leases_pin_status(ss->ls, &r, msg, mc);      /* OD-9: a pinned pack that is missing or different fails */
    dir_resolution_free(&r);
    if (st != BBF_OK) { if (status) *status = st; dir_session_close(ss); return NULL; }
    ss->cat = dir_leases_catalog(ss->ls);
    if (session_rebuild(ss)) { if (status) *status = BBF_E_INTERNAL; dir_session_close(ss); return NULL; }
    if ((st = dir_leases_read_status(ss->ls, msg, mc)) != BBF_OK) { if (status) *status = st; dir_session_close(ss); return NULL; }
    if (status) *status = BBF_OK;
    return ss;
}
int dir_session_lease_count(const dir_session *ss) { return ss ? dir_leases_count(ss->ls) : 0; }
int dir_session_read_status(const dir_session *ss) { return ss ? dir_leases_read_status(ss->ls, NULL, 0) : BBF_OK; }
const dir_scene *dir_session_scene(const dir_session *ss) { return &ss->scene; }
const dir_resolution *dir_session_resolution(const dir_session *ss) { return &ss->res; }
dir_render_ctx *dir_session_render_ctx(dir_session *ss) { return &ss->rc; }
void dir_session_set_orbit(dir_session *ss, float yaw, float pitch, float dist) { ss->yaw = yaw; ss->pitch = pitch; ss->dist = dist; }

void dir_session_orbit_view(dir_session *ss, int w, int h, bb3d_render_opts *o) {
    float ext = (float)(ss->scene.room_w > ss->scene.room_d ? ss->scene.room_w : ss->scene.room_d);
    float dist = ss->dist > 0 ? ss->dist : ext * 1.35f + 2.0f;
    memset(o, 0, sizeof *o);
    bb3d_view_orbit(&o->view, v3make(0, 0, (float)ss->scene.room_h * 0.35f), ss->yaw, ss->pitch, dist, 50, (float)w / (float)h);
    o->flags = BB3D_DRAW_GRID | BB3D_DRAW_SHADOWS | BB3D_DRAW_FIXTURES; o->shot = -1; o->exclude_camera = -1;
}

int dir_session_render_viewport(dir_session *ss, int w, int h, bb3d_frame *out, double *ms) {
    bb3d_render_opts o; double t0 = bb3d_now_ms();
    if (w < 16 || h < 16) return -1;
    if (!out->rgba || out->w != w || out->h != h) { bb3d_frame_free(out); if (bb3d_frame_alloc(out, w, h)) return -1; }
    bb3d_world_sync(ss->rc.world, ss->rc.bs, -1, 0, NULL); ss->st.syncs++;
    dir_session_orbit_view(ss, w, h, &o);
    bb3d_render(ss->rc.world, ss->rc.bs, &o, out);
    ss->last_view = o.view; ss->last_w = w; ss->last_h = h;
    if (ss->ids_cap < (size_t)w * (size_t)h) {
        free(ss->last_ids); ss->last_ids = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)w * (size_t)h);
        ss->ids_cap = ss->last_ids ? (size_t)w * (size_t)h : 0;
    }
    if (ss->last_ids) memcpy(ss->last_ids, out->ids, sizeof(uint32_t) * (size_t)w * (size_t)h);
    ss->st.renders++; ss->st.last_ms = bb3d_now_ms() - t0; ss->st.frame_bytes = (size_t)w * h * 9;
    if (ms) *ms = ss->st.last_ms;
    return 0;
}
int dir_session_render_preview(dir_session *ss, const char *shot_id, int w, int h, int quality, bb3d_frame *out, double *ms) {
    int i = dir_scene_find_shot(&ss->scene, shot_id), rc; double t0 = bb3d_now_ms();
    if (i < 0) return -1;
    rc = dir_render_shot(&ss->rc, &ss->scene, i, w, h, quality, NULL, NULL, out);
    ss->st.renders++; ss->st.syncs++; ss->st.last_ms = bb3d_now_ms() - t0;
    if (ms) *ms = ss->st.last_ms;
    return rc;
}
int dir_session_pick(dir_session *ss, int x, int y) {
    uint32_t e;
    if (!ss->last_ids || x < 0 || y < 0 || x >= ss->last_w || y >= ss->last_h) return -1;
    e = ss->last_ids[(size_t)y * ss->last_w + x];
    if (e == 0) return -1;
    e -= 1;                                   /* the rasteriser stores entity + 1 (0 = nothing) */
    if (BB3D_ENTITY_KIND(e) != BB3D_KIND_OBJECT) return -1;
    return BB3D_ENTITY_INDEX(e) < ss->scene.n_objects ? BB3D_ENTITY_INDEX(e) : -1;
}
int dir_session_object_screen_center(dir_session *ss, int obj, int w, int h, int *x, int *y) {
    bb3d_render_opts o; float box[4];
    dir_session_orbit_view(ss, w, h, &o);
    bb3d_world_sync(ss->rc.world, ss->rc.bs, -1, 0, NULL);
    if (bb3d_entity_screen_box(ss->rc.world, &o.view, w, h, BB3D_ENTITY(BB3D_KIND_OBJECT, obj), box) < 0) return -1;
    *x = (int)((box[0] + box[2]) * 0.5f); *y = (int)((box[1] + box[3]) * 0.5f);
    /* thin geometry (stands, legs): use the visible pixel of this object nearest the box centre in the last viewport */
    if (ss->last_ids && ss->last_w == w && ss->last_h == h) {
        uint32_t want = BB3D_ENTITY(BB3D_KIND_OBJECT, obj) + 1; int bx, by, best = -1; long bd = 0;
        int x0 = (int)box[0] < 0 ? 0 : (int)box[0], y0 = (int)box[1] < 0 ? 0 : (int)box[1], x1 = (int)box[2] >= w ? w - 1 : (int)box[2], y1 = (int)box[3] >= h ? h - 1 : (int)box[3];
        for (by = y0; by <= y1; by++) for (bx = x0; bx <= x1; bx++) if (ss->last_ids[(size_t)by * w + bx] == want) {
            long d = (long)(bx - *x) * (bx - *x) + (long)(by - *y) * (by - *y);
            if (best < 0 || d < bd) { best = by * w + bx; bd = d; }
        }
        if (best < 0) return -1;              /* fully occluded */
        *x = best % w; *y = best / w;
    }
    return 0;
}
static int finite3(const double v[3]) { return v[0] == v[0] && v[1] == v[1] && v[2] == v[2] && fabs(v[0]) < 1e6 && fabs(v[1]) < 1e6 && fabs(v[2]) < 1e6; }
int dir_session_move_object(dir_session *ss, int obj, const double pos[3], const double rot[3]) {
    if (obj < 0 || obj >= ss->scene.n_objects || !finite3(pos) || !finite3(rot)) return -1;
    memcpy(ss->scene.objects[obj].pos, pos, sizeof(double) * 3);
    memcpy(ss->scene.objects[obj].rot, rot, sizeof(double) * 3);
    {   /* incremental: only the moved instance's transform changes; geometry stays cached by content key */
        bb3d_object *t = &ss->rc.bs->objects[obj]; int k;
        for (k = 0; k < 3; k++) t->pos[k] = (float)pos[k];
        t->rot[0] = (float)rot[2]; t->rot[1] = (float)rot[0]; t->rot[2] = (float)rot[1];
    }
    return 0;
}
int dir_session_set_shot_camera(dir_session *ss, const char *shot_id, const double pos[3], const double target[3], double fov) {
    int i = dir_scene_find_shot(&ss->scene, shot_id), k; double dx, dy, dz;
    if (i < 0 || !finite3(pos) || !finite3(target) || !(fov > 1 && fov < 179)) return -1;
    dx = target[0] - pos[0]; dy = target[1] - pos[1]; dz = target[2] - pos[2];
    if (dx * dx + dy * dy + dz * dz < 1e-8) return -1;
    memcpy(ss->scene.shots[i].cam_pos, pos, sizeof(double) * 3); memcpy(ss->scene.shots[i].cam_target, target, sizeof(double) * 3);
    ss->scene.shots[i].fov_deg = fov;
    for (k = 0; k < 3; k++) { ss->rc.bs->cameras[i].pos[k] = (float)pos[k]; ss->rc.bs->cameras[i].target[k] = (float)target[k]; }
    ss->rc.bs->cameras[i].fov_v_deg = (float)fov;
    return 0;
}
int dir_session_light_get(const dir_session *ss, int i, float pos[3], float *inten, float *cct, int *en) {
    const bb3d_light *l; int rig0 = ss->rc.bs->n_lights - DIR_RIG_LIGHTS;
    if (i < 0 || i >= DIR_RIG_LIGHTS || rig0 < 0) return -1;
    l = &ss->rc.bs->lights[rig0 + i];
    if (pos) memcpy(pos, l->pos, sizeof(float) * 3);
    if (inten) *inten = l->intensity;
    if (cct) *cct = l->color_temp_k;
    if (en) *en = l->enabled;
    return 0;
}
int dir_session_light_set(dir_session *ss, int i, const float pos[3], float inten, float cct, int en) {
    bb3d_light *l; int rig0 = ss->rc.bs->n_lights - DIR_RIG_LIGHTS;
    if (i < 0 || i >= DIR_RIG_LIGHTS || rig0 < 0 || !(inten >= 0 && inten <= 10) || !(cct >= 1800 && cct <= 12000)) return -1;
    l = &ss->rc.bs->lights[rig0 + i];
    memcpy(l->pos, pos, sizeof(float) * 3); l->intensity = inten; l->color_temp_k = cct; l->enabled = en ? 1 : 0;
    ss->light_edits = 1;
    return 0;
}
char *dir_session_commit(dir_session *ss) {
    ss->scene.has_parent = 1; ss->scene.parent_revision = ss->scene.revision; ss->scene.revision++;
    snprintf(ss->scene.provenance, sizeof ss->scene.provenance, "%s", "user");
    return dir_scene_to_json(&ss->scene);
}
void dir_session_get_stats(const dir_session *ss, dir_session_stats *st) { *st = ss->st; }
