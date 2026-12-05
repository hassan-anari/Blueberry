#include "bb3d_render.h"
#include "bb3d_assets.h"
#include "bb3d_glb.h"
#include "bb3d_sys.h"
#include "bb3d_font6x11.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ------------------------------------------------------------------ frame */
int bb3d_frame_alloc(bb3d_frame *f, int w, int h) {
    memset(f, 0, sizeof *f);
    if (w < 1 || h < 1 || w > 8192 || h > 8192) return -1;
    f->w = w; f->h = h;
    f->rgba = (uint8_t *)malloc((size_t)w * h * 4);
    f->depth = (float *)malloc((size_t)w * h * sizeof(float));
    f->ids = (uint32_t *)malloc((size_t)w * h * sizeof(uint32_t));
    if (!f->rgba || !f->depth || !f->ids) { bb3d_frame_free(f); return -1; }
    return 0;
}
void bb3d_frame_free(bb3d_frame *f) { free(f->rgba); free(f->depth); free(f->ids); memset(f, 0, sizeof *f); }

/* ------------------------------------------------------------------ views */
void bb3d_view_orbit(bb3d_view *v, v3 target, float yaw, float pitch, float dist, float fov_v, float aspect) {
    float cp = cosf(BB3D_DEG2RAD(pitch)), sp = sinf(BB3D_DEG2RAD(pitch));
    v3 eye = v3add(target, v3make(dist * cp * sinf(BB3D_DEG2RAD(yaw)), -dist * cp * cosf(BB3D_DEG2RAD(yaw)), dist * sp));
    v->eye = eye; v->ortho = 0;
    v->view = m4lookat(eye, target, 0);
    v->proj = m4perspective(fov_v, aspect, 0.05f, 300.0f);
}
void bb3d_view_top(bb3d_view *v, v3 c, float extent, float aspect) {
    float hh = extent * 0.5f, hw = hh * aspect;
    v3 eye = v3make(c.x, c.y, 60.0f);
    if (aspect < 1) { hw = extent * 0.5f; hh = hw / aspect; }
    v->eye = eye; v->ortho = 1;
    v->view = m4lookat(eye, v3make(c.x, c.y, 0), 0);
    v->proj = m4ortho(-hw, hw, -hh, hh, 1.0f, 120.0f);
}
void bb3d_view_iso(bb3d_view *v, v3 c, float extent, float aspect) {
    float hh = extent * 0.5f, hw = hh * aspect;
    v3 dir = v3norm(v3make(1, -1, 0.8165f)); /* classic isometric: 35.26 deg elevation, 45 deg azimuth */
    v3 eye = v3add(c, v3scale(dir, 60.0f));
    v->eye = eye; v->ortho = 1;
    v->view = m4lookat(eye, c, 0);
    v->proj = m4ortho(-hw, hw, -hh, hh, 1.0f, 160.0f);
}
void bb3d_view_shot(bb3d_view *v, const bb3d_cam_state *c) {
    v3 eye = v3make(c->pos[0], c->pos[1], c->pos[2]);
    v->eye = eye; v->ortho = 0;
    v->view = m4lookat(eye, v3make(c->target[0], c->target[1], c->target[2]), c->roll);
    v->proj = m4perspective(c->fov_v_deg, c->aspect, 0.05f, 300.0f);
}
int bb3d_project(const bb3d_view *v, int w, int h, v3 p, float *sx, float *sy) {
    float c[4]; m4 vp = m4mul(v->proj, v->view);
    m4xform4(vp, p, c);
    if (c[3] <= 1e-5f) return -1;
    *sx = (c[0] / c[3] * 0.5f + 0.5f) * (float)w;
    *sy = (1.0f - (c[1] / c[3] * 0.5f + 0.5f)) * (float)h;
    return 0;
}
static int m4invert(m4 a, m4 *out) {
    float *m = a.m, inv[16], det; int i;
    inv[0] = m[5]*m[10]*m[15]-m[5]*m[11]*m[14]-m[9]*m[6]*m[15]+m[9]*m[7]*m[14]+m[13]*m[6]*m[11]-m[13]*m[7]*m[10];
    inv[4] = -m[4]*m[10]*m[15]+m[4]*m[11]*m[14]+m[8]*m[6]*m[15]-m[8]*m[7]*m[14]-m[12]*m[6]*m[11]+m[12]*m[7]*m[10];
    inv[8] = m[4]*m[9]*m[15]-m[4]*m[11]*m[13]-m[8]*m[5]*m[15]+m[8]*m[7]*m[13]+m[12]*m[5]*m[11]-m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14]+m[4]*m[10]*m[13]+m[8]*m[5]*m[14]-m[8]*m[6]*m[13]-m[12]*m[5]*m[10]+m[12]*m[6]*m[9];
    inv[1] = -m[1]*m[10]*m[15]+m[1]*m[11]*m[14]+m[9]*m[2]*m[15]-m[9]*m[3]*m[14]-m[13]*m[2]*m[11]+m[13]*m[3]*m[10];
    inv[5] = m[0]*m[10]*m[15]-m[0]*m[11]*m[14]-m[8]*m[2]*m[15]+m[8]*m[3]*m[14]+m[12]*m[2]*m[11]-m[12]*m[3]*m[10];
    inv[9] = -m[0]*m[9]*m[15]+m[0]*m[11]*m[13]+m[8]*m[1]*m[15]-m[8]*m[3]*m[13]-m[12]*m[1]*m[11]+m[12]*m[3]*m[9];
    inv[13] = m[0]*m[9]*m[14]-m[0]*m[10]*m[13]-m[8]*m[1]*m[14]+m[8]*m[2]*m[13]+m[12]*m[1]*m[10]-m[12]*m[2]*m[9];
    inv[2] = m[1]*m[6]*m[15]-m[1]*m[7]*m[14]-m[5]*m[2]*m[15]+m[5]*m[3]*m[14]+m[13]*m[2]*m[7]-m[13]*m[3]*m[6];
    inv[6] = -m[0]*m[6]*m[15]+m[0]*m[7]*m[14]+m[4]*m[2]*m[15]-m[4]*m[3]*m[14]-m[12]*m[2]*m[7]+m[12]*m[3]*m[6];
    inv[10] = m[0]*m[5]*m[15]-m[0]*m[7]*m[13]-m[4]*m[1]*m[15]+m[4]*m[3]*m[13]+m[12]*m[1]*m[7]-m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14]+m[0]*m[6]*m[13]+m[4]*m[1]*m[14]-m[4]*m[2]*m[13]-m[12]*m[1]*m[6]+m[12]*m[2]*m[5];
    inv[3] = -m[1]*m[6]*m[11]+m[1]*m[7]*m[10]+m[5]*m[2]*m[11]-m[5]*m[3]*m[10]-m[9]*m[2]*m[7]+m[9]*m[3]*m[6];
    inv[7] = m[0]*m[6]*m[11]-m[0]*m[7]*m[10]-m[4]*m[2]*m[11]+m[4]*m[3]*m[10]+m[8]*m[2]*m[7]-m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11]+m[0]*m[7]*m[9]+m[4]*m[1]*m[11]-m[4]*m[3]*m[9]-m[8]*m[1]*m[7]+m[8]*m[3]*m[5];
    inv[15] = m[0]*m[5]*m[10]-m[0]*m[6]*m[9]-m[4]*m[1]*m[10]+m[4]*m[2]*m[9]+m[8]*m[1]*m[6]-m[8]*m[2]*m[5];
    det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (fabsf(det) < 1e-12f) return -1;
    for (i = 0; i < 16; i++) out->m[i] = inv[i] / det;
    return 0;
}
void bb3d_unproject_ray(const bb3d_view *v, int w, int h, float sx, float sy, v3 *o, v3 *d) {
    m4 inv; float nx = sx / (float)w * 2 - 1, ny = 1 - sy / (float)h * 2, a[4], b[4];
    if (m4invert(m4mul(v->proj, v->view), &inv)) { *o = v->eye; *d = v3make(0, 0, -1); return; }
    m4xform4(inv, v3make(nx, ny, -1), a); m4xform4(inv, v3make(nx, ny, 1), b);
    {
        v3 p0 = v3make(a[0] / a[3], a[1] / a[3], a[2] / a[3]), p1 = v3make(b[0] / b[3], b[1] / b[3], b[2] / b[3]);
        *o = p0; *d = v3norm(v3sub(p1, p0));
    }
}

