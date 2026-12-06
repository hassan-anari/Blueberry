/* Phase 01R-B renderer refinement — R3D (raylib extension) feasibility probe.
 * Renders the canonical Blueberry scene through R3D into an OFFSCREEN render target (hidden GL context, no visible
 * window), reads the pixels back to CPU RGBA (the path a CUI host would blit) and writes PNGs + timings.
 * Scene, geometry, transforms, camera and lights come from bb3d_core exactly as the CPU renderer sees them:
 * the canonical scene stays the source of truth; this file only translates it.
 *
 *   bb3d_r3d_probe <plan.json> <out_dir> [--views persp,iso,shot] [--w 1280 --h 720] [--shot-px 960] [--frames N]
 *
 * Coordinate systems: Blueberry is Z-up right-handed; raylib/R3D are Y-up right-handed. p' = (x, z, -y).
 * Presentation lighting (overview only): soft ambient + one soft directional "daylight". The 9:16 shot view uses ONLY
 * the shot's own enabled lights plus a low ambient term, so the preview does not show light the creator does not have. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <r3d/r3d.h>
#include "bb3d_scene.h"
#include "bb3d_render.h"
#include "bb3d_story.h"
#include "bb3d_sys.h"

#ifdef _WIN32
#define BB3D_GLAPI __stdcall
#else
#define BB3D_GLAPI
#endif
extern const unsigned char *BB3D_GLAPI glGetString(unsigned int name);   /* system OpenGL (opengl32 / libGL) */
extern void BB3D_GLAPI glFinish(void);
extern void BB3D_GLAPI glGetIntegerv(unsigned int pname, int *data);
typedef const unsigned char *(BB3D_GLAPI *pfn_getstringi)(unsigned int, unsigned int);
#ifdef _WIN32
extern void *__stdcall wglGetProcAddress(const char *);
static void *gl_proc(const char *n) { return wglGetProcAddress(n); }
#else
extern void *glXGetProcAddressARB(const unsigned char *);
static void *gl_proc(const char *n) { return glXGetProcAddressARB((const unsigned char *)n); }
#endif
/* required by R3D v0.11.0: GL 3.3 core + GL_ARB_texture_cube_map_array (core in 4.0) */
static int gl_has_ext(const char *name) {
    pfn_getstringi gsi = (pfn_getstringi)gl_proc("glGetStringi"); int n = 0, i;
    if (!gsi) return -1;
    glGetIntegerv(0x821D /* GL_NUM_EXTENSIONS */, &n);
    for (i = 0; i < n; i++) { const char *e = (const char *)gsi(0x1F03 /* GL_EXTENSIONS */, (unsigned)i); if (e && !strcmp(e, name)) return 1; }
    return 0;
}
#define MAXM 4096
typedef struct { const bb3d_mesh *src; R3D_Mesh gpu; int tris; } gmesh;
static gmesh g_meshes[MAXM]; static int g_nm;

static Vector3 cv(v3 p) { return (Vector3){ p.x, p.z, -p.y }; }
static Vector3 cva(const float *p) { return (Vector3){ p[0], p[2], -p[1] }; }
static uint8_t lin8(uint8_t c) { float x = c / 255.0f; x = x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f); return (uint8_t)lrintf(x * 255.0f); }
static int8_t sn8(float f) { if (f > 1) f = 1; if (f < -1) f = -1; return (int8_t)lrintf(f * 127.0f); }

static Matrix to_rl(m4 a) { Matrix r;
    r.m0 = a.m[0]; r.m1 = a.m[1]; r.m2 = a.m[2]; r.m3 = a.m[3]; r.m4 = a.m[4]; r.m5 = a.m[5]; r.m6 = a.m[6]; r.m7 = a.m[7];
    r.m8 = a.m[8]; r.m9 = a.m[9]; r.m10 = a.m[10]; r.m11 = a.m[11]; r.m12 = a.m[12]; r.m13 = a.m[13]; r.m14 = a.m[14]; r.m15 = a.m[15]; return r; }
static m4 conv_m4(void) { m4 c; memset(&c, 0, sizeof c); c.m[0] = 1; c.m[6] = -1; c.m[9] = 1; c.m[15] = 1; return c; } /* col-major: x->x, y->-z, z->y */

