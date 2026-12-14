#include "bb3d_render.h"
#include "bb3d_material.h"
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
    /* final-validation renderer: per-frame vertex stage, AO occupancy map, edge-smoothing and supersampling strip buffers */
    float *vclip, *virr, *vlc; v3 *vwp; int vcap;
    float *occ; uint64_t occ_key; float occ_ext; m4 occ_vp;
    uint8_t *aa_buf; size_t aa_cap;
    uint8_t *s_rgba; float *s_depth; uint32_t *s_ids; size_t strip_cap;
    const bb3d_matlib *mat;            /* optional material pack (borrowed) */
    volatile int *cancel_a, *cancel_b; /* PH05: cooperative cancel flags (host progress + module cancel_all), may be NULL */
    int cancelled;                     /* PH05: 1 when the last bb3d_render stopped early because a flag was set */
    double deadline_ms;                /* PH05-M02 F7: absolute bb3d_now_ms() deadline polled with the cancel flags; 0 = none */
    int timed_out;                     /* PH05-M02 F7: 1 when the last bb3d_render stopped because the deadline passed */
};
void bb3d_world_set_cancel_flags(bb3d_world *w, volatile int *a, volatile int *b) { w->cancel_a = a; w->cancel_b = b; }
int bb3d_world_render_cancelled(const bb3d_world *w) { return w->cancelled; }
void bb3d_world_set_deadline(bb3d_world *w, double deadline_ms) { w->deadline_ms = deadline_ms; }
int bb3d_world_render_timed_out(const bb3d_world *w) { return w->timed_out; }
static int world_cancel_requested(bb3d_world *w) {
    if ((w->cancel_a && *w->cancel_a) || (w->cancel_b && *w->cancel_b)) { w->cancelled = 1; return 1; }
    if (w->deadline_ms > 0 && bb3d_now_ms() > w->deadline_ms) { w->cancelled = 1; w->timed_out = 1; return 1; }   /* F7 */
    return 0;
}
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
    free(w->vclip); free(w->virr); free(w->vlc); free(w->vwp); w->vclip = w->virr = w->vlc = NULL; w->vwp = NULL; w->vcap = 0;
    free(w->occ); w->occ = NULL; w->occ_key = 0;
    free(w->aa_buf); w->aa_buf = NULL; w->aa_cap = 0;
    free(w->s_rgba); free(w->s_depth); free(w->s_ids); w->s_rgba = NULL; w->s_depth = NULL; w->s_ids = NULL; w->strip_cap = 0;
}
void bb3d_world_destroy(bb3d_world *w) { if (!w) return; bb3d_world_release(w); free(w); }
void bb3d_world_set_materials(bb3d_world *w, const bb3d_matlib *lib) { if (w->mat != lib) { bb3d_world_release(w); w->mat = lib; } }
const bb3d_matlib *bb3d_world_materials(const bb3d_world *w) { return w->mat; }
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
static int cells(float len, float cell) { int n = (int)ceilf(len / cell); return n < 1 ? 1 : n > 48 ? 48 : n; }
static void build_room(const bb3d_scene *s, bb3d_mesh *floor, bb3d_mesh *walls) {
    float hw = s->room.width * 0.5f, hd = s->room.depth * 0.5f, h = s->room.height, cell = s->room.indoor ? 0.2f : fmaxf(0.5f, fmaxf(s->room.width, s->room.depth) / 48.0f), t = 0.1f;
    m4 I = m4identity(); int nx = cells(s->room.width, cell), ny = cells(s->room.depth, cell), nz = cells(h, 0.25f);
    const float *fc = s->room.floor_color; float edge[3], cap[3]; (void)cap;
    /* floor tessellated so per-vertex lighting, light pools and contact AO read smoothly */
    bb3d_grid_quad(floor, I, v3make(-hw, -hd, 0), v3make(hw, -hd, 0), v3make(hw, hd, 0), v3make(-hw, hd, 0), nx, ny, fc, 0);
    if (!s->room.indoor) return;
    edge[0] = fc[0] * 0.75f; edge[1] = fc[1] * 0.75f; edge[2] = fc[2] * 0.75f;
    cap[0] = fminf(1, s->room.wall_color[0] * 1.04f); cap[1] = fminf(1, s->room.wall_color[1] * 1.04f); cap[2] = fminf(1, s->room.wall_color[2] * 1.04f);
    /* diorama base: floor slab edges */
    bb3d_quad(floor, I, v3make(-hw - t, -hd - t, -t), v3make(hw + t, -hd - t, -t), v3make(hw + t, -hd - t, 0), v3make(-hw - t, -hd - t, 0), edge, 0);
    bb3d_quad(floor, I, v3make(hw + t, hd + t, -t), v3make(-hw - t, hd + t, -t), v3make(-hw - t, hd + t, 0), v3make(hw + t, hd + t, 0), edge, 0);
    bb3d_quad(floor, I, v3make(hw + t, -hd - t, -t), v3make(hw + t, hd + t, -t), v3make(hw + t, hd + t, 0), v3make(hw + t, -hd - t, 0), edge, 0);
    bb3d_quad(floor, I, v3make(-hw - t, hd + t, -t), v3make(-hw - t, -hd - t, -t), v3make(-hw - t, -hd - t, 0), v3make(-hw - t, hd + t, 0), edge, 0);
    /* border of the slab where no wall stands */
    if (!s->room.wall_south) bb3d_quad(floor, I, v3make(-hw - t, -hd - t, 0), v3make(hw + t, -hd - t, 0), v3make(hw + t, -hd, 0), v3make(-hw - t, -hd, 0), edge, 0);
    if (!s->room.wall_north) bb3d_quad(floor, I, v3make(-hw - t, hd, 0), v3make(hw + t, hd, 0), v3make(hw + t, hd + t, 0), v3make(-hw - t, hd + t, 0), edge, 0);
    if (!s->room.wall_east) bb3d_quad(floor, I, v3make(hw, -hd, 0), v3make(hw + t, -hd, 0), v3make(hw + t, hd, 0), v3make(hw, hd, 0), edge, 0);
    if (!s->room.wall_west) bb3d_quad(floor, I, v3make(-hw - t, -hd, 0), v3make(-hw, -hd, 0), v3make(-hw, hd, 0), v3make(-hw - t, hd, 0), edge, 0);
    /* walls wound so their normal points into the room (back-face culled: the near walls disappear from outside), tessellated */
    if (s->room.wall_north) bb3d_grid_quad(walls, I, v3make(-hw, hd, 0), v3make(hw, hd, 0), v3make(hw, hd, h), v3make(-hw, hd, h), nx, nz, s->room.wall_color, 0);
    if (s->room.wall_south) bb3d_grid_quad(walls, I, v3make(hw, -hd, 0), v3make(-hw, -hd, 0), v3make(-hw, -hd, h), v3make(hw, -hd, h), nx, nz, s->room.wall_color, 0);
    if (s->room.wall_east) bb3d_grid_quad(walls, I, v3make(hw, hd, 0), v3make(hw, -hd, 0), v3make(hw, -hd, h), v3make(hw, hd, h), ny, nz, s->room.wall_color, 0);
    if (s->room.wall_west) bb3d_grid_quad(walls, I, v3make(-hw, -hd, 0), v3make(-hw, hd, 0), v3make(-hw, hd, h), v3make(-hw, -hd, h), ny, nz, s->room.wall_color, 0);
}
int bb3d_world_sync(bb3d_world *w, const bb3d_scene *s, int shot, float t, bb3d_world_stats *st) {
    int i, ce = -1, created = 0, gen_count = 0, reuse = 0, evicted = 0, tris = 0;
    const bb3d_shot *sh = shot >= 0 && shot < s->n_shots ? &s->shots[shot] : NULL;
    uint64_t k;
    w->gen++; w->n_inst = 0;
#define GET(key) (ce = cache_get(w, (key), &created), (created ? gen_count++ : reuse++), ce)
    /* room: floor and walls */
    k = bb3d_fnv1a(&s->room, sizeof s->room, bb3d_fnv1a("room", 4, 0));
    if (GET(k) >= 0 && created) { bb3d_mesh tmpw; bb3d_mesh_init(&tmpw); build_room(s, &w->cache[ce].mesh, &tmpw); bb3d_mesh_free(&tmpw);
        if (w->mat) bb3d_matlib_bind_room(w->mat, s->loc.floor_material, NULL, s->room.floor_color, s->room.wall_color, &w->cache[ce].mesh, NULL); }
    add_inst(w, ce, m4identity(), BB3D_ENTITY(BB3D_KIND_ROOM, 0), 0, -1, -1);
    if (s->room.indoor) {
        k = bb3d_fnv1a(&s->room, sizeof s->room, bb3d_fnv1a("walls", 5, 0));
        if (GET(k) >= 0 && created) { bb3d_mesh tmpf; bb3d_mesh_init(&tmpf); build_room(s, &tmpf, &w->cache[ce].mesh); bb3d_mesh_free(&tmpf);
            if (w->mat) bb3d_matlib_bind_room(w->mat, NULL, s->loc.wall_material, s->room.floor_color, s->room.wall_color, NULL, &w->cache[ce].mesh); }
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
            } else if (!strncmp(o->asset, "pack:", 5)) {
                /* versioned curated model from an installed asset pack, at its authored physical size; base centred on
                 * the object origin. Not installed / wrong version / unreadable -> visible magenta placeholder. */
                const char *glb = bb3d_matlib_resolve_ref(w->mat, o->asset, NULL, 0); char e[160]; int ok = 0;
                if (glb && bb3d_glb_import_ex(glb, &w->cache[ce].mesh, BB3D_IMPORT_MAX_TRIS, w->mat, e, sizeof e) == 0 && w->cache[ce].mesh.nv > 0) {
                    v3 lo, hi, c; int j; bb3d_mesh_bounds(&w->cache[ce].mesh, &lo, &hi);
                    c = v3make((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, lo.z);
                    for (j = 0; j < w->cache[ce].mesh.nv; j++) w->cache[ce].mesh.v[j] = v3sub(w->cache[ce].mesh.v[j], c);
                    ok = 1;
                }
                if (!ok) { float red[3] = {1, 0, 1}; bb3d_mesh_free(&w->cache[ce].mesh); bb3d_mesh_init(&w->cache[ce].mesh);
                           bb3d_box(&w->cache[ce].mesh, m4identity(), v3make(0, 0, 0.25f), v3make(0.5f, 0.5f, 0.5f), red); }
            } else {
                const char *glb = w->mat ? bb3d_matlib_model_for(w->mat, o->asset) : NULL;
                bb3d_asset_build(o->asset, &w->cache[ce].mesh, o->has_color ? o->color : NULL);
                if (glb) {   /* curated model from an asset pack: fitted inside the procedural asset's bounds (same footprint, same base) */
                    bb3d_mesh cm; char e[160]; v3 plo, phi, clo, chi; bb3d_mesh_init(&cm);
                    bb3d_mesh_bounds(&w->cache[ce].mesh, &plo, &phi);
                    if (bb3d_glb_import_ex(glb, &cm, BB3D_IMPORT_MAX_TRIS, w->mat, e, sizeof e) == 0 && cm.nv > 0) {
                        float sx, sy, sz, sc; int j; v3 pc, cc;
                        bb3d_mesh_bounds(&cm, &clo, &chi);
                        sx = (phi.x - plo.x) / fmaxf(chi.x - clo.x, 1e-4f); sy = (phi.y - plo.y) / fmaxf(chi.y - clo.y, 1e-4f); sz = (phi.z - plo.z) / fmaxf(chi.z - clo.z, 1e-4f);
                        sc = fminf(sx, fminf(sy, sz));
                        pc = v3make((plo.x + phi.x) * 0.5f, (plo.y + phi.y) * 0.5f, plo.z); cc = v3make((clo.x + chi.x) * 0.5f, (clo.y + chi.y) * 0.5f, clo.z);
                        for (j = 0; j < cm.nv; j++) cm.v[j] = v3add(pc, v3scale(v3sub(cm.v[j], cc), sc));
                        bb3d_mesh_free(&w->cache[ce].mesh); w->cache[ce].mesh = cm;
                    } else bb3d_mesh_free(&cm);   /* unreadable model: keep the procedural asset */
                }
                if (w->mat && !glb) bb3d_matlib_bind_asset(w->mat, o->asset, o->has_color ? o->color : NULL, &w->cache[ce].mesh);
            }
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
            float th = pos.z - (strcmp(c->body, "camera_on_tripod") ? 0.09f : 0.044f);   /* seat the body on the pan head (no floating gap) */
            k = key_f(th, bb3d_fnv1a("tripod", 6, 0));
            if (GET(k) < 0) continue;
            if (created) bb3d_tripod_build(&w->cache[ce].mesh, th);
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
    /* smooth every newly built mesh once (importers that bring their own normals are left alone) */
    for (i = 0; i < w->n_cache; i++) if (!w->cache[i].mesh.n && w->cache[i].mesh.nt > 0) bb3d_mesh_smooth(&w->cache[i].mesh, BB3D_CREASE_DEFAULT);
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

/* ------------------------------------------------------------------ rasteriser
 * Phase 01R-B final validation renderer ("soft clay diorama"):
 *   - vertex stage once per frame: world position + crease-smoothed normal, lighting evaluated per vertex
 *     (hemispheric ambient x ambient occlusion, every enabled light; the key light kept separate for its shadow)
 *   - raster stage: perspective-correct interpolation of the lighting (Gouraud), z-buffer, id buffer for picking
 *   - key-light shadow map resolved once per visible pixel with bilinear PCF (soft edge)
 *   - interactive mode: 1 sample per pixel + a light edge-smoothing post pass (does not touch ids/depth)
 *   - quality mode (BB3D_DRAW_QUALITY): 2x2 supersampling rendered in horizontal strips (bounded memory),
 *     wider PCF and a larger shadow map; ids/depth resolved to the output grid so picking stays exact
 * Everything is single-threaded and order-fixed, so identical input gives identical pixels. */
#define VSTRIDE_IRR 6
typedef struct { float x, y, z, w; float lc[4]; float irr[VSTRIDE_IRR]; float uv[2]; } cvert;
typedef struct {
    float alb[3];                     /* linear albedo */
    int emissive;                     /* 1: unlit (alb shown as is) */
    int use_shadow;                   /* 1: per-pixel deferred shadow test against the key light */
    uint32_t id;
    const bb3d_tex *tex;              /* optional detail texture (material pack); uv in cvert */
} tri_shade;
typedef struct {
    /* colour target (NULL in depth-only passes) */
    uint8_t *rgba; float *depth; uint32_t *ids; int W, Htot, y0, y1;   /* W x (y1-y0) strip of a W x Htot image */
    float *glc; uint8_t *gsh, *gflag;                                    /* deferred shadow: light clip coords + shadowed colour */
    const float *smap; int smap_n; m4 light_vp; int light_ortho; int pcf; float pcf_step;
    /* depth-only target */
    int depth_only; float *zbuf; int zw, zh;
} raster_ctx;

/* linear radiance -> display sRGB byte, with a soft highlight shoulder (illustrative tone curve, same in every mode) */
static uint8_t g_tone_lut[4096]; static int g_tone_ready;
static void tone_init(void) {
    int i;
    if (g_tone_ready) return;
    for (i = 0; i < 4096; i++) {
        float q = (float)i / 4095.0f, x = q * q * 4.0f, y;     /* LUT indexed by sqrt(x/4): fine steps in the shadows */
        y = x <= 0.85f ? x : 0.85f + 0.15f * (1.0f - expf(-(x - 0.85f) / 0.15f));
        y = y <= 0 ? 0 : powf(y, 1.0f / 2.2f);
        g_tone_lut[i] = (uint8_t)(bb3d_clampf(y, 0, 1) * 255.0f + 0.5f);
    }
    g_tone_ready = 1;
}
static inline uint8_t tone8(float x) { int i; if (x <= 0) return 0; if (x >= 4) return g_tone_lut[4095]; i = (int)(sqrtf(x * 0.25f) * 4095.0f + 0.5f); return g_tone_lut[i]; }

static int clip_near(const cvert in[3], cvert out[4]) {
    int i, n = 0;
    for (i = 0; i < 3; i++) {
        const cvert *a = &in[i], *b = &in[(i + 1) % 3];
        float da = a->z + a->w, db = b->z + b->w;   /* inside if z >= -w */
        if (da >= 0) out[n++] = *a;
        if ((da >= 0) != (db >= 0)) {
            float t = da / (da - db); cvert c; int q;
            c.x = a->x + (b->x - a->x) * t; c.y = a->y + (b->y - a->y) * t; c.z = a->z + (b->z - a->z) * t; c.w = a->w + (b->w - a->w) * t;
            for (q = 0; q < 4; q++) c.lc[q] = a->lc[q] + (b->lc[q] - a->lc[q]) * t;
            for (q = 0; q < VSTRIDE_IRR; q++) c.irr[q] = a->irr[q] + (b->irr[q] - a->irr[q]) * t;
            c.uv[0] = a->uv[0] + (b->uv[0] - a->uv[0]) * t; c.uv[1] = a->uv[1] + (b->uv[1] - a->uv[1]) * t;
            out[n++] = c;
        }
    }
    return n;
}
/* one bilinear-filtered depth comparison at texel coordinates (u, v) */
static float shadow_tap(const raster_ctx *rc, float u, float v, float z) {
    int n = rc->smap_n, x0 = (int)floorf(u), y0 = (int)floorf(v), k; float fx = u - (float)x0, fy = v - (float)y0, r[4];
    for (k = 0; k < 4; k++) {
        int x = x0 + (k & 1), y = y0 + (k >> 1);
        if (x < 0) x = 0; if (y < 0) y = 0; if (x >= n) x = n - 1; if (y >= n) y = n - 1;
        r[k] = z <= rc->smap[y * n + x] ? 1.0f : 0.0f;
    }
    return (r[0] * (1 - fx) + r[1] * fx) * (1 - fy) + (r[2] * (1 - fx) + r[3] * fx) * fy;
}
static float shadow_vis(const raster_ctx *rc, const float c[4]) {
    float u, v, z, sum = 0; int n = rc->smap_n, i, j, k = rc->pcf; float st = rc->pcf_step, o0 = -0.5f * (float)(k - 1) * st;
    if (c[3] <= 1e-5f) return 1;
    u = (c[0] / c[3] * 0.5f + 0.5f) * (float)n - 0.5f; v = (1 - (c[1] / c[3] * 0.5f + 0.5f)) * (float)n - 0.5f; z = c[2] / c[3] * 0.5f + 0.5f;
    if (u < -1 || v < -1 || u > n || v > n || z > 1) return 1;
    z -= rc->light_ortho ? 0.0015f : 0.0009f;
    for (j = 0; j < k; j++) for (i = 0; i < k; i++) sum += shadow_tap(rc, u + o0 + (float)i * st, v + o0 + (float)j * st, z);
    return sum / (float)(k * k);
}
static void raster_tri(raster_ctx *rc, const cvert *v0, const cvert *v1, const cvert *v2, const tri_shade *ts) {
    int W = rc->depth_only ? rc->zw : rc->W, H = rc->depth_only ? rc->zh : rc->Htot, Y0 = rc->depth_only ? 0 : rc->y0, Y1 = rc->depth_only ? rc->zh : rc->y1;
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
    if (px0 < 0) px0 = 0; if (py0 < Y0) py0 = Y0; if (px1 > W - 1) px1 = W - 1; if (py1 > Y1 - 1) py1 = Y1 - 1;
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
            if (rc->depth_only) { o = py * W + px; if (d < rc->zbuf[o]) rc->zbuf[o] = d; continue; }
            o = (py - Y0) * W + px;
            if (d >= rc->depth[o]) continue;
            rc->depth[o] = d;
            rc->ids[o] = ts->id;
            {
                uint8_t *p = rc->rgba + (size_t)o * 4;
                float pw0 = b0 * iw[0], pw1 = b1 * iw[1], pw2 = b2 * iw[2], s = 1.0f / (pw0 + pw1 + pw2); int q;
                pw0 *= s; pw1 *= s; pw2 *= s;
                if (ts->emissive) { p[0] = tone8(ts->alb[0]); p[1] = tone8(ts->alb[1]); p[2] = tone8(ts->alb[2]); if (rc->gflag) rc->gflag[o] = 0; }
                else {
                    float bs[3], ky[3], al[3];
                    for (q = 0; q < 3; q++) { bs[q] = v[0]->irr[q] * pw0 + v[1]->irr[q] * pw1 + v[2]->irr[q] * pw2; ky[q] = v[0]->irr[3 + q] * pw0 + v[1]->irr[3 + q] * pw1 + v[2]->irr[3 + q] * pw2; al[q] = ts->alb[q]; }
                    if (ts->tex) {   /* material pack: perspective-correct UV, bilinear detail texture x observed colour */
                        float mu[3]; bb3d_tex_sample(ts->tex, v[0]->uv[0] * pw0 + v[1]->uv[0] * pw1 + v[2]->uv[0] * pw2, v[0]->uv[1] * pw0 + v[1]->uv[1] * pw1 + v[2]->uv[1] * pw2, mu);
                        for (q = 0; q < 3; q++) al[q] *= mu[q];
                    }
                    p[0] = tone8(al[0] * (bs[0] + ky[0])); p[1] = tone8(al[1] * (bs[1] + ky[1])); p[2] = tone8(al[2] * (bs[2] + ky[2]));
                    if (ts->use_shadow) {
                        /* light-space clip coords are linear in world space: perspective-correct interpolation; the test itself runs once
                         * per visible pixel after all triangles (deferred), so overdraw does not pay for it */
                        for (q = 0; q < 4; q++) rc->glc[(size_t)o * 4 + q] = v[0]->lc[q] * pw0 + v[1]->lc[q] * pw1 + v[2]->lc[q] * pw2;
                        rc->gsh[(size_t)o * 3] = tone8(al[0] * bs[0]); rc->gsh[(size_t)o * 3 + 1] = tone8(al[1] * bs[1]); rc->gsh[(size_t)o * 3 + 2] = tone8(al[2] * bs[2]);
                        rc->gflag[o] = 1;
                    } else if (rc->gflag) rc->gflag[o] = 0;
                }
                p[3] = 255;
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
/* per-frame light constants */
typedef struct { int on, sun, point; v3 col, pos, axis; float intensity, cos_outer, cos_inner; } light_k;
static void light_prepare(const bb3d_light *l, int on, light_k *k) {
    float half = BB3D_DEG2RAD(bb3d_clampf(l->cone_deg, 5, 170) * 0.5f);
    k->on = on; k->sun = l->type == BB3D_LIGHT_SUN; k->point = l->type == BB3D_LIGHT_POINT;
    k->col = kelvin_rgb(l->color_temp_k); k->pos = v3make(l->pos[0], l->pos[1], l->pos[2]);
    k->axis = v3norm(v3make(l->target[0] - l->pos[0], l->target[1] - l->pos[1], l->target[2] - l->pos[2]));
    k->intensity = l->intensity; k->cos_outer = cosf(fminf(half + 0.35f, 3.1f)); k->cos_inner = cosf(half * 0.6f);
}
/* "wrapped" diffuse (soft terminator, clay look); same distance falloff and cone as the previous renderer */
static v3 light_contrib(const light_k *l, v3 n, v3 c) {
    const float wrap = 0.2f;
    if (l->sun) { float ndl = (v3dot(n, v3scale(l->axis, -1)) + wrap) / (1 + wrap); return v3scale(l->col, (ndl > 0 ? ndl : 0) * l->intensity * 0.95f); }
    {
        v3 L = v3sub(l->pos, c); float d = v3len(L), ndl, spot = 1, att;
        v3 ld = v3scale(L, 1.0f / (d > 1e-4f ? d : 1e-4f));
        ndl = (v3dot(n, ld) + wrap) / (1 + wrap); if (ndl <= 0) return v3make(0, 0, 0);
        if (!l->point) spot = smoothstepf(l->cos_outer, l->cos_inner, v3dot(v3scale(ld, -1), l->axis));
        att = l->intensity * 1.6f / (0.6f + d * d * 0.5f);
        return v3scale(l->col, ndl * spot * att);
    }
}
typedef struct {
    light_k lk[BB3D_MAX_LIGHTS]; int nl, key;
    v3 sky, ground; float amb;
} shade_env;
static void vertex_light(const shade_env *E, v3 n, v3 p, float ao, float out[6]) {
    float h = 0.5f + 0.5f * n.z, a = E->amb * ao, dl = 0.55f + 0.45f * ao; v3 base, key = v3make(0, 0, 0); int l;
    base = v3scale(v3lerp(E->ground, E->sky, h), a);
    for (l = 0; l < E->nl; l++) {
        v3 lc;
        if (!E->lk[l].on) continue;
        lc = v3scale(light_contrib(&E->lk[l], n, p), dl);
        if (l == E->key) key = lc; else base = v3add(base, lc);
    }
    out[0] = base.x; out[1] = base.y; out[2] = base.z; out[3] = key.x; out[4] = key.y; out[5] = key.z;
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

/* ---- ambient occlusion helpers ---- */
#define OCC_N 128
/* lowest geometry height above each floor cell, rendered from below (orthographic, depth-only) */
static void occ_build(bb3d_world *w, const bb3d_scene *s) {
    raster_ctx rc; int i, j; float E = fmaxf(s->room.width, s->room.depth) * 0.5f + 0.5f; m4 lv, lp;
    uint64_t key = bb3d_fnv1a(&E, sizeof E, w->state_hash ^ 0x5bd1e995ull);
    if (w->occ && key == w->occ_key) return;
    if (!w->occ) { w->occ = (float *)malloc(sizeof(float) * OCC_N * OCC_N); if (!w->occ) return; }
    w->occ_key = key; w->occ_ext = E;
    lv = m4lookat(v3make(0, 0, -1.0f), v3make(0, 0, 0), 0); lp = m4ortho(-E, E, -E, E, 0.5f, 4.5f);
    w->occ_vp = m4mul(lp, lv);
    for (i = 0; i < OCC_N * OCC_N; i++) w->occ[i] = 1.0f;
    memset(&rc, 0, sizeof rc); rc.depth_only = 1; rc.zbuf = w->occ; rc.zw = rc.zh = OCC_N;
    for (i = 0; i < w->n_inst; i++) {
        const instance *in = &w->inst[i]; const bb3d_mesh *m = &w->cache[in->ce].mesh;
        if (BB3D_ENTITY_KIND(in->entity) == BB3D_KIND_ROOM || (in->flags & INST_CAMERA)) continue;
        for (j = 0; j < m->nt; j++) {
            cvert cv[3]; int k; tri_shade ts; memset(&ts, 0, sizeof ts);
            for (k = 0; k < 3; k++) { float c4[4]; v3 p = m4point(in->xf, m->v[m->idx[j * 3 + k]]); m4xform4(w->occ_vp, p, c4); memset(&cv[k], 0, sizeof cv[k]); cv[k].x = c4[0]; cv[k].y = c4[1]; cv[k].z = c4[2]; cv[k].w = c4[3]; }
            draw_clip_tri(&rc, cv, &ts);
        }
    }
}
static float occ_height(const bb3d_world *w, float x, float y) {
    float c[4]; int u, v; m4xform4(w->occ_vp, v3make(x, y, 0), c);
    u = (int)((c[0] / c[3] * 0.5f + 0.5f) * OCC_N); v = (int)((1 - (c[1] / c[3] * 0.5f + 0.5f)) * OCC_N);
    if (u < 0 || v < 0 || u >= OCC_N || v >= OCC_N) return 9.0f;
    return -0.5f + 4.0f * w->occ[v * OCC_N + u];       /* depth 0..1 over [near 0.5, far 4.5] from z = -1 */
}
static float floor_ao(const bb3d_world *w, const bb3d_scene *s, v3 p) {
    static const float K[13][2] = { {0,0}, {0.12f,0}, {-0.12f,0}, {0,0.12f}, {0,-0.12f},
        {0.30f,0.0f}, {-0.30f,0.0f}, {0.0f,0.30f}, {0.0f,-0.30f}, {0.21f,0.21f}, {-0.21f,0.21f}, {0.21f,-0.21f}, {-0.21f,-0.21f} };
    float occ = 0, ao; int i;
    for (i = 0; i < 13; i++) { float h = occ_height(w, p.x + K[i][0], p.y + K[i][1]); occ += (i == 0 ? 2.0f : 1.0f) * (1.0f - smoothstepf(0.0f, 1.5f, h)); }
    ao = 1.0f - 0.62f * occ / 14.0f;
    if (s->room.indoor) {
        float hw = s->room.width * 0.5f, hd = s->room.depth * 0.5f;
        if (s->room.wall_north) ao *= 0.62f + 0.38f * smoothstepf(0, 0.55f, hd - p.y);
        if (s->room.wall_south) ao *= 0.62f + 0.38f * smoothstepf(0, 0.55f, p.y + hd);
        if (s->room.wall_east) ao *= 0.62f + 0.38f * smoothstepf(0, 0.55f, hw - p.x);
        if (s->room.wall_west) ao *= 0.62f + 0.38f * smoothstepf(0, 0.55f, p.x + hw);
    }
    return ao;
}
static float wall_ao(const bb3d_scene *s, v3 p) {
    float hw = s->room.width * 0.5f, hd = s->room.depth * 0.5f, ao = 0.6f + 0.4f * smoothstepf(0, 0.7f, p.z);
    /* inside corners: distance to the perpendicular walls that exist */
    if (fabsf(fabsf(p.y) - hd) < 1e-3f) {
        if (s->room.wall_east) ao *= 0.7f + 0.3f * smoothstepf(0, 0.5f, hw - p.x);
        if (s->room.wall_west) ao *= 0.7f + 0.3f * smoothstepf(0, 0.5f, p.x + hw);
    } else {
        if (s->room.wall_north) ao *= 0.7f + 0.3f * smoothstepf(0, 0.5f, hd - p.y);
        if (s->room.wall_south) ao *= 0.7f + 0.3f * smoothstepf(0, 0.5f, p.y + hd);
    }
    return ao;
}

/* light edge smoothing (interactive mode): luma-contrast detection, blend across the dominant edge direction */
static void edge_smooth(bb3d_world *w, bb3d_frame *f) {
    int W = f->w, H = f->h, x, y; size_t n = (size_t)W * H; uint8_t *src, *L;
    if (W < 3 || H < 3) return;
    if (w->aa_cap < n) { free(w->aa_buf); w->aa_buf = (uint8_t *)malloc(n * 5); w->aa_cap = w->aa_buf ? n : 0; if (!w->aa_buf) return; }
    src = w->aa_buf; L = w->aa_buf + n * 4;
    memcpy(src, f->rgba, n * 4);
    for (x = 0; x < (int)n; x++) L[x] = (uint8_t)((src[x * 4] * 77 + src[x * 4 + 1] * 150 + src[x * 4 + 2] * 29) >> 8);
    for (y = 1; y < H - 1; y++) for (x = 1; x < W - 1; x++) {
        int o = y * W + x, lm = L[o], ln = L[o - W], ls = L[o + W], le = L[o + 1], lw = L[o - 1];
        int mx = lm, mn = lm, range, eh, ev, nb, gn, gs; float blend, sub;
        if (ln > mx) mx = ln; if (ls > mx) mx = ls; if (le > mx) mx = le; if (lw > mx) mx = lw;
        if (ln < mn) mn = ln; if (ls < mn) mn = ls; if (le < mn) mn = le; if (lw < mn) mn = lw;
        range = mx - mn;
        if (range < 10 || range * 8 < mx) continue;
        eh = abs(ln + ls - 2 * lm); ev = abs(le + lw - 2 * lm);
        if (eh >= ev) { gn = abs(ln - lm); gs = abs(ls - lm); nb = gn >= gs ? o - W : o + W; }
        else { gn = abs(le - lm); gs = abs(lw - lm); nb = gn >= gs ? o + 1 : o - 1; }
        sub = fabsf((float)(ln + ls + le + lw) * 0.25f - (float)lm) / (float)range;
        sub = smoothstepf(0, 1, sub);
        blend = 0.18f + 0.32f * sub;
        {
            uint8_t *p = f->rgba + (size_t)o * 4; const uint8_t *a = src + (size_t)o * 4, *b = src + (size_t)nb * 4; int q;
            for (q = 0; q < 3; q++) p[q] = (uint8_t)((float)a[q] + ((float)b[q] - (float)a[q]) * blend + 0.5f);
        }
    }
}


/* cut-away: when the view is outside a wall, that wall is back-face culled; things mounted on it (windows, doors,
 * frames, panels, mirrors, wall cabinets) are hidden with it so they do not float in front of the room */
static int wall_hidden_object(const bb3d_scene *s, const bb3d_render_opts *o, const instance *in) {
    static const char *const MOUNTED[] = { "window", "door", "wall_panel", "picture_frame", "mirror_round", "wall_cabinet", NULL };
    const bb3d_object *ob; float hw, hd; int k, mounted = 0; v3 toeye_dir;
    if (!s->room.indoor || BB3D_ENTITY_KIND(in->entity) != BB3D_KIND_OBJECT) return 0;
    ob = &s->objects[BB3D_ENTITY_INDEX(in->entity)];
    for (k = 0; MOUNTED[k]; k++) if (!strcmp(ob->asset, MOUNTED[k])) mounted = 1;
    if (!mounted) return 0;
    hw = s->room.width * 0.5f; hd = s->room.depth * 0.5f;
    toeye_dir = o->view.ortho ? v3make(o->view.view.m[2], o->view.view.m[6], o->view.view.m[10]) : v3make(0, 0, 0);
#define OUTSIDE(px, py, nx, ny) (o->view.ortho ? (toeye_dir.x * (nx) + toeye_dir.y * (ny) < 0) : ((o->view.eye.x - (px)) * (nx) + (o->view.eye.y - (py)) * (ny) < 0))
    if (s->room.wall_north && fabsf(ob->pos[1] - hd) < 0.35f && OUTSIDE(0, hd, 0, -1)) return 1;
    if (s->room.wall_south && fabsf(ob->pos[1] + hd) < 0.35f && OUTSIDE(0, -hd, 0, 1)) return 1;
    if (s->room.wall_east && fabsf(ob->pos[0] - hw) < 0.35f && OUTSIDE(hw, 0, -1, 0)) return 1;
    if (s->room.wall_west && fabsf(ob->pos[0] + hw) < 0.35f && OUTSIDE(-hw, 0, 1, 0)) return 1;
#undef OUTSIDE
    return 0;
}

/* public form of the cut-away rule, so every renderer backend hides the same wall-mounted objects (GPU backends) */
int bb3d_entity_wall_hidden(const bb3d_scene *s, const bb3d_view *v, uint32_t entity) {
    bb3d_render_opts o; instance in; memset(&o, 0, sizeof o); memset(&in, 0, sizeof in);
    o.view = *v; in.entity = entity;
    return wall_hidden_object(s, &o, &in);
}

static int ensure_vbuf(bb3d_world *w, int nv) {
    if (w->vcap >= nv) return 0;
    free(w->vclip); free(w->virr); free(w->vlc); free(w->vwp);
    w->vclip = (float *)malloc(sizeof(float) * 4 * (size_t)nv); w->virr = (float *)malloc(sizeof(float) * VSTRIDE_IRR * (size_t)nv);
    w->vlc = (float *)malloc(sizeof(float) * 4 * (size_t)nv); w->vwp = (v3 *)malloc(sizeof(v3) * (size_t)nv);
    if (!w->vclip || !w->virr || !w->vlc || !w->vwp) { free(w->vclip); free(w->virr); free(w->vlc); free(w->vwp); w->vclip = w->virr = w->vlc = NULL; w->vwp = NULL; w->vcap = 0; return -1; }
    w->vcap = nv; return 0;
}
static m4 normal_matrix(m4 a) {
    /* cofactor matrix of the upper 3x3 (= inverse transpose times determinant): correct for non-uniform scale */
    m4 r = m4identity(); const float *m = a.m;
    r.m[0] = m[5] * m[10] - m[6] * m[9];  r.m[1] = m[6] * m[8] - m[4] * m[10]; r.m[2] = m[4] * m[9] - m[5] * m[8];
    r.m[4] = m[2] * m[9] - m[1] * m[10]; r.m[5] = m[0] * m[10] - m[2] * m[8]; r.m[6] = m[1] * m[8] - m[0] * m[9];
    r.m[8] = m[1] * m[6] - m[2] * m[5];  r.m[9] = m[2] * m[4] - m[0] * m[6];  r.m[10] = m[0] * m[5] - m[1] * m[4];
    return r;
}

void bb3d_render(bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, bb3d_frame *f) {
    w->cancelled = 0; w->timed_out = 0;   /* PH05 (+F7) */
    const bb3d_shot *sh = o->shot >= 0 && o->shot < s->n_shots ? &s->shots[o->shot] : NULL;
    m4 vp = m4mul(o->view.proj, o->view.view);
    raster_ctx rc; int i, j, key = -1, on[BB3D_MAX_LIGHTS], quality = (o->flags & BB3D_DRAW_QUALITY) != 0, ss = quality ? 2 : 1;
    int total_v = 0, *vbase = NULL, SW = f->w * ss, SH = f->h * ss, rows, y0; shade_env E;
    v3 view_dir = v3make(-o->view.view.m[2], -o->view.view.m[6], -o->view.view.m[10]);
    tone_init();
    for (i = 0; i < s->n_lights; i++) on[i] = bb3d_shot_light_on(s, sh, i);

    memset(&rc, 0, sizeof rc);
    /* ---- shadow map from the key light (cached while only the view changes) */
    if (o->flags & BB3D_DRAW_SHADOWS) key = pick_key_light(s, sh);
    if (key >= 0) {
        const bb3d_light *l = &s->lights[key]; m4 lv, lp; int n = quality ? 1024 : 640; float ext = fmaxf(s->room.width, s->room.depth) * 0.75f + 1.0f;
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
            rc.pcf = quality ? 3 : 2; rc.pcf_step = quality ? 1.25f : 1.0f;
            {
                uint64_t sk = bb3d_fnv1a(rc.light_vp.m, sizeof rc.light_vp.m, w->state_hash ^ 0x9e3779b97f4a7c15ull);
                sk = bb3d_fnv1a(&n, sizeof n, sk);
                if (sk != w->smap_key) {
                    raster_ctx dc; memset(&dc, 0, sizeof dc);
                    w->smap_key = sk;
                    for (i = 0; i < n * n; i++) w->smap[i] = 1.0f;
                    dc.depth_only = 1; dc.zbuf = w->smap; dc.zw = dc.zh = n;
                    for (i = 0; i < w->n_inst; i++) {
                        const instance *in = &w->inst[i]; const bb3d_mesh *m = &w->cache[in->ce].mesh;
                        if (in->flags & INST_NO_SHADOW) continue;
                        if (BB3D_ENTITY_KIND(in->entity) == BB3D_KIND_ROOM && BB3D_ENTITY_INDEX(in->entity) == 1 && l->type == BB3D_LIGHT_SUN) continue;
                        for (j = 0; j < m->nt; j++) {
                            cvert cv[3]; int k; tri_shade ts; memset(&ts, 0, sizeof ts);
                            if (m->emis[j]) continue;
                            for (k = 0; k < 3; k++) { float c4[4]; v3 p = m4point(in->xf, m->v[m->idx[j * 3 + k]]); m4xform4(rc.light_vp, p, c4); memset(&cv[k], 0, sizeof cv[k]); cv[k].x = c4[0]; cv[k].y = c4[1]; cv[k].z = c4[2]; cv[k].w = c4[3]; }
                            draw_clip_tri(&dc, cv, &ts);
                        }
                    }
                }
            }
        } else key = -1;
    }
    /* ---- ambient occlusion support (floor occupancy from below) */
    occ_build(w, s);
    /* ---- shading environment */
    memset(&E, 0, sizeof E);
    E.nl = s->n_lights; E.key = key;
    for (i = 0; i < s->n_lights; i++) light_prepare(&s->lights[i], on[i], &E.lk[i]);
    if (s->room.indoor) { E.amb = 0.34f; E.sky = v3make(1.0f, 1.0f, 1.04f); E.ground = v3make(0.62f, 0.56f, 0.50f); }
    else { E.amb = 0.42f; E.sky = v3make(0.92f, 0.97f, 1.10f); E.ground = v3make(0.55f, 0.55f, 0.48f); }
    /* ---- vertex stage */
    vbase = (int *)malloc(sizeof(int) * (size_t)(w->n_inst + 1));
    if (!vbase) return;
    for (i = 0; i < w->n_inst; i++) { vbase[i] = total_v; total_v += w->cache[w->inst[i].ce].mesh.nv; }
    if (ensure_vbuf(w, total_v > 0 ? total_v : 1)) { free(vbase); return; }
    for (i = 0; i < w->n_inst; i++) {
        const instance *in = &w->inst[i]; const bb3d_mesh *m = &w->cache[in->ce].mesh; m4 nm = normal_matrix(in->xf);
        int kind = BB3D_ENTITY_KIND(in->entity), idx = BB3D_ENTITY_INDEX(in->entity), b = vbase[i];
        if ((in->flags & INST_FIXTURE) && !(o->flags & BB3D_DRAW_FIXTURES)) continue;
        if ((in->flags & INST_CAMERA) && (!(o->flags & BB3D_DRAW_CAMERAS) || in->camera == o->exclude_camera)) continue;
        if (wall_hidden_object(s, o, in)) continue;
        for (j = 0; j < m->nv; j++) {
            v3 p = m4point(in->xf, m->v[j]), n = m->n ? v3norm(m4dir(nm, m->n[j])) : v3make(0, 0, 1); float ao = 1;
            if (kind == BB3D_KIND_ROOM) ao = idx == 0 ? floor_ao(w, s, p) : wall_ao(s, p);
            else if (kind == BB3D_KIND_OBJECT || kind == BB3D_KIND_ACTOR) ao = 0.6f + 0.4f * smoothstepf(0.0f, 0.3f, p.z);
            w->vwp[b + j] = p;
            m4xform4(vp, p, w->vclip + (size_t)(b + j) * 4);
            if (key >= 0) m4xform4(rc.light_vp, p, w->vlc + (size_t)(b + j) * 4);
            vertex_light(&E, n, p, ao, w->virr + (size_t)(b + j) * VSTRIDE_IRR);
        }
    }
    /* ---- raster stage, in strips (one strip covering the frame in interactive mode) */
    rows = ss > 1 ? 64 : SH;
    if (ss > 1) {
        size_t sn = (size_t)SW * rows;
        if (w->strip_cap < sn) {
            free(w->s_rgba); free(w->s_depth); free(w->s_ids);
            w->s_rgba = (uint8_t *)malloc(sn * 4); w->s_depth = (float *)malloc(sn * sizeof(float)); w->s_ids = (uint32_t *)malloc(sn * sizeof(uint32_t));
            w->strip_cap = (w->s_rgba && w->s_depth && w->s_ids) ? sn : 0;
            if (!w->strip_cap) { free(vbase); return; }
        }
    }
    {
        size_t gn = (size_t)SW * rows;
        if (key >= 0 && w->gcap < gn) {
            free(w->glc); free(w->gsh); free(w->gflag);
            w->glc = (float *)malloc(gn * 4 * sizeof(float)); w->gsh = (uint8_t *)malloc(gn * 3); w->gflag = (uint8_t *)malloc(gn);
            w->gcap = (w->glc && w->gsh && w->gflag) ? gn : 0;
        }
        if (key >= 0 && w->gcap < gn) key = -1;
    }
    rc.W = SW; rc.Htot = SH;
    for (y0 = 0; y0 < SH; y0 += rows) {
        int y1 = y0 + rows > SH ? SH : y0 + rows, r; size_t sn = (size_t)SW * (size_t)(y1 - y0), q;
        rc.y0 = y0; rc.y1 = y1;
        rc.rgba = ss > 1 ? w->s_rgba : f->rgba; rc.depth = ss > 1 ? w->s_depth : f->depth; rc.ids = ss > 1 ? w->s_ids : f->ids;
        rc.glc = key >= 0 ? w->glc : NULL; rc.gsh = key >= 0 ? w->gsh : NULL; rc.gflag = key >= 0 ? w->gflag : NULL;
        /* background */
        for (r = y0; r < y1; r++) {
            float t = (float)(r / ss) / (float)(f->h > 1 ? f->h - 1 : 1); uint8_t cr, cg, cb; int x;
            if (s->room.indoor) { cr = (uint8_t)(58 - 20 * t); cg = (uint8_t)(62 - 20 * t); cb = (uint8_t)(70 - 20 * t); }
            else { cr = (uint8_t)(150 + 60 * t); cg = (uint8_t)(188 + 40 * t); cb = (uint8_t)(230 + 15 * t); }
            for (x = 0; x < SW; x++) { uint8_t *p = rc.rgba + ((size_t)(r - y0) * SW + x) * 4; p[0] = cr; p[1] = cg; p[2] = cb; p[3] = 255; }
        }
        for (q = 0; q < sn; q++) { rc.depth[q] = 1.0f; rc.ids[q] = 0; }
        if (rc.gflag) memset(rc.gflag, 0, sn);
        if (world_cancel_requested(w)) break;   /* PH05: cancel between strips */
        for (i = 0; i < w->n_inst; i++) {
            const instance *in = &w->inst[i]; const bb3d_mesh *m = &w->cache[in->ce].mesh; int b = vbase[i];
            int kind = BB3D_ENTITY_KIND(in->entity);
            if ((i & 7) == 0 && world_cancel_requested(w)) break;   /* PH05: cancel within a strip (bounded latency) */
            if ((in->flags & INST_FIXTURE) && !(o->flags & BB3D_DRAW_FIXTURES)) continue;
            if ((in->flags & INST_CAMERA) && (!(o->flags & BB3D_DRAW_CAMERAS) || in->camera == o->exclude_camera)) continue;
            if (wall_hidden_object(s, o, in)) continue;
            for (j = 0; j < m->nt; j++) {
                int ia = b + (int)m->idx[j * 3], ib = b + (int)m->idx[j * 3 + 1], ic = b + (int)m->idx[j * 3 + 2], k, vi[3];
                v3 a = w->vwp[ia], bb = w->vwp[ib], c = w->vwp[ic], n = v3cross(v3sub(bb, a), v3sub(c, a)), toeye; tri_shade ts; cvert cv[3]; int flip = 0;
                float ymn, ymx;
                if (v3len(n) < 1e-14f) continue;
                /* cheap strip rejection on projected y (only when all vertices are in front of the near plane) */
                if (ss > 1) {
                    const float *c0 = w->vclip + (size_t)ia * 4, *c1 = w->vclip + (size_t)ib * 4, *c2 = w->vclip + (size_t)ic * 4;
                    if (c0[2] + c0[3] > 0 && c1[2] + c1[3] > 0 && c2[2] + c2[3] > 0) {
                        float y0s = (1 - (c0[1] / c0[3] * 0.5f + 0.5f)) * SH, y1s = (1 - (c1[1] / c1[3] * 0.5f + 0.5f)) * SH, y2s = (1 - (c2[1] / c2[3] * 0.5f + 0.5f)) * SH;
                        ymn = fminf(y0s, fminf(y1s, y2s)); ymx = fmaxf(y0s, fmaxf(y1s, y2s));
                        if (ymx < (float)y0 - 1 || ymn > (float)y1 + 1) continue;
                    }
                }
                toeye = o->view.ortho ? v3scale(view_dir, -1) : v3sub(o->view.eye, a);
                if (v3dot(n, toeye) < 0) { if (in->flags & INST_CULL_BACK) continue; flip = 1; }
                ts.alb[0] = m->col[j * 3] / 255.0f; ts.alb[1] = m->col[j * 3 + 1] / 255.0f; ts.alb[2] = m->col[j * 3 + 2] / 255.0f;
                for (k = 0; k < 3; k++) ts.alb[k] = ts.alb[k] * ts.alb[k];      /* ~sRGB -> linear */
                ts.emissive = m->emis[j];
                ts.use_shadow = key >= 0 && !m->emis[j] && !(in->flags & INST_NO_SHADOW);
                ts.id = in->entity + 1;   /* +1 so that 0 means "nothing" even for room 0 */
                ts.tex = NULL;
                vi[0] = ia; vi[1] = ib; vi[2] = ic;
                {   float uv6[6] = {0, 0, 0, 0, 0, 0};
                    if (w->mat && m->tmat && m->tmat[j] && !m->emis[j]) {
                        const bb3d_material *mt = bb3d_matlib_get(w->mat, m->tmat[j]);
                        if (mt && mt->tex >= 0) {
                            ts.tex = &w->mat->tex[mt->tex];
                            if (m->uv) for (k = 0; k < 3; k++) { uv6[k * 2] = m->uv[m->idx[j * 3 + k] * 2]; uv6[k * 2 + 1] = m->uv[m->idx[j * 3 + k] * 2 + 1]; }
                            else bb3d_tri_box_uv(m, j, v3make(v3len(v3make(in->xf.m[0], in->xf.m[1], in->xf.m[2])), v3len(v3make(in->xf.m[4], in->xf.m[5], in->xf.m[6])), v3len(v3make(in->xf.m[8], in->xf.m[9], in->xf.m[10]))), mt->tile, uv6);
                        }
                    }
                    for (k = 0; k < 3; k++) { cv[k].uv[0] = uv6[k * 2]; cv[k].uv[1] = uv6[k * 2 + 1]; }
                }
                for (k = 0; k < 3; k++) {
                    const float *cc = w->vclip + (size_t)vi[k] * 4; int q2;
                    cv[k].x = cc[0]; cv[k].y = cc[1]; cv[k].z = cc[2]; cv[k].w = cc[3];
                    if (key >= 0) memcpy(cv[k].lc, w->vlc + (size_t)vi[k] * 4, sizeof cv[k].lc); else memset(cv[k].lc, 0, sizeof cv[k].lc);
                    if (!flip) for (q2 = 0; q2 < VSTRIDE_IRR; q2++) cv[k].irr[q2] = w->virr[(size_t)vi[k] * VSTRIDE_IRR + q2];
                }
                if (flip) {
                    /* two-sided surface seen from behind: light it with the reversed normal */
                    const bb3d_mesh *mm = m; m4 nm = normal_matrix(in->xf);
                    for (k = 0; k < 3; k++) {
                        int lv = (int)mm->idx[j * 3 + k]; v3 nn = mm->n ? v3scale(v3norm(m4dir(nm, mm->n[lv])), -1) : v3scale(v3norm(n), -1);
                        float ao = (kind == BB3D_KIND_OBJECT || kind == BB3D_KIND_ACTOR) ? 0.6f + 0.4f * smoothstepf(0.0f, 0.3f, w->vwp[vi[k]].z) : 1.0f;
                        vertex_light(&E, nn, w->vwp[vi[k]], ao, cv[k].irr);
                    }
                }
                draw_clip_tri(&rc, cv, &ts);
            }
        }
        /* deferred shadow resolve: one PCF test per visible pixel of the strip */
        if (key >= 0 && rc.gflag) {
            for (q = 0; q < sn; q++) if (rc.gflag[q]) {
                float vis = shadow_vis(&rc, rc.glc + q * 4);
                if (vis < 1) {
                    uint8_t *p = rc.rgba + q * 4; const uint8_t *sc = rc.gsh + q * 3;
                    p[0] = (uint8_t)(sc[0] + (p[0] - sc[0]) * vis + 0.5f); p[1] = (uint8_t)(sc[1] + (p[1] - sc[1]) * vis + 0.5f); p[2] = (uint8_t)(sc[2] + (p[2] - sc[2]) * vis + 0.5f);
                }
            }
        }
        /* supersampled strip -> output rows (box filter; id of the first sample, nearest depth) */
        if (ss > 1) {
            int oy;
            for (oy = y0 / 2; oy < y1 / 2; oy++) {
                int x, ry = oy * 2 - y0;
                for (x = 0; x < f->w; x++) {
                    size_t s0 = (size_t)ry * SW + (size_t)x * 2, s1 = s0 + 1, s2 = s0 + SW, s3 = s2 + 1, oo = (size_t)oy * f->w + x; int c;
                    uint8_t *d = f->rgba + oo * 4;
                    for (c = 0; c < 3; c++) d[c] = (uint8_t)((rc.rgba[s0 * 4 + c] + rc.rgba[s1 * 4 + c] + rc.rgba[s2 * 4 + c] + rc.rgba[s3 * 4 + c] + 2) >> 2);
                    d[3] = 255;
                    f->depth[oo] = fminf(fminf(rc.depth[s0], rc.depth[s1]), fminf(rc.depth[s2], rc.depth[s3]));
                    f->ids[oo] = rc.ids[s0];
                }
            }
        }
    }
    free(vbase);
    if (w->cancelled) return;           /* PH05: partial frame; caller discards it */
    if (!quality) edge_smooth(w, f);
    bb3d_render_overlays(w, s, o, f);
}

/* editor overlays (grid, axes, light directions, paths, frusta, selection, safe guides), depth-tested against f->depth
 * where the line asks for it. Shared by every renderer backend: a GPU backend fills f->depth with 1.0 (overlays on top). */
void bb3d_render_overlays(bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, bb3d_frame *f) {
    const bb3d_shot *sh = o->shot >= 0 && o->shot < s->n_shots ? &s->shots[o->shot] : NULL; int i, j, on[BB3D_MAX_LIGHTS];
    for (i = 0; i < s->n_lights; i++) on[i] = bb3d_shot_light_on(s, sh, i);
    if (o->flags & BB3D_DRAW_GRID) {
        float hw = s->room.width * 0.5f, hd = s->room.depth * 0.5f, x, y; uint8_t minor[4] = {255, 255, 255, 34}, major[4] = {255, 255, 255, 80};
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
    if ((o->flags & BB3D_DRAW_ACTOR_PATHS) && s->loc.present) for (i = 0; i < s->loc.n_walk; i++) {
        /* customer / walking paths read from the location layer: dashed green */
        const bb3d_walkpath *p = &s->loc.walk[i]; uint8_t c[4] = {90, 210, 120, 220};
        for (j = 0; j + 1 < p->n; j++) { int k; for (k = 0; k < 8; k += 2) {
            v3 a = v3make(p->pts[j][0], p->pts[j][1], 0.012f), b = v3make(p->pts[j + 1][0], p->pts[j + 1][1], 0.012f);
            line3d(f, &o->view, v3lerp(a, b, (float)k / 8.0f), v3lerp(a, b, (float)(k + 1) / 8.0f), c, 1, 2); } }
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
        uint8_t g[4] = {255, 255, 255, 90}; float x0 = f->w * 0.06f, x1 = f->w * 0.94f, yy0 = f->h * 0.11f, yy1 = f->h * 0.80f;
        /* rule-of-thirds and a conservative social-video caption/UI-safe zone (planning guide, not a platform spec) */
        bb3d_draw_line2d(f, f->w / 3.0f, 0, f->w / 3.0f, (float)f->h, g); bb3d_draw_line2d(f, f->w * 2 / 3.0f, 0, f->w * 2 / 3.0f, (float)f->h, g);
        bb3d_draw_line2d(f, 0, f->h / 3.0f, (float)f->w, f->h / 3.0f, g); bb3d_draw_line2d(f, 0, f->h * 2 / 3.0f, (float)f->w, f->h * 2 / 3.0f, g);
        bb3d_draw_line2d(f, x0, yy0, x1, yy0, g); bb3d_draw_line2d(f, x1, yy0, x1, yy1, g); bb3d_draw_line2d(f, x1, yy1, x0, yy1, g); bb3d_draw_line2d(f, x0, yy1, x0, yy0, g);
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