/* ------------------------------------------------------------------ world / geometry cache */
typedef struct { uint64_t key; bb3d_mesh mesh; int gen; } cache_entry;
enum { INST_CULL_BACK = 1, INST_NO_SHADOW = 2, INST_FIXTURE = 4, INST_CAMERA = 8 };
typedef struct { int ce; m4 xf; uint32_t entity; int flags; int light; int camera; } instance;
struct bb3d_world {
    cache_entry *cache; int n_cache, cap_cache;
    instance *inst; int n_inst, cap_inst;
    int gen;
    char base_dir[512];
    v3 *scratch; int cap_scratch;
    float *smap; int smap_size;
    bb3d_world_stats last;
    int cancel_after;
    uint64_t state_hash, smap_key;
    float *glc; uint8_t *gsh, *gflag; size_t gcap;
};
bb3d_world *bb3d_world_create(void) { bb3d_world *w = (bb3d_world *)calloc(1, sizeof *w); if (w) w->cancel_after = -1; return w; }
void bb3d_world_set_cancel_after(bb3d_world *w, int n) { w->cancel_after = n; }
int bb3d_world_tick_cancel(bb3d_world *w) { if (w->cancel_after < 0) return 0; if (w->cancel_after == 0) return 1; w->cancel_after--; return 0; }
void bb3d_world_release(bb3d_world *w) {
    int i;
    for (i = 0; i < w->n_cache; i++) bb3d_mesh_free(&w->cache[i].mesh);
    free(w->cache); w->cache = NULL; w->n_cache = w->cap_cache = 0;
    free(w->inst); w->inst = NULL; w->n_inst = w->cap_inst = 0;
    free(w->scratch); w->scratch = NULL; w->cap_scratch = 0;
    free(w->smap); w->smap = NULL; w->smap_size = 0; w->smap_key = 0;
    free(w->glc); free(w->gsh); free(w->gflag); w->glc = NULL; w->gsh = w->gflag = NULL; w->gcap = 0;
}
void bb3d_world_destroy(bb3d_world *w) { if (!w) return; bb3d_world_release(w); free(w); }
void bb3d_world_set_base_dir(bb3d_world *w, const char *dir) { snprintf(w->base_dir, sizeof w->base_dir, "%s", dir ? dir : ""); }