/* upload a bb3d mesh: un-welded per triangle (per-triangle colour -> vertex colour), smooth normals kept */
static R3D_Mesh upload(const bb3d_mesh *m) {
    R3D_MeshData d = R3D_LoadMeshData(m->nt * 3, 0); int t, k;
    d.vertexCount = m->nt * 3;                                  /* R3D_LoadMeshData only sets the capacity */
    for (t = 0; t < m->nt; t++) {
        v3 p[3]; v3 fn; for (k = 0; k < 3; k++) p[k] = m->v[m->idx[t * 3 + k]];
        fn = v3norm(v3cross(v3sub(p[1], p[0]), v3sub(p[2], p[0])));
        for (k = 0; k < 3; k++) {
            R3D_Vertex *vx = &d.vertices[t * 3 + k]; v3 nn = m->n ? m->n[m->idx[t * 3 + k]] : fn;   /* object space stays Z-up: C * xf converts */
            memset(vx, 0, sizeof *vx);
            vx->position = (Vector3){ p[k].x, p[k].y, p[k].z };
            vx->normal[0] = sn8(nn.x); vx->normal[1] = sn8(nn.y); vx->normal[2] = sn8(nn.z);
            vx->tangent[0] = 127; vx->tangent[3] = 127;
            vx->color = (Color){ lin8(m->col[t * 3]), lin8(m->col[t * 3 + 1]), lin8(m->col[t * 3 + 2]), 255 }; /* vertex colours are used as linear */
        }
    }
    { R3D_Mesh g = R3D_LoadMesh(R3D_PRIMITIVE_TRIANGLES, d, NULL); R3D_UnloadMeshData(d); return g; }
}
static int mesh_for(const bb3d_mesh *m) {
    int i; for (i = 0; i < g_nm; i++) if (g_meshes[i].src == m) return i;
    if (g_nm >= MAXM) return -1;
    g_meshes[g_nm].src = m; g_meshes[g_nm].gpu = upload(m); g_meshes[g_nm].tris = m->nt; return g_nm++;
}
static void free_meshes(void) { int i; for (i = 0; i < g_nm; i++) R3D_UnloadMesh(g_meshes[i].gpu); g_nm = 0; }

static R3D_Light g_lights[64]; static int g_nl;
static void clear_lights(void) { int i; for (i = 0; i < g_nl; i++) R3D_DestroyLight(g_lights[i]); g_nl = 0; }
static void add_scene_lights(const bb3d_scene *s, int shot, float scale) {
    int i; const bb3d_shot *sh = shot >= 0 && shot < s->n_shots ? &s->shots[shot] : NULL;
    for (i = 0; i < s->n_lights && g_nl < 60; i++) {
        const bb3d_light *l = &s->lights[i]; R3D_Light id;
        if (!bb3d_shot_light_on(s, sh, i) || l->intensity <= 0) continue;
        if (l->type == BB3D_LIGHT_POINT || !strcmp(l->kind, "pendant") || !strcmp(l->kind, "lamp")) {
            id = R3D_CreateLight(R3D_LIGHT_OMNI); R3D_SetLightPosition(id, cva(l->pos)); R3D_SetLightRange(id, 6.0f);
        } else if (l->type == BB3D_LIGHT_SUN) {
            id = R3D_CreateLight(R3D_LIGHT_DIR);
            R3D_SetLightDirection(id, Vector3Normalize(Vector3Subtract(cva(l->target), cva(l->pos))));
        } else {
            float cone = l->cone_deg > 5 ? l->cone_deg : 60.0f;
            id = R3D_CreateLight(R3D_LIGHT_SPOT); R3D_SetLightTarget(id, cva(l->pos), cva(l->target));
            R3D_SetLightAngle(id, cone * 0.35f, cone * 0.5f); R3D_SetLightRange(id, 8.0f);
        }
        R3D_SetLightTemperature(id, l->color_temp_k > 1000 ? l->color_temp_k : 5600);
        R3D_SetLightEnergy(id, l->intensity * scale);
        if (l->origin == 0) { R3D_EnableShadow(id); R3D_SetShadowSoftness(id, 4.0f); }
        R3D_EnableLight(id); g_lights[g_nl++] = id;
    }
}

typedef struct { double render_ms, readback_ms, total_ms; int draws, tris; } timing;