static int cache_get(bb3d_world *w, uint64_t key, int *created) {
    int i;
    for (i = 0; i < w->n_cache; i++) if (w->cache[i].key == key) { w->cache[i].gen = w->gen; *created = 0; return i; }
    if (w->n_cache == w->cap_cache) {
        int nc = w->cap_cache ? w->cap_cache * 2 : 64; cache_entry *n = (cache_entry *)realloc(w->cache, (size_t)nc * sizeof *n);
        if (!n) return -1;
        w->cache = n; w->cap_cache = nc;
    }
    w->cache[w->n_cache].key = key; w->cache[w->n_cache].gen = w->gen; bb3d_mesh_init(&w->cache[w->n_cache].mesh);
    *created = 1;
    return w->n_cache++;
}
static void add_inst(bb3d_world *w, int ce, m4 xf, uint32_t entity, int flags, int light, int camera) {
    if (ce < 0) return;
    if (w->n_inst == w->cap_inst) {
        int nc = w->cap_inst ? w->cap_inst * 2 : 128; instance *n = (instance *)realloc(w->inst, (size_t)nc * sizeof *n);
        if (!n) return;
        w->inst = n; w->cap_inst = nc;
    }
    w->inst[w->n_inst].ce = ce; w->inst[w->n_inst].xf = xf; w->inst[w->n_inst].entity = entity;
    w->inst[w->n_inst].flags = flags; w->inst[w->n_inst].light = light; w->inst[w->n_inst].camera = camera;
    w->n_inst++;
}
static uint64_t key_str(const char *tag, const char *s, uint64_t h) { h = bb3d_fnv1a(tag, strlen(tag), h); return bb3d_fnv1a(s, strlen(s), h); }
static uint64_t key_f(float f, uint64_t h) { long q = (long)floorf(f * 1000.0f + 0.5f); return bb3d_fnv1a(&q, sizeof q, h); }
static m4 orient_to(v3 pos, v3 target) {
    v3 d = v3norm(v3sub(target, pos));
    float yaw = BB3D_RAD2DEG(atan2f(-d.x, d.y)), pitch = BB3D_RAD2DEG(asinf(bb3d_clampf(d.z, -1, 1)));
    return m4trs(pos, v3make(yaw, pitch, 0), v3make(1, 1, 1));
}
static const float ROOM_FLOOR_OUT[3] = {0.47f, 0.55f, 0.40f};
static void build_room(const bb3d_scene *s, bb3d_mesh *floor, bb3d_mesh *walls) {
    float hw = s->room.width * 0.5f, hd = s->room.depth * 0.5f, h = s->room.height; m4 I = m4identity();
    const float *fc = s->room.indoor ? s->room.floor_color : s->room.floor_color;
    bb3d_quad(floor, I, v3make(-hw, -hd, 0), v3make(hw, -hd, 0), v3make(hw, hd, 0), v3make(-hw, hd, 0), fc, 0);
    if (!s->room.indoor) return;
    /* wall quads wound so their normal points into the room */
    if (s->room.wall_north) bb3d_quad(walls, I, v3make(-hw, hd, 0), v3make(hw, hd, 0), v3make(hw, hd, h), v3make(-hw, hd, h), s->room.wall_color, 0);
    if (s->room.wall_south) bb3d_quad(walls, I, v3make(hw, -hd, 0), v3make(-hw, -hd, 0), v3make(-hw, -hd, h), v3make(hw, -hd, h), s->room.wall_color, 0);
    if (s->room.wall_east) bb3d_quad(walls, I, v3make(hw, hd, 0), v3make(hw, -hd, 0), v3make(hw, -hd, h), v3make(hw, hd, h), s->room.wall_color, 0);
    if (s->room.wall_west) bb3d_quad(walls, I, v3make(-hw, -hd, 0), v3make(-hw, hd, 0), v3make(-hw, hd, h), v3make(-hw, -hd, h), s->room.wall_color, 0);
}
int bb3d_world_sync(bb3d_world *w, const bb3d_scene *s, int shot, float t, bb3d_world_stats *st) {
    int i, ce = -1, created = 0, gen_count = 0, reuse = 0, evicted = 0, tris = 0;
    const bb3d_shot *sh = shot >= 0 && shot < s->n_shots ? &s->shots[shot] : NULL;
    uint64_t k;
    w->gen++; w->n_inst = 0;
#define GET(key) (ce = cache_get(w, (key), &created), (created ? gen_count++ : reuse++), ce)
    /* room: floor and walls */
    k = bb3d_fnv1a(&s->room, sizeof s->room, bb3d_fnv1a("room", 4, 0));
    if (GET(k) >= 0 && created) { bb3d_mesh tmpw; bb3d_mesh_init(&tmpw); build_room(s, &w->cache[ce].mesh, &tmpw); bb3d_mesh_free(&tmpw); }
    add_inst(w, ce, m4identity(), BB3D_ENTITY(BB3D_KIND_ROOM, 0), 0, -1, -1);
    if (s->room.indoor) {
        k = bb3d_fnv1a(&s->room, sizeof s->room, bb3d_fnv1a("walls", 5, 0));
        if (GET(k) >= 0 && created) { bb3d_mesh tmpf; bb3d_mesh_init(&tmpf); build_room(s, &tmpf, &w->cache[ce].mesh); bb3d_mesh_free(&tmpf); }
        add_inst(w, ce, m4identity(), BB3D_ENTITY(BB3D_KIND_ROOM, 1), INST_CULL_BACK, -1, -1);
    }
    (void)ROOM_FLOOR_OUT;
    /* objects */
    for (i = 0; i < s->n_objects; i++) {
        const bb3d_object *o = &s->objects[i];
        k = key_str("obj", o->asset, 0);
        if (o->has_color) { k = key_f(o->color[0], k); k = key_f(o->color[1], k); k = key_f(o->color[2], k); }
        if (!strncmp(o->asset, "import:", 7)) { int j; for (j = 0; j < s->n_imports; j++) if (!strcmp(s->imports[j].id, o->asset + 7)) k = key_str("sha", s->imports[j].sha256, k); }
        if (GET(k) < 0) continue;
        if (created) {
            if (!strncmp(o->asset, "import:", 7)) {
                int j; char full[800], e[160];
                for (j = 0; j < s->n_imports; j++) if (!strcmp(s->imports[j].id, o->asset + 7)) {
                    bb3d_join(full, sizeof full, w->base_dir, s->imports[j].file);
                    if (bb3d_glb_import(full, &w->cache[ce].mesh, BB3D_IMPORT_MAX_TRIS, e, sizeof e)) {
                        float red[3] = {1, 0, 1}; bb3d_box(&w->cache[ce].mesh, m4identity(), v3make(0, 0, 0.25f), v3make(0.5f, 0.5f, 0.5f), red); /* visible placeholder */
                    }
                }
            } else bb3d_asset_build(o->asset, &w->cache[ce].mesh, o->has_color ? o->color : NULL);
        }
        add_inst(w, ce, m4trs(v3make(o->pos[0], o->pos[1], o->pos[2]), v3make(o->rot[0], o->rot[1], o->rot[2]), v3make(o->scale[0], o->scale[1], o->scale[2])),
                 BB3D_ENTITY(BB3D_KIND_OBJECT, i), 0, -1, -1);
    }
    /* actors (pose + optional walking along the blocking path) */
    for (i = 0; i < s->n_actors; i++) {
        const bb3d_actor *a = &s->actors[i]; float p[3], yaw, phase = 0; bb3d_pose pose = a->pose;
        bb3d_actor_at(a, sh ? t : 0, p, &yaw);
        if (sh && a->n_path >= 2 && t > a->path[0].t && t < a->path[a->n_path - 1].t) {
            float dist = 0; int j;
            for (j = 0; j + 1 < a->n_path && a->path[j + 1].t <= t; j++) dist += v3len(v3sub(v3make(a->path[j + 1].pos[0], a->path[j + 1].pos[1], 0), v3make(a->path[j].pos[0], a->path[j].pos[1], 0)));
            dist += v3len(v3sub(v3make(p[0], p[1], 0), v3make(a->path[j].pos[0], a->path[j].pos[1], 0)));
            pose = BB3D_POSE_WALKING; phase = floorf(fmodf(dist / 1.2f, 1.0f) * 16.0f) / 16.0f;
        }
        k = bb3d_fnv1a(&pose, sizeof pose, bb3d_fnv1a("actor", 5, 0)); k = key_f(a->height, k); k = key_f(phase, k);
        k = key_f(a->color[0], k); k = key_f(a->color[1], k); k = key_f(a->color[2], k);
        if (GET(k) < 0) continue;
        if (created) bb3d_mannequin_build(&w->cache[ce].mesh, pose, a->height, phase, a->color);
        add_inst(w, ce, m4mul(m4translate(v3make(p[0], p[1], p[2])), m4rotz(yaw)), BB3D_ENTITY(BB3D_KIND_ACTOR, i), 0, -1, -1);
    }
    /* light fixtures and stands */
    for (i = 0; i < s->n_lights; i++) {
        const bb3d_light *l = &s->lights[i]; int lit = bb3d_shot_light_on(s, sh, i);
        v3 pos = v3make(l->pos[0], l->pos[1], l->pos[2]), tg = v3make(l->target[0], l->target[1], l->target[2]);
        if (!l->show_fixture || l->type == BB3D_LIGHT_SUN) continue;
        k = bb3d_fnv1a(&l->type, sizeof l->type, bb3d_fnv1a("fixture", 7, 0)); k = key_f(l->size[0], k); k = key_f(l->size[1], k); k = key_f((float)lit, k);
        if (GET(k) < 0) continue;
        if (created) bb3d_light_fixture_build(&w->cache[ce].mesh, l, lit);
        add_inst(w, ce, l->type == BB3D_LIGHT_POINT ? m4translate(pos) : orient_to(pos, tg), BB3D_ENTITY(BB3D_KIND_LIGHT, i), INST_FIXTURE | INST_NO_SHADOW, i, -1);
        if (l->type != BB3D_LIGHT_POINT && pos.z > 0.4f) {
            float sh_h = l->type == BB3D_LIGHT_RING ? pos.z - (l->size[0] > 0.05f ? l->size[0] * 0.5f : 0.23f) - 0.07f : pos.z - 0.05f;
            k = key_f(sh_h, bb3d_fnv1a("stand", 5, 0));
            if (GET(k) < 0) continue;
            if (created) bb3d_stand_build(&w->cache[ce].mesh, sh_h);
            add_inst(w, ce, m4translate(v3make(pos.x, pos.y, 0)), BB3D_ENTITY(BB3D_KIND_LIGHT, i), INST_FIXTURE | INST_NO_SHADOW, i, -1);
        }
    }
    /* camera bodies (+ tripod) */
    for (i = 0; i < s->n_cameras; i++) {
        const bb3d_camera *c = &s->cameras[i]; bb3d_cam_state cs; v3 pos, tg; int si;
        if (!c->body[0]) continue;
        cs.pos[0] = c->pos[0]; cs.pos[1] = c->pos[1]; cs.pos[2] = c->pos[2]; memcpy(cs.target, c->target, sizeof cs.target);
        if (sh && !strcmp(sh->camera, c->id)) bb3d_shot_camera(s, sh, t, &cs);
        (void)si;
        pos = v3make(cs.pos[0], cs.pos[1], cs.pos[2]); tg = v3make(cs.target[0], cs.target[1], cs.target[2]);
        k = key_str("cambody", c->body, 0);
        if (GET(k) < 0) continue;
        if (created) bb3d_camera_body_build(&w->cache[ce].mesh, c->body);
        add_inst(w, ce, orient_to(pos, tg), BB3D_ENTITY(BB3D_KIND_CAMERA, i), INST_CAMERA | INST_NO_SHADOW, -1, i);
        if (strcmp(c->body, "handheld_phone") && pos.z > 0.3f) {
            float th = pos.z - 0.09f;
            k = key_f(th, bb3d_fnv1a("tripod", 6, 0));
            if (GET(k) < 0) continue;
            if (created) {
                int j; m4 I = m4identity(); static const float dark[3] = {0.18f, 0.18f, 0.2f};
                for (j = 0; j < 3; j++) { float a = BB3D_DEG2RAD(90.0f + 120.0f * (float)j);
                    bb3d_cyl_between(&w->cache[ce].mesh, I, v3make(0, 0, th * 0.72f), v3make(0.3f * cosf(a), 0.3f * sinf(a), 0), 0.012f, 4, dark); }
                bb3d_cyl(&w->cache[ce].mesh, I, v3make(0, 0, th * 0.7f), 0.016f, 0.016f, th * 0.3f, 6, dark);
            }
            add_inst(w, ce, m4translate(v3make(pos.x, pos.y, 0)), BB3D_ENTITY(BB3D_KIND_CAMERA, i), INST_CAMERA | INST_NO_SHADOW, -1, i);
        }
    }
#undef GET
    /* evict geometry no longer referenced (resource release on edits / scene close) */
    for (i = 0; i < w->n_cache; ) {
        if (w->cache[i].gen != w->gen) {
            int j; bb3d_mesh_free(&w->cache[i].mesh);
            for (j = 0; j < w->n_inst; j++) if (w->inst[j].ce == w->n_cache - 1) w->inst[j].ce = i;
            w->cache[i] = w->cache[--w->n_cache]; evicted++;
        } else i++;
    }
    w->state_hash = 0;
    for (i = 0; i < w->n_inst; i++) {
        tris += w->cache[w->inst[i].ce].mesh.nt;
        w->state_hash = bb3d_fnv1a(&w->cache[w->inst[i].ce].key, sizeof(uint64_t), w->state_hash);
        w->state_hash = bb3d_fnv1a(w->inst[i].xf.m, sizeof w->inst[i].xf.m, w->state_hash);
    }
    w->last.meshes_generated = gen_count; w->last.meshes_reused = reuse; w->last.meshes_evicted = evicted;
    w->last.instances = w->n_inst; w->last.triangles = tris; w->last.cache_bytes = 0;
    for (i = 0; i < w->n_cache; i++) w->last.cache_bytes += bb3d_mesh_bytes(&w->cache[i].mesh);
    if (st) *st = w->last;
    return 0;
}
int bb3d_world_instance_count(const bb3d_world *w) { return w->n_inst; }
int bb3d_world_instance(const bb3d_world *w, int i, const bb3d_mesh **mesh, int *mesh_id, m4 *xf, uint32_t *entity) {
    if (i < 0 || i >= w->n_inst) return -1;
    if (mesh) *mesh = &w->cache[w->inst[i].ce].mesh;
    if (mesh_id) *mesh_id = w->inst[i].ce;
    if (xf) *xf = w->inst[i].xf;
    if (entity) *entity = w->inst[i].entity;
    return 0;
}
int bb3d_world_entity_bounds(const bb3d_world *w, uint32_t entity, v3 *lo, v3 *hi) {
    int i, j, any = 0;
    for (i = 0; i < w->n_inst; i++) {
        const instance *in = &w->inst[i]; const bb3d_mesh *m;
        if (in->entity != entity) continue;
        m = &w->cache[in->ce].mesh;
        for (j = 0; j < m->nv; j++) {
            v3 p = m4point(in->xf, m->v[j]);
            if (!any) { *lo = *hi = p; any = 1; continue; }
            if (p.x < lo->x) lo->x = p.x; if (p.y < lo->y) lo->y = p.y; if (p.z < lo->z) lo->z = p.z;
            if (p.x > hi->x) hi->x = p.x; if (p.y > hi->y) hi->y = p.y; if (p.z > hi->z) hi->z = p.z;
        }
    }
    return any ? 0 : -1;
}
int bb3d_entity_screen_box(const bb3d_world *w, const bb3d_view *v, int fw, int fh, uint32_t entity, float box[4]) {
    int i, j, any = 0; m4 vp = m4mul(v->proj, v->view);
    for (i = 0; i < w->n_inst; i++) {
        const instance *in = &w->inst[i]; const bb3d_mesh *m;
        if (in->entity != entity) continue;
        m = &w->cache[in->ce].mesh;
        for (j = 0; j < m->nv; j++) {
            float c[4], x, y; m4xform4(vp, m4point(in->xf, m->v[j]), c);
            if (c[3] <= 1e-4f) continue;
            x = (c[0] / c[3] * 0.5f + 0.5f) * (float)fw; y = (1 - (c[1] / c[3] * 0.5f + 0.5f)) * (float)fh;
            if (!any) { box[0] = box[2] = x; box[1] = box[3] = y; any = 1; }
            if (x < box[0]) box[0] = x; if (y < box[1]) box[1] = y; if (x > box[2]) box[2] = x; if (y > box[3]) box[3] = y;
        }
    }
    return any ? 0 : -1;
}

/* ------------------------------------------------------------------ rasteriser */
typedef struct { float x, y, z, w; v3 wp; float lc[4]; } cvert;     /* clip-space vertex + world position + key-light clip coords */
typedef struct {
    uint8_t lit[3], shadowed[3];      /* sRGB colour with and without the key light */
    int use_shadow;                   /* 1: per-pixel shadow test */
    uint32_t id;
} tri_shade;
typedef struct {
    bb3d_frame *f;
    const float *smap; int smap_n; m4 light_vp; int light_ortho;
    int depth_only; float *zbuf; int zw, zh;
    float *glc; uint8_t *gsh, *gflag;     /* deferred shadow resolve: light clip coords + shadowed colour of the visible surface */
} raster_ctx;

static int clip_near(const cvert in[3], cvert out[4]) {
    int i, n = 0;
    for (i = 0; i < 3; i++) {
        const cvert *a = &in[i], *b = &in[(i + 1) % 3];
        float da = a->z + a->w, db = b->z + b->w;   /* inside if z >= -w */
        if (da >= 0) out[n++] = *a;
        if ((da >= 0) != (db >= 0)) {
            float t = da / (da - db); cvert c;
            c.x = a->x + (b->x - a->x) * t; c.y = a->y + (b->y - a->y) * t; c.z = a->z + (b->z - a->z) * t; c.w = a->w + (b->w - a->w) * t;
            c.wp = v3lerp(a->wp, b->wp, t);
            { int q; for (q = 0; q < 4; q++) c.lc[q] = a->lc[q] + (b->lc[q] - a->lc[q]) * t; }
            out[n++] = c;
        }
    }
    return n;
}
static float shadow_vis(const raster_ctx *rc, const float c[4]) {
    float u, v, z; int x, y, n = rc->smap_n, k, lit = 0;
    if (c[3] <= 1e-5f) return 1;
    u = (c[0] / c[3] * 0.5f + 0.5f) * (float)n; v = (1 - (c[1] / c[3] * 0.5f + 0.5f)) * (float)n; z = c[2] / c[3] * 0.5f + 0.5f;
    if (u < 0 || v < 0 || u >= n || v >= n || z > 1) return 1;
    for (k = 0; k < 4; k++) {
        x = (int)u + (k & 1) - 1; y = (int)v + (k >> 1) - 1;
        if (x < 0) x = 0; if (y < 0) y = 0; if (x >= n) x = n - 1; if (y >= n) y = n - 1;
        if (z - (rc->light_ortho ? 0.0015f : 0.0009f) <= rc->smap[y * n + x]) lit++;
    }
    return (float)lit / 4.0f;
}
static void raster_tri(raster_ctx *rc, const cvert *v0, const cvert *v1, const cvert *v2, const tri_shade *ts) {
    int W = rc->depth_only ? rc->zw : rc->f->w, H = rc->depth_only ? rc->zh : rc->f->h;
    float x[3], y[3], z[3], iw[3], area, minx, maxx, miny, maxy; int px0, px1, py0, py1, px, py, i;
    const cvert *v[3]; v[0] = v0; v[1] = v1; v[2] = v2;
    for (i = 0; i < 3; i++) {
        iw[i] = 1.0f / v[i]->w;
        x[i] = bb3d_clampf((v[i]->x * iw[i] * 0.5f + 0.5f) * (float)W, -100000.f, 100000.f);
        y[i] = bb3d_clampf((1 - (v[i]->y * iw[i] * 0.5f + 0.5f)) * (float)H, -100000.f, 100000.f);
        z[i] = v[i]->z * iw[i] * 0.5f + 0.5f;
    }
    area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (fabsf(area) < 1e-8f) return;
    minx = fminf(x[0], fminf(x[1], x[2])); maxx = fmaxf(x[0], fmaxf(x[1], x[2]));
    miny = fminf(y[0], fminf(y[1], y[2])); maxy = fmaxf(y[0], fmaxf(y[1], y[2]));
    px0 = (int)floorf(minx); px1 = (int)ceilf(maxx); py0 = (int)floorf(miny); py1 = (int)ceilf(maxy);
    if (px0 < 0) px0 = 0; if (py0 < 0) py0 = 0; if (px1 > W - 1) px1 = W - 1; if (py1 > H - 1) py1 = H - 1;
    if (px0 > px1 || py0 > py1) return;
    {
    /* barycentrics are affine in screen space: evaluate at the row start, then step by constant increments */
    float inv = 1.0f / area;
    float d0x = -(y[2] - y[1]) * inv, d1x = -(y[0] - y[2]) * inv;            /* d(b)/d(cx) */
    float d0y = (x[2] - x[1]) * inv, d1y = (x[0] - x[2]) * inv;              /* d(b)/d(cy) */
    float cx0 = (float)px0 + 0.5f, cy0 = (float)py0 + 0.5f;
    float r0 = ((x[1] - cx0) * (y[2] - cy0) - (x[2] - cx0) * (y[1] - cy0)) * inv;
    float r1 = ((x[2] - cx0) * (y[0] - cy0) - (x[0] - cx0) * (y[2] - cy0)) * inv;
    for (py = py0; py <= py1; py++, r0 += d0y, r1 += d1y) {
        float b0 = r0, b1 = r1;
        for (px = px0; px <= px1; px++, b0 += d0x, b1 += d1x) {
            float b2 = 1 - b0 - b1, d; int o;
            if (b0 < -1e-6f || b1 < -1e-6f || b2 < -1e-6f) continue;
            d = b0 * z[0] + b1 * z[1] + b2 * z[2];
            if (d < 0 || d > 1) continue;
            o = py * W + px;
            if (rc->depth_only) { if (d < rc->zbuf[o]) rc->zbuf[o] = d; continue; }
            if (d >= rc->f->depth[o]) continue;
            rc->f->depth[o] = d;
            rc->f->ids[o] = ts->id;
            {
                uint8_t *p = rc->f->rgba + (size_t)o * 4; const uint8_t *c = ts->lit;
                if (ts->use_shadow) {
                    /* light-space clip coords are linear in world space: perspective-correct interpolation; the shadow test itself
                     * runs once per visible pixel after all triangles (deferred), so overdraw does not pay for it */
                    float pw0 = b0 * iw[0], pw1 = b1 * iw[1], pw2 = b2 * iw[2], s = 1.0f / (pw0 + pw1 + pw2); int q;
                    for (q = 0; q < 4; q++) rc->glc[(size_t)o * 4 + q] = (v[0]->lc[q] * pw0 + v[1]->lc[q] * pw1 + v[2]->lc[q] * pw2) * s;
                    rc->gsh[(size_t)o * 3] = ts->shadowed[0]; rc->gsh[(size_t)o * 3 + 1] = ts->shadowed[1]; rc->gsh[(size_t)o * 3 + 2] = ts->shadowed[2];
                    rc->gflag[o] = 1;
                } else if (rc->gflag) rc->gflag[o] = 0;
                p[0] = c[0]; p[1] = c[1]; p[2] = c[2]; p[3] = 255;
            }
        }
    }
    }
}
static void draw_clip_tri(raster_ctx *rc, const cvert in[3], const tri_shade *ts) {
    cvert out[4]; int n = clip_near(in, out);
    if (n >= 3) raster_tri(rc, &out[0], &out[1], &out[2], ts);
    if (n == 4) raster_tri(rc, &out[0], &out[2], &out[3], ts);
}