static void draw_world(bb3d_world *w, const bb3d_scene *s, const bb3d_view *bv, uint32_t skip_entity, int skip_cameras, timing *tm) {
    int i, n = bb3d_world_instance_count(w); m4 C = conv_m4();
    R3D_Material floor = R3D_MATERIAL_BASE, room = R3D_MATERIAL_BASE, obj = R3D_MATERIAL_BASE;
    floor.orm.roughness = 0.8f; floor.cullMode = R3D_CULL_NONE;
    room.orm.roughness = 0.9f; room.cullMode = R3D_CULL_BACK;           /* walls wound inward: near walls vanish from outside */
    obj.orm.roughness = 0.6f; obj.cullMode = R3D_CULL_NONE;             /* procedural quads are two-sided */
    for (i = 0; i < n; i++) {
        const bb3d_mesh *m; int mid; m4 xf; uint32_t e; int gi;
        bb3d_world_instance(w, i, &m, &mid, &xf, &e);
        if (!m || m->nt == 0 || e == skip_entity) continue;
        if (skip_cameras && BB3D_ENTITY_KIND(e) == BB3D_KIND_CAMERA) continue;
        if (bv && bb3d_entity_wall_hidden(s, bv, e)) continue;                /* same cut-away rule as the CPU renderer */
        if ((gi = mesh_for(m)) < 0) continue;
        R3D_DrawMeshPro(g_meshes[gi].gpu, e == BB3D_ENTITY(BB3D_KIND_ROOM, 1) ? room : e == BB3D_ENTITY(BB3D_KIND_ROOM, 0) ? floor : obj, to_rl(m4mul(C, xf)));
        tm->draws++; tm->tris += m->nt;
    }
}

static R3D_Camera camera_from(v3 eye, v3 target, float roll, int ortho, float fov_or_height) {
    R3D_Camera c = R3D_CAMERA_BASE; Vector3 e = cv(eye), t = cv(target), up = { 0, 1, 0 };
    c.position = e; R3D_CameraLookAt(&c, t, up);
    if (roll != 0) R3D_CameraRoll(&c, roll * DEG2RAD);
    c.fovy = fov_or_height; c.nearPlane = 0.05; c.farPlane = 300.0;
    c.projection = ortho ? R3D_PROJECTION_ORTHOGRAPHIC : R3D_PROJECTION_PERSPECTIVE;
    return c;
}

static int render_view(bb3d_world *w, const bb3d_scene *s, const bb3d_view *bv, R3D_Camera cam, int W, int H, int shot_mode, int shot, uint32_t skip,
                       const char *png, timing *tm) {
    RenderTexture2D rt = LoadRenderTexture(W, H); bb3d_frame f; double t0, t1, t2; int y;
    R3D_Environment *env = R3D_GetEnvironment();
    if (!IsRenderTextureValid(rt)) { fprintf(stderr, "render texture %dx%d failed\n", W, H); return -1; }
    R3D_SetResolution(W, H);
    clear_lights();
    if (shot_mode) {
        env->ambient.color = (Color){ 235, 232, 225, 255 }; env->ambient.energy = 0.22f;     /* room bounce only */
        add_scene_lights(s, shot, 1.6f);
    } else {
        R3D_Light sun = R3D_CreateLight(R3D_LIGHT_DIR);                                     /* presentation daylight */
        R3D_SetLightDirection(sun, Vector3Normalize((Vector3){ -0.45f, -1.0f, -0.35f }));
        R3D_SetLightTemperature(sun, 6200); R3D_SetLightEnergy(sun, 1.6f);
        R3D_EnableShadow(sun); R3D_SetShadowSoftness(sun, 6.0f); R3D_EnableLight(sun);
        g_lights[g_nl++] = sun;
        env->ambient.color = (Color){ 228, 233, 240, 255 }; env->ambient.energy = 0.45f;
        add_scene_lights(s, shot, 0.8f);
    }
    t0 = bb3d_now_ms();
    { R3D_View v; memset(&v, 0, sizeof v); v.camera = cam; v.target = rt;
      tm->draws = tm->tris = 0;
      R3D_BeginPro(v); draw_world(w, s, bv, skip, shot_mode, tm); R3D_End(); }
    rlDrawRenderBatchActive(); glFinish();
    t1 = bb3d_now_ms();
    { Image img = LoadImageFromTexture(rt.texture);                                         /* GPU -> CPU readback */
      t2 = bb3d_now_ms();
      if (bb3d_frame_alloc(&f, W, H)) { UnloadImage(img); UnloadRenderTexture(rt); return -1; }
      ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
      for (y = 0; y < H; y++) memcpy(f.rgba + (size_t)y * W * 4, (uint8_t *)img.data + (size_t)(H - 1 - y) * W * 4, (size_t)W * 4); /* GL is bottom-up */
      UnloadImage(img); }
    tm->render_ms = t1 - t0; tm->readback_ms = t2 - t1; tm->total_ms = bb3d_now_ms() - t0;
    if (png) bb3d_png_write(png, &f);
    bb3d_frame_free(&f); UnloadRenderTexture(rt);
    return 0;
}

int main(int argc, char **argv) {
    const char *plan, *out; int W = 1280, H = 720, shot_px = 960, frames = 0, a; char path[1024];
    bb3d_scene *s; bb3d_world *w; bb3d_errors e; double t_init0, t_init, t_sync0, t_sync; float ext; timing tm;
    if (argc < 3) { fprintf(stderr, "usage: bb3d_r3d_probe <plan.json> <out_dir> [--w N --h N --shot-px N --frames N]\n"); return 2; }
    plan = argv[1]; out = argv[2];
    for (a = 3; a + 1 < argc; a += 2) {
        if (!strcmp(argv[a], "--w")) W = atoi(argv[a + 1]); else if (!strcmp(argv[a], "--h")) H = atoi(argv[a + 1]);
        else if (!strcmp(argv[a], "--shot-px")) shot_px = atoi(argv[a + 1]); else if (!strcmp(argv[a], "--frames")) frames = atoi(argv[a + 1]);
    }
    bb3d_mkdirs(out);
    s = (bb3d_scene *)malloc(sizeof *s); bb3d_scene_init(s); memset(&e, 0, sizeof e);
    if (bb3d_scene_load(s, plan, &e)) { fprintf(stderr, "invalid scene %s\n", plan); return 1; }

    t_init0 = bb3d_now_ms();
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);                       /* GL context owner only: never shown */
    InitWindow(64, 64, "bb3d-r3d-offscreen");
    if (!IsWindowReady()) { printf("RESULT r3d_context FAIL no OpenGL context\n"); return 3; }
    printf("GL_VENDOR=%s\nGL_RENDERER=%s\nGL_VERSION=%s\n", (const char *)glGetString(0x1F00), (const char *)glGetString(0x1F01), (const char *)glGetString(0x1F02));
    { int maj = 0, mn = 0, cma; glGetIntegerv(0x821B, &maj); glGetIntegerv(0x821C, &mn); cma = gl_has_ext("GL_ARB_texture_cube_map_array");
      printf("GL_CONTEXT=%d.%d GL_ARB_texture_cube_map_array=%d\n", maj, mn, cma);
      if (maj * 10 + mn < 33 || (cma != 1 && maj * 10 + mn < 40)) { printf("RESULT r3d_caps FAIL (needs GL 3.3 + cube map arrays) -> CPU fallback\n"); CloseWindow(); return 5; }
      printf("RESULT r3d_caps PASS\n"); }
    R3D_SetHint(R3D_HINT_SHADOW_DIR_SIZE, 2048); R3D_SetHint(R3D_HINT_SHADOW_SPOT_SIZE, 1024);
    if (!R3D_Init(W, H)) { printf("RESULT r3d_init FAIL\n"); CloseWindow(); return 4; }
    R3D_SetAntiAliasingMode(R3D_ANTI_ALIASING_MODE_FXAA);
    { R3D_Environment *env = R3D_GetEnvironment();
      env->background.color = (Color){ 40, 44, 52, 255 };
      env->ssao.enabled = true; env->ssao.radius = 0.35f; env->ssao.intensity = 1.2f; env->ssao.sampleCount = 16;
      env->tonemap.mode = R3D_TONEMAP_ACES; env->tonemap.exposure = 1.1f; env->tonemap.white = 6.0f; }
    t_init = bb3d_now_ms() - t_init0;

    w = bb3d_world_create();
    t_sync0 = bb3d_now_ms(); bb3d_world_sync(w, s, 0, 0, NULL); t_sync = bb3d_now_ms() - t_sync0;
    ext = s->room.width > s->room.depth ? s->room.width : s->room.depth;
    printf("init_ms=%.1f sync_ms=%.2f instances=%d\n", t_init, t_sync, bb3d_world_instance_count(w));

    { /* perspective overview: identical eye/target/fov to d3dtool overview persp (yaw 28, pitch 30, k 1, fov 50) */
      bb3d_view v; v3 tg = v3make(0, s->room.indoor ? 0.3f : 1.0f, 0.9f);
      bb3d_view_orbit(&v, tg, 28, 30, s->room.indoor ? ext * 1.25f : ext * 0.75f, 50, (float)W / H);
      snprintf(path, sizeof path, "%s/persp.png", out);
      render_view(w, s, &v, camera_from(v.eye, tg, 0, 0, 50), W, H, 0, 0, 0, path, &tm);
      printf("view=persp %dx%d first_frame_ms=%.1f render_ms=%.1f readback_ms=%.2f draws=%d tris=%d\n", W, H, tm.total_ms, tm.render_ms, tm.readback_ms, tm.draws, tm.tris); }
    { bb3d_view v; v3 c = v3make(0, 0, 0.8f); float hh = ext * 1.05f * 0.5f;
      bb3d_view_iso(&v, c, ext * 1.05f, (float)W / H);
      snprintf(path, sizeof path, "%s/iso.png", out);
      render_view(w, s, &v, camera_from(v.eye, c, 0, 1, hh * 2), W, H, 0, 0, 0, path, &tm);
      printf("view=iso %dx%d render_ms=%.1f readback_ms=%.2f draws=%d\n", W, H, tm.render_ms, tm.readback_ms, tm.draws); }
    if (s->n_shots > 0) {
      bb3d_cam_state cs; int sw, sh, ci; bb3d_shot_camera(s, &s->shots[0], 0, &cs);
      if (cs.aspect < 1) { sh = shot_px; sw = (int)(shot_px * cs.aspect + 0.5f); } else { sw = shot_px; sh = (int)(shot_px / cs.aspect + 0.5f); }
      bb3d_world_sync(w, s, 0, 0, NULL);
      ci = bb3d_find_camera(s, s->shots[0].camera);
      snprintf(path, sizeof path, "%s/shot.png", out);
      { bb3d_view sv; bb3d_view_shot(&sv, &cs);
      render_view(w, s, &sv, camera_from(v3make(cs.pos[0], cs.pos[1], cs.pos[2]), v3make(cs.target[0], cs.target[1], cs.target[2]), cs.roll, 0, cs.fov_v_deg),
                  sw, sh, 1, 0, ci >= 0 ? BB3D_ENTITY(BB3D_KIND_CAMERA, ci) : 0, path, &tm); }
      printf("view=shot %dx%d render_ms=%.1f readback_ms=%.2f draws=%d\n", sw, sh, tm.render_ms, tm.readback_ms, tm.draws);
    }
    if (frames > 0) { /* orbit benchmark: N frames, camera moves every frame, no PNG (render + readback measured) */
      double *ft = (double *)malloc(sizeof(double) * frames), *rb = (double *)malloc(sizeof(double) * frames); int i, j;
      v3 tg = v3make(0, 0.3f, 0.9f);
      for (i = 0; i < frames; i++) { bb3d_view v; bb3d_view_orbit(&v, tg, 28 + i * 3.0f, 30, ext * 1.25f, 50, (float)W / H);
        render_view(w, s, &v, camera_from(v.eye, tg, 0, 0, 50), W, H, 0, 0, 0, NULL, &tm); ft[i] = tm.total_ms; rb[i] = tm.readback_ms; }
      for (i = 0; i < frames; i++) for (j = i + 1; j < frames; j++) if (ft[j] < ft[i]) { double x = ft[i]; ft[i] = ft[j]; ft[j] = x; }
      for (i = 0; i < frames; i++) for (j = i + 1; j < frames; j++) if (rb[j] < rb[i]) { double x = rb[i]; rb[i] = rb[j]; rb[j] = x; }
      printf("bench_orbit frames=%d %dx%d median_ms=%.1f p95_ms=%.1f readback_median_ms=%.2f (includes render-target create/destroy per frame)\n",
             frames, W, H, ft[frames / 2], ft[(int)(frames * 0.95)], rb[frames / 2]);
      free(ft); free(rb);
    }
    clear_lights(); free_meshes(); R3D_Close(); CloseWindow();
    bb3d_world_destroy(w); free(s);
    printf("RESULT r3d_probe PASS\n");
    return 0;
}