/* approximate colour of a black body (illustrative, normalised so 5600 K ~ white) */
static v3 kelvin_rgb(float k) {
    float t = bb3d_clampf((k - 1800.0f) / (12000.0f - 1800.0f), 0, 1);
    v3 warm = v3make(1.0f, 0.62f, 0.32f), neutral = v3make(1.0f, 0.97f, 0.93f), cool = v3make(0.75f, 0.85f, 1.0f);
    float n = (5600.0f - 1800.0f) / (12000.0f - 1800.0f);
    return t < n ? v3lerp(warm, neutral, t / n) : v3lerp(neutral, cool, (t - n) / (1 - n));
}
static uint8_t to_srgb8(float lin) { float v = lin <= 0 ? 0 : powf(lin, 1.0f / 2.2f); return (uint8_t)(bb3d_clampf(v, 0, 1) * 255.0f + 0.5f); }
static float smoothstepf(float a, float b, float x) { float t = bb3d_clampf((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }

static int pick_key_light(const bb3d_scene *s, const bb3d_shot *sh) {
    int i, best = -1; float bi = -1;
    for (i = 0; i < s->n_lights; i++) {
        float score;
        if (!bb3d_shot_light_on(s, sh, i) || s->lights[i].intensity <= 0) continue;
        score = s->lights[i].intensity + (s->lights[i].role == BB3D_ROLE_KEY ? 100.0f : 0.0f) + (s->lights[i].type == BB3D_LIGHT_SUN ? 200.0f : 0.0f);
        if (score > bi) { bi = score; best = i; }
    }
    return best;
}
static v3 light_contrib(const bb3d_light *l, v3 n, v3 c) {
    v3 col = kelvin_rgb(l->color_temp_k), axis = v3norm(v3make(l->target[0] - l->pos[0], l->target[1] - l->pos[1], l->target[2] - l->pos[2]));
    if (l->type == BB3D_LIGHT_SUN) { float ndl = v3dot(n, v3scale(axis, -1)); return v3scale(col, (ndl > 0 ? ndl : 0) * l->intensity * 0.95f); }
    {
        v3 L = v3sub(v3make(l->pos[0], l->pos[1], l->pos[2]), c); float d = v3len(L), ndl, spot = 1, att;
        v3 ld = v3scale(L, 1.0f / (d > 1e-4f ? d : 1e-4f));
        ndl = v3dot(n, ld); if (ndl <= 0) return v3make(0, 0, 0);
        if (l->type != BB3D_LIGHT_POINT) {
            float half = BB3D_DEG2RAD(bb3d_clampf(l->cone_deg, 5, 170) * 0.5f), ca = v3dot(v3scale(ld, -1), axis);
            spot = smoothstepf(cosf(fminf(half + 0.35f, 3.1f)), cosf(half * 0.6f), ca);
        }
        att = l->intensity * 1.6f / (0.6f + d * d * 0.5f);
        return v3scale(col, ndl * spot * att);
    }
}

static void line3d(bb3d_frame *f, const bb3d_view *v, v3 a, v3 b, const uint8_t c[4], int depth_test, int thick) {
    m4 vp = m4mul(v->proj, v->view); float ca[4], cb[4], t, x0, y0, z0, x1, y1, z1, len; int steps, i;
    m4xform4(vp, a, ca); m4xform4(vp, b, cb);
    {
        float da = ca[2] + ca[3], db = cb[2] + cb[3]; int k;
        if (da < 0 && db < 0) return;
        if (da < 0) { t = da / (da - db); for (k = 0; k < 4; k++) ca[k] = ca[k] + (cb[k] - ca[k]) * t; }
        else if (db < 0) { t = da / (da - db); for (k = 0; k < 4; k++) cb[k] = ca[k] + (cb[k] - ca[k]) * t; }
    }
    x0 = (ca[0] / ca[3] * 0.5f + 0.5f) * f->w; y0 = (1 - (ca[1] / ca[3] * 0.5f + 0.5f)) * f->h; z0 = ca[2] / ca[3] * 0.5f + 0.5f;
    x1 = (cb[0] / cb[3] * 0.5f + 0.5f) * f->w; y1 = (1 - (cb[1] / cb[3] * 0.5f + 0.5f)) * f->h; z1 = cb[2] / cb[3] * 0.5f + 0.5f;
    x0 = bb3d_clampf(x0, -20000, 20000); x1 = bb3d_clampf(x1, -20000, 20000); y0 = bb3d_clampf(y0, -20000, 20000); y1 = bb3d_clampf(y1, -20000, 20000);
    len = fmaxf(fabsf(x1 - x0), fabsf(y1 - y0)); steps = (int)len + 1;
    if (steps > 40000) steps = 40000;
    for (i = 0; i <= steps; i++) {
        float u = (float)i / (float)steps, x = x0 + (x1 - x0) * u, y = y0 + (y1 - y0) * u, z = z0 + (z1 - z0) * u; int ox, oy;
        for (ox = 0; ox < thick; ox++) for (oy = 0; oy < thick; oy++) {
            int px = (int)x + ox, py = (int)y + oy, o; uint8_t *p; float al = c[3] / 255.0f;
            if (px < 0 || py < 0 || px >= f->w || py >= f->h) continue;
            o = py * f->w + px;
            if (depth_test && z - 0.0004f > f->depth[o]) continue;
            p = f->rgba + (size_t)o * 4;
            p[0] = (uint8_t)(p[0] + (c[0] - p[0]) * al); p[1] = (uint8_t)(p[1] + (c[1] - p[1]) * al); p[2] = (uint8_t)(p[2] + (c[2] - p[2]) * al);
        }
    }
}
static void draw_box_lines(bb3d_frame *f, const bb3d_view *v, v3 lo, v3 hi, const uint8_t c[4]) {
    v3 p[8]; int i; static const int e[12][2] = {{0,1},{1,3},{3,2},{2,0},{4,5},{5,7},{7,6},{6,4},{0,4},{1,5},{2,6},{3,7}};
    for (i = 0; i < 8; i++) p[i] = v3make(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z);
    for (i = 0; i < 12; i++) line3d(f, v, p[e[i][0]], p[e[i][1]], c, 0, 2);
}
static void draw_frustum(bb3d_frame *f, const bb3d_view *v, const bb3d_cam_state *cs, const uint8_t c[4], int thick) {
    v3 eye = v3make(cs->pos[0], cs->pos[1], cs->pos[2]), tg = v3make(cs->target[0], cs->target[1], cs->target[2]);
    v3 fw = v3norm(v3sub(tg, eye)), up0 = fabsf(fw.z) > 0.999f ? v3make(0, 1, 0) : v3make(0, 0, 1), r = v3norm(v3cross(fw, up0)), u = v3cross(r, fw);
    float d = v3len(v3sub(tg, eye)), th = tanf(BB3D_DEG2RAD(cs->fov_v_deg) * 0.5f), tw = th * cs->aspect; v3 cn[4]; int i;
    float rr = BB3D_DEG2RAD(cs->roll); v3 r2 = v3add(v3scale(r, cosf(rr)), v3scale(u, sinf(rr))), u2 = v3sub(v3scale(u, cosf(rr)), v3scale(r, sinf(rr)));
    for (i = 0; i < 4; i++) {
        float sx = (i == 1 || i == 2) ? 1.0f : -1.0f, sy = i >= 2 ? 1.0f : -1.0f;
        cn[i] = v3add(eye, v3scale(v3add(fw, v3add(v3scale(r2, sx * tw), v3scale(u2, sy * th))), d));
    }
    for (i = 0; i < 4; i++) { line3d(f, v, eye, cn[i], c, 1, thick); line3d(f, v, cn[i], cn[(i + 1) % 4], c, 1, thick); }
    /* "up" tick on the top edge so the frame orientation is unambiguous */
    line3d(f, v, v3scale(v3add(cn[2], cn[3]), 0.5f), v3add(v3scale(v3add(cn[2], cn[3]), 0.5f), v3scale(u2, d * th * 0.25f)), c, 1, thick);
}

void bb3d_render(bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, bb3d_frame *f) {
    const bb3d_shot *sh = o->shot >= 0 && o->shot < s->n_shots ? &s->shots[o->shot] : NULL;
    m4 vp = m4mul(o->view.proj, o->view.view);
    raster_ctx rc; int i, j, key = -1, on[BB3D_MAX_LIGHTS]; size_t npx = (size_t)f->w * f->h;
    v3 view_dir = v3make(-o->view.view.m[2], -o->view.view.m[6], -o->view.view.m[10]);
    float amb = s->room.indoor ? 0.16f : 0.30f;

    /* background */
    for (i = 0; i < f->h; i++) {
        float t = (float)i / (float)(f->h > 1 ? f->h - 1 : 1); uint8_t r, g, b;
        if (s->room.indoor) { r = (uint8_t)(52 - 18 * t); g = (uint8_t)(56 - 18 * t); b = (uint8_t)(64 - 18 * t); }
        else { r = (uint8_t)(150 + 60 * t); g = (uint8_t)(188 + 40 * t); b = (uint8_t)(230 + 15 * t); }
        for (j = 0; j < f->w; j++) { uint8_t *p = f->rgba + ((size_t)i * f->w + j) * 4; p[0] = r; p[1] = g; p[2] = b; p[3] = 255; }
    }
    for (i = 0; i < (int)npx; i++) { f->depth[i] = 1.0f; f->ids[i] = 0; }
    for (i = 0; i < s->n_lights; i++) on[i] = bb3d_shot_light_on(s, sh, i);

    memset(&rc, 0, sizeof rc); rc.f = f;
    /* shadow map from the key light */
    if (o->flags & BB3D_DRAW_SHADOWS) key = pick_key_light(s, sh);
    if (key >= 0) {
        const bb3d_light *l = &s->lights[key]; m4 lv, lp; int n = 640; float ext = fmaxf(s->room.width, s->room.depth) * 0.75f + 1.0f;
        v3 lpos = v3make(l->pos[0], l->pos[1], l->pos[2]), ltg = v3make(l->target[0], l->target[1], l->target[2]);
        if (w->smap_size != n) { free(w->smap); w->smap = (float *)malloc((size_t)n * n * sizeof(float)); w->smap_size = w->smap ? n : 0; w->smap_key = 0; }
        if (w->smap) {
            if (l->type == BB3D_LIGHT_SUN) {
                v3 dir = v3norm(v3sub(ltg, lpos)), c = v3make(0, 0, 0);
                lv = m4lookat(v3sub(c, v3scale(dir, 50.0f)), c, 0); lp = m4ortho(-ext, ext, -ext, ext, 1.0f, 120.0f); rc.light_ortho = 1;
            } else {
                float fov = bb3d_clampf((l->type == BB3D_LIGHT_POINT ? 150.0f : l->cone_deg + 12.0f), 30.0f, 150.0f);
                lv = m4lookat(lpos, l->type == BB3D_LIGHT_POINT ? v3add(lpos, v3make(0.001f, 0.001f, -1)) : ltg, 0); lp = m4perspective(fov, 1, 0.1f, 60.0f);
            }
            rc.light_vp = m4mul(lp, lv); rc.smap = w->smap; rc.smap_n = n;
            {
                /* the shadow map depends only on geometry + key light: reuse it while orbiting/zooming */
                uint64_t sk = bb3d_fnv1a(rc.light_vp.m, sizeof rc.light_vp.m, w->state_hash ^ 0x9e3779b97f4a7c15ull);
                if (sk == w->smap_key) goto shadow_done;
                w->smap_key = sk;
            }
            for (i = 0; i < n * n; i++) w->smap[i] = 1.0f;
            rc.depth_only = 1; rc.zbuf = w->smap; rc.zw = rc.zh = n;
            for (i = 0; i < w->n_inst; i++) {
                const instance *in = &w->inst[i]; const bb3d_mesh *m = &w->cache[in->ce].mesh;
                if (in->flags & INST_NO_SHADOW) continue;
                if (BB3D_ENTITY_KIND(in->entity) == BB3D_KIND_ROOM && BB3D_ENTITY_INDEX(in->entity) == 1 && l->type == BB3D_LIGHT_SUN) continue;
                for (j = 0; j < m->nt; j++) {
                    cvert cv[3]; int k; tri_shade ts; memset(&ts, 0, sizeof ts);
                    if (m->emis[j]) continue;
                    for (k = 0; k < 3; k++) { float c4[4]; v3 p = m4point(in->xf, m->v[m->idx[j * 3 + k]]); m4xform4(rc.light_vp, p, c4); cv[k].x = c4[0]; cv[k].y = c4[1]; cv[k].z = c4[2]; cv[k].w = c4[3]; cv[k].wp = p; }
                    draw_clip_tri(&rc, cv, &ts);
                }
            }
        shadow_done:
            rc.depth_only = 0;
        } else key = -1;
    }
    /* deferred shadow buffers */
    if (key >= 0) {
        if (w->gcap < npx) {
            free(w->glc); free(w->gsh); free(w->gflag);
            w->glc = (float *)malloc(npx * 4 * sizeof(float)); w->gsh = (uint8_t *)malloc(npx * 3); w->gflag = (uint8_t *)malloc(npx);
            w->gcap = (w->glc && w->gsh && w->gflag) ? npx : 0;
        }
        if (w->gcap >= npx) { rc.glc = w->glc; rc.gsh = w->gsh; rc.gflag = w->gflag; memset(w->gflag, 0, npx); }
        else key = -1;
    }
    /* main pass */
    for (i = 0; i < w->n_inst; i++) {
        const instance *in = &w->inst[i]; const bb3d_mesh *m = &w->cache[in->ce].mesh;
        int is_floor = BB3D_ENTITY_KIND(in->entity) == BB3D_KIND_ROOM && BB3D_ENTITY_INDEX(in->entity) == 0;
        if ((in->flags & INST_FIXTURE) && !(o->flags & BB3D_DRAW_FIXTURES)) continue;
        if ((in->flags & INST_CAMERA) && (!(o->flags & BB3D_DRAW_CAMERAS) || in->camera == o->exclude_camera)) continue;
        if (w->cap_scratch < m->nv) { free(w->scratch); w->scratch = (v3 *)malloc((size_t)m->nv * sizeof(v3)); w->cap_scratch = w->scratch ? m->nv : 0; if (!w->scratch) return; }
        for (j = 0; j < m->nv; j++) w->scratch[j] = m4point(in->xf, m->v[j]);
        for (j = 0; j < m->nt; j++) {
            v3 a = w->scratch[m->idx[j * 3]], b = w->scratch[m->idx[j * 3 + 1]], c = w->scratch[m->idx[j * 3 + 2]];
            v3 n = v3cross(v3sub(b, a), v3sub(c, a)), cen = v3scale(v3add(v3add(a, b), c), 1.0f / 3.0f), toeye;
            v3 alb, base, keyc = v3make(0, 0, 0); tri_shade ts; cvert cv[3]; int k, l;
            if (v3len(n) < 1e-12f) continue;
            n = v3norm(n);
            toeye = o->view.ortho ? v3scale(view_dir, -1) : v3sub(o->view.eye, cen);
            if (v3dot(n, toeye) < 0) { if (in->flags & INST_CULL_BACK) continue; n = v3scale(n, -1); }
            alb = v3make(m->col[j * 3] / 255.0f, m->col[j * 3 + 1] / 255.0f, m->col[j * 3 + 2] / 255.0f);
            alb = v3make(alb.x * alb.x, alb.y * alb.y, alb.z * alb.z);      /* ~sRGB -> linear */
            if (m->emis[j]) { ts.lit[0] = ts.lit[1] = 255; ts.lit[2] = 236; ts.use_shadow = 0; }
            else {
                float hemi = amb * (0.65f + 0.35f * n.z);
                base = v3make(hemi, hemi, hemi * 1.05f);
                for (l = 0; l < s->n_lights; l++) {
                    v3 lc;
                    if (!on[l]) continue;
                    lc = light_contrib(&s->lights[l], n, cen);
                    if (l == key) keyc = lc; else base = v3add(base, lc);
                }
                {
                    v3 full = v3mul(alb, v3add(base, keyc)), shad = v3mul(alb, base);
                    ts.lit[0] = to_srgb8(full.x); ts.lit[1] = to_srgb8(full.y); ts.lit[2] = to_srgb8(full.z);
                    ts.shadowed[0] = to_srgb8(shad.x); ts.shadowed[1] = to_srgb8(shad.y); ts.shadowed[2] = to_srgb8(shad.z);
                    ts.use_shadow = key >= 0 && rc.gflag && (keyc.x + keyc.y + keyc.z) > 0.004f && !(in->flags & INST_NO_SHADOW);
                }
            }
            (void)is_floor;
            ts.id = in->entity + 1;   /* +1 so that 0 means "nothing" even for room 0 */
            for (k = 0; k < 3; k++) {
                float c4[4]; v3 p = k == 0 ? a : k == 1 ? b : c; m4xform4(vp, p, c4); cv[k].x = c4[0]; cv[k].y = c4[1]; cv[k].z = c4[2]; cv[k].w = c4[3]; cv[k].wp = p;
                if (ts.use_shadow) m4xform4(rc.light_vp, p, cv[k].lc);
            }
            draw_clip_tri(&rc, cv, &ts);
        }
    }
    /* deferred shadow resolve: one test per visible pixel */
    if (key >= 0 && rc.gflag) {
        size_t o;
        for (o = 0; o < npx; o++) if (rc.gflag[o]) {
            float vis = shadow_vis(&rc, rc.glc + o * 4);
            if (vis < 1) {
                uint8_t *p = f->rgba + o * 4; const uint8_t *sc = rc.gsh + o * 3;
                p[0] = (uint8_t)(sc[0] + (p[0] - sc[0]) * vis); p[1] = (uint8_t)(sc[1] + (p[1] - sc[1]) * vis); p[2] = (uint8_t)(sc[2] + (p[2] - sc[2]) * vis);
            }
        }
    }
    /* overlays */
    if (o->flags & BB3D_DRAW_GRID) {
        float hw = s->room.width * 0.5f, hd = s->room.depth * 0.5f, x, y; uint8_t minor[4] = {255, 255, 255, 40}, major[4] = {255, 255, 255, 90};
        for (x = -floorf(hw / 0.5f) * 0.5f; x <= hw + 1e-3f; x += 0.5f) line3d(f, &o->view, v3make(x, -hd, 0.002f), v3make(x, hd, 0.002f), fabsf(fmodf(x, 1.0f)) < 1e-3f ? major : minor, 1, 1);
        for (y = -floorf(hd / 0.5f) * 0.5f; y <= hd + 1e-3f; y += 0.5f) line3d(f, &o->view, v3make(-hw, y, 0.002f), v3make(hw, y, 0.002f), fabsf(fmodf(y, 1.0f)) < 1e-3f ? major : minor, 1, 1);
    }
    if (o->flags & BB3D_DRAW_AXES) {
        uint8_t rx[4] = {235, 64, 52, 255}, gy[4] = {72, 200, 90, 255}, bz[4] = {70, 130, 245, 255};
        line3d(f, &o->view, v3make(0, 0, 0.004f), v3make(1, 0, 0.004f), rx, 0, 2);
        line3d(f, &o->view, v3make(0, 0, 0.004f), v3make(0, 1, 0.004f), gy, 0, 2);
        line3d(f, &o->view, v3make(0, 0, 0.004f), v3make(0, 0, 1), bz, 0, 2);
    }
    if (o->flags & BB3D_DRAW_LIGHT_DIRS) for (i = 0; i < s->n_lights; i++) {
        const bb3d_light *l = &s->lights[i]; uint8_t c[4] = {255, 214, 64, 230}; v3 p = v3make(l->pos[0], l->pos[1], l->pos[2]), t = v3make(l->target[0], l->target[1], l->target[2]);
        if (!on[i]) { c[0] = c[1] = c[2] = 140; c[3] = 160; }
        if (l->type == BB3D_LIGHT_SUN) { v3 d = v3norm(v3sub(t, p)); p = v3sub(v3make(0, 0, 1.5f), v3scale(d, 2.5f)); t = v3add(p, v3scale(d, 2.0f)); }
        line3d(f, &o->view, p, t, c, 1, 1);
    }
    if (o->flags & BB3D_DRAW_ACTOR_PATHS) for (i = 0; i < s->n_actors; i++) {
        const bb3d_actor *a = &s->actors[i]; uint8_t c[4] = {236, 72, 153, 255};
        for (j = 0; j + 1 < a->n_path; j++) line3d(f, &o->view, v3make(a->path[j].pos[0], a->path[j].pos[1], 0.01f), v3make(a->path[j + 1].pos[0], a->path[j + 1].pos[1], 0.01f), c, 0, 2);
        for (j = 0; j < a->n_path; j++) { v3 p = v3make(a->path[j].pos[0], a->path[j].pos[1], 0.01f);
            line3d(f, &o->view, v3add(p, v3make(-0.06f, 0, 0)), v3add(p, v3make(0.06f, 0, 0)), c, 0, 2); line3d(f, &o->view, v3add(p, v3make(0, -0.06f, 0)), v3add(p, v3make(0, 0.06f, 0)), c, 0, 2); }
    }
    if (o->flags & (BB3D_DRAW_FRUSTA | BB3D_DRAW_CAM_PATHS)) for (i = 0; i < s->n_shots; i++) {
        const bb3d_shot *si = &s->shots[i]; int active = sh == si; bb3d_cam_state cs; int k;
        uint8_t cf[4] = {120, 180, 255, 120}, ca[4] = {80, 220, 255, 255}, cp[4] = {255, 150, 40, 255};
        if ((o->flags & BB3D_DRAW_FRUSTA) && (active || !sh)) { bb3d_shot_camera(s, si, active ? o->time_s : 0, &cs); draw_frustum(f, &o->view, &cs, active ? ca : cf, active ? 2 : 1); }
        if ((o->flags & BB3D_DRAW_CAM_PATHS) && si->move.type != BB3D_MOVE_STATIC && (active || !sh)) {
            bb3d_cam_state c0, c1;
            for (k = 0; k < 24; k++) {
                bb3d_shot_camera(s, si, si->duration_s * (float)k / 24.0f, &c0); bb3d_shot_camera(s, si, si->duration_s * (float)(k + 1) / 24.0f, &c1);
                line3d(f, &o->view, v3make(c0.pos[0], c0.pos[1], c0.pos[2]), v3make(c1.pos[0], c1.pos[1], c1.pos[2]), cp, 0, 2);
            }
            bb3d_shot_camera(s, si, si->duration_s, &c1);
            line3d(f, &o->view, v3make(c1.pos[0], c1.pos[1], c1.pos[2]), v3make(c1.target[0], c1.target[1], c1.target[2]), cp, 1, 1);
        }
    }
    if ((o->flags & BB3D_DRAW_SELECTION) && o->selected) {
        v3 lo, hi; uint8_t c[4] = {64, 224, 255, 255};
        if (!bb3d_world_entity_bounds(w, o->selected, &lo, &hi)) draw_box_lines(f, &o->view, v3sub(lo, v3make(0.02f, 0.02f, 0.02f)), v3add(hi, v3make(0.02f, 0.02f, 0.02f)), c);
    }
    if (o->flags & BB3D_DRAW_SAFE_GUIDES) {
        uint8_t g[4] = {255, 255, 255, 90}; float x0 = f->w * 0.06f, x1 = f->w * 0.94f, y0 = f->h * 0.11f, y1 = f->h * 0.80f;
        /* rule-of-thirds and a conservative social-video caption/UI-safe zone (planning guide, not a platform spec) */
        bb3d_draw_line2d(f, f->w / 3.0f, 0, f->w / 3.0f, (float)f->h, g); bb3d_draw_line2d(f, f->w * 2 / 3.0f, 0, f->w * 2 / 3.0f, (float)f->h, g);
        bb3d_draw_line2d(f, 0, f->h / 3.0f, (float)f->w, f->h / 3.0f, g); bb3d_draw_line2d(f, 0, f->h * 2 / 3.0f, (float)f->w, f->h * 2 / 3.0f, g);
        bb3d_draw_line2d(f, x0, y0, x1, y0, g); bb3d_draw_line2d(f, x1, y0, x1, y1, g); bb3d_draw_line2d(f, x1, y1, x0, y1, g); bb3d_draw_line2d(f, x0, y1, x0, y0, g);
    }
}

/* ------------------------------------------------------------------ 2D helpers */
void bb3d_fill_rect(bb3d_frame *f, int x, int y, int w, int h, const uint8_t c[4]) {
    int i, j; float a = c[3] / 255.0f;
    for (j = y; j < y + h; j++) for (i = x; i < x + w; i++) {
        uint8_t *p; if (i < 0 || j < 0 || i >= f->w || j >= f->h) continue;
        p = f->rgba + ((size_t)j * f->w + i) * 4;
        p[0] = (uint8_t)(p[0] + (c[0] - p[0]) * a); p[1] = (uint8_t)(p[1] + (c[1] - p[1]) * a); p[2] = (uint8_t)(p[2] + (c[2] - p[2]) * a); p[3] = 255;
    }
}
void bb3d_draw_line2d(bb3d_frame *f, float x0, float y0, float x1, float y1, const uint8_t c[4]) {
    float len = fmaxf(fabsf(x1 - x0), fabsf(y1 - y0)); int n = (int)len + 1, i;
    if (n > 20000) n = 20000;
    for (i = 0; i <= n; i++) { float u = (float)i / (float)n; bb3d_fill_rect(f, (int)(x0 + (x1 - x0) * u), (int)(y0 + (y1 - y0) * u), 1, 1, c); }
}
void bb3d_draw_text(bb3d_frame *f, int x, int y, const char *s, const uint8_t c[4], int scale) {
    int cx = x;
    if (scale < 1) scale = 1;
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s; int r, b;
        if (ch == '\n') { y += 12 * scale; cx = x; continue; }
        if (ch < 32 || ch > 126) ch = '?';
        for (r = 0; r < 11; r++) for (b = 0; b < 6; b++) if (BB3D_FONT6X11[ch - 32][r] & (1 << (5 - b))) bb3d_fill_rect(f, cx + b * scale, y + r * scale, scale, scale, c);
        cx += 6 * scale;
    }
}
void bb3d_blit(bb3d_frame *dst, const bb3d_frame *src, int x, int y) {
    int j;
    for (j = 0; j < src->h; j++) {
        int dy = y + j, x0 = x < 0 ? -x : 0, x1 = src->w; 
        if (dy < 0 || dy >= dst->h) continue;
        if (x + x1 > dst->w) x1 = dst->w - x;
        if (x1 <= x0) continue;
        memcpy(dst->rgba + ((size_t)dy * dst->w + x + x0) * 4, src->rgba + ((size_t)j * src->w + x0) * 4, (size_t)(x1 - x0) * 4);
    }
}
