/* Optional GPU renderer backend: raylib + R3D (Phase 01R-B renderer refinement). See include/director_3d_gpu.h.
 *
 * - Hidden context: raylib owns a never-shown 64x64 window purely as the OpenGL context owner.
 * - Persistent offscreen render target, recreated only when the requested size changes.
 * - GPU mirror of the CPU world: one GPU mesh per (cached bb3d_mesh, material) pair, created on first use and kept while
 *   the CPU cache keeps the mesh (mark & sweep every frame); pack materials -> R3D PBR materials + textures, cached.
 * - Z-up (Blueberry) -> Y-up (R3D) via one fixed rotation C applied to every instance transform and to the camera.
 * - Overlays and picking ids stay in the shared CPU core (bb3d_render_overlays / CPU id pass on demand).
 * - Lighting: presentation = soft daylight + ambient for overviews only; camera previews use only the shot's lights. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <r3d/r3d.h>
#include "../../include/director_3d_gpu.h"
#include "bb3d_story.h"
#include "bb3d_sys.h"
#include "bb3d_material.h"

#if defined(_WIN32)
#define GPU_EXPORT __declspec(dllexport)
#define BB3D_GLAPI __stdcall
#else
#define GPU_EXPORT __attribute__((visibility("default")))
#define BB3D_GLAPI
#endif
extern const unsigned char *BB3D_GLAPI glGetString(unsigned int name);
extern void BB3D_GLAPI glFinish(void);
extern void BB3D_GLAPI glGetIntegerv(unsigned int pname, int *data);

#define MAX_GMESH 4096
#define MAX_GMAT 128
typedef struct { const bb3d_mesh *src; int nt, nv; v3 v0, sc; int mat; R3D_Mesh gpu; int tris; int used; size_t bytes; } gmesh;
typedef struct { const bb3d_matlib *lib; int idx1; int room; R3D_Material m; int has_tex[3]; int used; } gmat;
struct bb3d_gpu {
    RenderTexture2D rt; int rw, rh;
    gmesh *mesh; int nmesh;
    gmat mat[MAX_GMAT]; int nmat;
    R3D_Light lights[64]; int nl;
    size_t vram_est;
    int frame;
};

/* ------------------------------------------------------------------ safe capability precheck (before raylib) */
#if defined(_WIN32)
#include <windows.h>
static int precheck_impl(bb3d_gpu_caps *c, char *err, size_t ec) {
    WNDCLASSA wc; HWND h; HDC dc; PIXELFORMATDESCRIPTOR pfd; int pf; HGLRC rc; const char *ver, *ext; int ok = -1;
    memset(&wc, 0, sizeof wc); wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "bb3d_gpu_probe";
    RegisterClassA(&wc);
    h = CreateWindowA("bb3d_gpu_probe", "", WS_OVERLAPPEDWINDOW, 0, 0, 16, 16, NULL, NULL, wc.hInstance, NULL);
    if (!h) { snprintf(err, ec, "probe window failed"); return -1; }
    dc = GetDC(h); memset(&pfd, 0, sizeof pfd); pfd.nSize = sizeof pfd; pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.cDepthBits = 24;
    pf = ChoosePixelFormat(dc, &pfd);
    if (pf && SetPixelFormat(dc, pf, &pfd) && (rc = wglCreateContext(dc)) != NULL) {
        if (wglMakeCurrent(dc, rc)) {
            const char *vn = (const char *)glGetString(0x1F00), *rn = (const char *)glGetString(0x1F01);
            ver = (const char *)glGetString(0x1F02); ext = (const char *)glGetString(0x1F03);
            snprintf(c->vendor, sizeof c->vendor, "%s", vn ? vn : "?"); snprintf(c->renderer, sizeof c->renderer, "%s", rn ? rn : "?");
            snprintf(c->version, sizeof c->version, "%s", ver ? ver : "?");
            if (ver) sscanf(ver, "%d.%d", &c->gl_major, &c->gl_minor);
            c->cube_map_array = (ext && strstr(ext, "GL_ARB_texture_cube_map_array")) || c->gl_major * 10 + c->gl_minor >= 40;
            c->software = rn && (strstr(rn, "GDI Generic") || strstr(rn, "llvmpipe") || strstr(rn, "softpipe") || strstr(rn, "Basic Render"));
            if (c->gl_major * 10 + c->gl_minor < 33) snprintf(err, ec, "OpenGL %d.%d < 3.3 (%s)", c->gl_major, c->gl_minor, c->renderer);
            else if (!c->cube_map_array) snprintf(err, ec, "GL_ARB_texture_cube_map_array missing (%s)", c->renderer);
            else ok = 0;
            wglMakeCurrent(NULL, NULL);
        } else snprintf(err, ec, "wglMakeCurrent failed");
        wglDeleteContext(rc);
    } else snprintf(err, ec, "no OpenGL pixel format / context (no GL driver)");
    ReleaseDC(h, dc); DestroyWindow(h); UnregisterClassA("bb3d_gpu_probe", wc.hInstance);
    return ok;
}
#else
static int precheck_impl(bb3d_gpu_caps *c, char *err, size_t ec) {
    /* Linux/X11 (development only): raylib's GLFW reports failure without crashing; the real check runs after init. */
    (void)c; if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) { snprintf(err, ec, "no display"); return -1; }
    return 0;
}
#endif
static int gpu_precheck(bb3d_gpu_caps *c, char *err, size_t ec) { memset(c, 0, sizeof *c); if (err && ec) err[0] = 0; return precheck_impl(c, err, ec); }

/* ------------------------------------------------------------------ helpers */
static Vector3 cva(const float *p) { return (Vector3){ p[0], p[2], -p[1] }; }
static int8_t sn8(float f) { if (f > 1) f = 1; if (f < -1) f = -1; return (int8_t)lrintf(f * 127.0f); }
static float lin(float c) { return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }
static uint16_t f16(float f) {   /* float -> IEEE half (UVs) */
    union { float f; uint32_t u; } v; uint32_t s, e, m; v.f = f; s = (v.u >> 16) & 0x8000; e = (v.u >> 23) & 0xff; m = v.u & 0x7fffff;
    if (e == 0xff) return (uint16_t)(s | 0x7c00 | (m ? 0x200 : 0));
    { int ne = (int)e - 127 + 15; if (ne >= 31) return (uint16_t)(s | 0x7c00); if (ne <= 0) return (uint16_t)s; return (uint16_t)(s | (ne << 10) | (m >> 13)); }
}
static Matrix to_rl(m4 a) { Matrix r;
    r.m0 = a.m[0]; r.m1 = a.m[1]; r.m2 = a.m[2]; r.m3 = a.m[3]; r.m4 = a.m[4]; r.m5 = a.m[5]; r.m6 = a.m[6]; r.m7 = a.m[7];
    r.m8 = a.m[8]; r.m9 = a.m[9]; r.m10 = a.m[10]; r.m11 = a.m[11]; r.m12 = a.m[12]; r.m13 = a.m[13]; r.m14 = a.m[14]; r.m15 = a.m[15]; return r; }
static m4 conv_m4(void) { m4 c; memset(&c, 0, sizeof c); c.m[0] = 1; c.m[6] = -1; c.m[9] = 1; c.m[15] = 1; return c; }
static int m4inv(m4 a, m4 *o) {   /* general 4x4 inverse */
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
    det = m[0]*inv[0]+m[1]*inv[4]+m[2]*inv[8]+m[3]*inv[12];
    if (fabsf(det) < 1e-20f) return -1;
    for (i = 0; i < 16; i++) o->m[i] = inv[i] / det;
    return 0;
}
/* camera from the same bb3d_view the CPU renderer uses (identical framing by construction) */
static R3D_Camera camera_from_view(const bb3d_view *v) {
    R3D_Camera c = R3D_CAMERA_BASE; m4 iv, cw;
    if (m4inv(v->view, &iv)) iv = v->view;
    cw = m4mul(conv_m4(), iv);
    c.position = (Vector3){ cw.m[12], cw.m[13], cw.m[14] };
    { Matrix r = to_rl(cw); r.m12 = r.m13 = r.m14 = 0; c.rotation = QuaternionNormalize(QuaternionFromMatrix(r)); }
    if (v->ortho) { c.projection = R3D_PROJECTION_ORTHOGRAPHIC; c.fovy = 2.0 / v->proj.m[5]; c.nearPlane = 0.5; c.farPlane = 200.0; }
    else { c.projection = R3D_PROJECTION_PERSPECTIVE; c.fovy = 2.0 * atan(1.0 / v->proj.m[5]) * RAD2DEG; c.nearPlane = 0.05; c.farPlane = 300.0; }
    return c;
}

/* ------------------------------------------------------------------ materials */
static gmat *get_mat(bb3d_gpu *g, const bb3d_matlib *lib, int idx1, int room) {
    int i; gmat *gm; const bb3d_material *pm = bb3d_matlib_get(lib, idx1); char path[800];
    for (i = 0; i < g->nmat; i++) if (g->mat[i].lib == lib && g->mat[i].idx1 == (pm ? idx1 : 0) && g->mat[i].room == room) { g->mat[i].used = g->frame; return &g->mat[i]; }
    if (g->nmat >= MAX_GMAT) return &g->mat[0];
    gm = &g->mat[g->nmat++]; memset(gm, 0, sizeof *gm); gm->lib = lib; gm->idx1 = pm ? idx1 : 0; gm->room = room; gm->used = g->frame;
    gm->m = R3D_MATERIAL_BASE;
    gm->m.cullMode = room ? R3D_CULL_BACK : R3D_CULL_NONE;
    gm->m.orm.roughness = room ? 0.85f : 0.6f;
    if (pm) {
        gm->m.orm.roughness = pm->roughness; gm->m.orm.metalness = pm->metallic;
        if (pm->tex_path[0]) { bb3d_join(path, sizeof path, lib->dir, pm->tex_path); gm->m.albedo = R3D_LoadAlbedoMap(path, WHITE); gm->has_tex[0] = gm->m.albedo.texture.id != 0;
                               if (gm->has_tex[0]) g->vram_est += (size_t)gm->m.albedo.texture.width * gm->m.albedo.texture.height * 4 * 4 / 3; }
        if (pm->orm_path[0]) { bb3d_join(path, sizeof path, lib->dir, pm->orm_path); gm->m.orm = R3D_LoadOrmMap(path, 1.0f, 1.0f, pm->metallic > 0.5f ? 1.0f : 0.0f, 0.5f); gm->has_tex[1] = gm->m.orm.texture.id != 0;
                               if (gm->has_tex[1]) g->vram_est += (size_t)gm->m.orm.texture.width * gm->m.orm.texture.height * 4 * 4 / 3; }
        if (pm->nrm_path[0]) { bb3d_join(path, sizeof path, lib->dir, pm->nrm_path); gm->m.normal = R3D_LoadNormalMap(path, pm->normal_scale); gm->has_tex[2] = gm->m.normal.texture.id != 0;
                               if (gm->has_tex[2]) g->vram_est += (size_t)gm->m.normal.texture.width * gm->m.normal.texture.height * 4 * 4 / 3; }
        if (pm->opacity < 0.99f) { gm->m.transparencyMode = R3D_TRANSPARENCY_ALPHA; gm->m.cullMode = R3D_CULL_NONE; gm->m.orm.roughness = 0.05f; }
        if (pm->emissive > 0) gm->m.unlit = true;
    }
    return gm;
}
static void free_mat(gmat *gm) {
    if (gm->has_tex[0]) R3D_UnloadAlbedoMap(gm->m.albedo);
    if (gm->has_tex[1]) R3D_UnloadOrmMap(gm->m.orm);
    if (gm->has_tex[2]) R3D_UnloadNormalMap(gm->m.normal);
    memset(gm->has_tex, 0, sizeof gm->has_tex);
}

/* ------------------------------------------------------------------ meshes: one GPU mesh per (bb3d mesh, material) */
static int upload_part(bb3d_gpu *g, const bb3d_mesh *m, const bb3d_matlib *lib, int mat, v3 scale, gmesh *out) {
    int t, k, n = 0; R3D_MeshData d; const bb3d_material *pm = bb3d_matlib_get(lib, mat);
    int textured = pm && pm->tex_path[0] != 0; float opac = pm ? pm->opacity : 1.0f;
    for (t = 0; t < m->nt; t++) if ((m->tmat ? m->tmat[t] : 0) == mat && !(mat == 0 && m->emis[t] && 0)) n++;
    if (!n) return -1;
    d = R3D_LoadMeshData(n * 3, 0); d.vertexCount = n * 3;   /* R3D_LoadMeshData only sets the capacity */
    for (t = 0, n = 0; t < m->nt; t++) {
        v3 p[3], fn; float uv[6] = {0, 0, 0, 0, 0, 0}; v3 tg = v3make(1, 0, 0);
        if ((m->tmat ? m->tmat[t] : 0) != mat) continue;
        for (k = 0; k < 3; k++) p[k] = m->v[m->idx[t * 3 + k]];
        fn = v3norm(v3cross(v3sub(p[1], p[0]), v3sub(p[2], p[0])));
        if (pm) {
            if (m->uv) for (k = 0; k < 3; k++) { uv[k * 2] = m->uv[m->idx[t * 3 + k] * 2]; uv[k * 2 + 1] = m->uv[m->idx[t * 3 + k] * 2 + 1]; }
            else bb3d_tri_box_uv(m, t, scale, pm->tile, uv);
            {   /* per-triangle tangent from UV derivatives (normal maps) */
                v3 e1 = v3sub(p[1], p[0]), e2 = v3sub(p[2], p[0]); float du1 = uv[2] - uv[0], dv1 = uv[3] - uv[1], du2 = uv[4] - uv[0], dv2 = uv[5] - uv[1], r = du1 * dv2 - du2 * dv1;
                if (fabsf(r) > 1e-12f) tg = v3norm(v3scale(v3sub(v3scale(e1, dv2), v3scale(e2, dv1)), 1.0f / r));
            }
        }
        for (k = 0; k < 3; k++) {
            R3D_Vertex *vx = &d.vertices[n * 3 + k]; v3 nn = m->n ? m->n[m->idx[t * 3 + k]] : fn; float c[3]; int q;
            memset(vx, 0, sizeof *vx);
            vx->position = (Vector3){ p[k].x, p[k].y, p[k].z };          /* object space stays Z-up: C * xf converts */
            vx->normal[0] = sn8(nn.x); vx->normal[1] = sn8(nn.y); vx->normal[2] = sn8(nn.z);
            vx->tangent[0] = sn8(tg.x); vx->tangent[1] = sn8(tg.y); vx->tangent[2] = sn8(tg.z); vx->tangent[3] = 127;
            vx->texcoord[0] = f16(uv[k * 2]); vx->texcoord[1] = f16(1.0f - uv[k * 2 + 1]);
            for (q = 0; q < 3; q++) { c[q] = lin(m->col[t * 3 + q] / 255.0f); if (textured) c[q] = fminf(1.0f, c[q] / 0.80f); }   /* detail texture mean 0.80 */
            vx->color = (Color){ (unsigned char)lrintf(c[0] * 255), (unsigned char)lrintf(c[1] * 255), (unsigned char)lrintf(c[2] * 255), (unsigned char)lrintf(opac * 255) };
        }
        n++;
    }
    out->gpu = R3D_LoadMesh(R3D_PRIMITIVE_TRIANGLES, d, NULL); R3D_UnloadMeshData(d);
    if (!R3D_IsMeshValid(out->gpu)) return -1;
    out->tris = n; out->bytes = (size_t)n * 3 * sizeof(R3D_Vertex); g->vram_est += out->bytes;
    return 0;
}
static gmesh *get_mesh(bb3d_gpu *g, const bb3d_mesh *m, const bb3d_matlib *lib, int mat, v3 scale) {
    int i; gmesh *gm;
    for (i = 0; i < g->nmesh; i++) { gm = &g->mesh[i];
        if (gm->src == m && gm->nt == m->nt && gm->nv == m->nv && gm->mat == mat && (mat == 0 || m->uv || (gm->sc.x == scale.x && gm->sc.y == scale.y && gm->sc.z == scale.z)) && gm->v0.x == m->v[0].x && gm->v0.y == m->v[0].y && gm->v0.z == m->v[0].z) { gm->used = g->frame; return gm->tris ? gm : NULL; } }
    if (g->nmesh >= MAX_GMESH) return NULL;
    gm = &g->mesh[g->nmesh]; memset(gm, 0, sizeof *gm);
    gm->src = m; gm->nt = m->nt; gm->nv = m->nv; gm->v0 = m->v[0]; gm->sc = scale; gm->mat = mat; gm->used = g->frame;
    if (upload_part(g, m, lib, mat, scale, gm)) gm->tris = 0;
    g->nmesh++;
    return gm->tris ? gm : NULL;
}
static void sweep(bb3d_gpu *g, int keep_frames) {
    int i;
    for (i = 0; i < g->nmesh; ) {
        if (g->frame - g->mesh[i].used > keep_frames) { if (g->mesh[i].tris) { R3D_UnloadMesh(g->mesh[i].gpu); g->vram_est -= g->mesh[i].bytes; } g->mesh[i] = g->mesh[--g->nmesh]; }
        else i++;
    }
}

/* ------------------------------------------------------------------ lights */
static void clear_lights(bb3d_gpu *g) { int i; for (i = 0; i < g->nl; i++) R3D_DestroyLight(g->lights[i]); g->nl = 0; }
static void add_scene_lights(bb3d_gpu *g, const bb3d_scene *s, int shot, float scale) {
    int i; const bb3d_shot *sh = shot >= 0 && shot < s->n_shots ? &s->shots[shot] : NULL;
    for (i = 0; i < s->n_lights && g->nl < 60; i++) {
        const bb3d_light *l = &s->lights[i]; R3D_Light id;
        if (!bb3d_shot_light_on(s, sh, i) || l->intensity <= 0) continue;
        if (l->type == BB3D_LIGHT_POINT || !strcmp(l->kind, "pendant") || !strcmp(l->kind, "lamp")) {
            id = R3D_CreateLight(R3D_LIGHT_OMNI); R3D_SetLightPosition(id, cva(l->pos)); R3D_SetLightRange(id, 6.0f);
        } else if (l->type == BB3D_LIGHT_SUN) {
            id = R3D_CreateLight(R3D_LIGHT_DIR); R3D_SetLightDirection(id, Vector3Normalize(Vector3Subtract(cva(l->target), cva(l->pos))));
        } else {
            float cone = l->cone_deg > 5 ? l->cone_deg : 60.0f;
            id = R3D_CreateLight(R3D_LIGHT_SPOT); R3D_SetLightTarget(id, cva(l->pos), cva(l->target));
            R3D_SetLightAngle(id, cone * 0.35f, cone * 0.5f); R3D_SetLightRange(id, 8.0f);
        }
        R3D_SetLightTemperature(id, l->color_temp_k > 1000 ? l->color_temp_k : 5600);
        R3D_SetLightEnergy(id, l->intensity * scale);
        if (l->origin == 0) { R3D_EnableShadow(id); R3D_SetShadowSoftness(id, 4.0f); }
        R3D_EnableLight(id); g->lights[g->nl++] = id;
    }
}

/* ------------------------------------------------------------------ lifecycle */
static bb3d_gpu *gpu_create(int w, int h, char *err, size_t ec) {
    bb3d_gpu *g; int maj = 0, mn = 0;
    if (err && ec) err[0] = 0;
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(64, 64, "bb3d-gpu");
    if (!IsWindowReady()) { snprintf(err, ec, "no OpenGL context"); return NULL; }
    glGetIntegerv(0x821B, &maj); glGetIntegerv(0x821C, &mn);
    if (maj * 10 + mn < 33) { snprintf(err, ec, "OpenGL %d.%d < 3.3", maj, mn); CloseWindow(); return NULL; }
    R3D_SetHint(R3D_HINT_SHADOW_DIR_SIZE, 2048); R3D_SetHint(R3D_HINT_SHADOW_SPOT_SIZE, 1024);
    if (!R3D_Init(w, h)) { snprintf(err, ec, "R3D_Init failed"); CloseWindow(); return NULL; }
    g = (bb3d_gpu *)calloc(1, sizeof *g);
    g->mesh = (gmesh *)calloc(MAX_GMESH, sizeof(gmesh));
    if (!g || !g->mesh) { if (g) free(g); R3D_Close(); CloseWindow(); snprintf(err, ec, "out of memory"); return NULL; }
    R3D_SetAntiAliasingMode(R3D_ANTI_ALIASING_MODE_FXAA);
    R3D_SetTextureWrap(TEXTURE_WRAP_REPEAT);            /* tiling materials (default wrap clamps -> streaks) */
    R3D_SetTextureFilter(TEXTURE_FILTER_TRILINEAR);
    { R3D_Environment *env = R3D_GetEnvironment();
      env->background.color = (Color){ 40, 44, 52, 255 };
      env->ssao.enabled = true; env->ssao.radius = 0.35f; env->ssao.intensity = 1.2f; env->ssao.sampleCount = 16;
      env->tonemap.mode = R3D_TONEMAP_ACES; env->tonemap.exposure = 1.1f; env->tonemap.white = 6.0f; }
    return g;
}
static void gpu_trim(bb3d_gpu *g) {
    int i; if (!g) return;
    for (i = 0; i < g->nmesh; i++) if (g->mesh[i].tris) R3D_UnloadMesh(g->mesh[i].gpu);
    g->nmesh = 0;
    for (i = 0; i < g->nmat; i++) free_mat(&g->mat[i]);
    g->nmat = 0; g->vram_est = 0;
}
static int gpu_live(const bb3d_gpu *g) {
    int i, n = 0; if (!g) return 0;
    for (i = 0; i < g->nmesh; i++) n += g->mesh[i].tris > 0;
    for (i = 0; i < g->nmat; i++) n += 1 + g->mat[i].has_tex[0] + g->mat[i].has_tex[1] + g->mat[i].has_tex[2];
    return n + (g->rw > 0) + g->nl;
}
static void gpu_destroy(bb3d_gpu *g) {
    if (!g) return;
    clear_lights(g); gpu_trim(g);
    if (g->rw) UnloadRenderTexture(g->rt);
    free(g->mesh); free(g);
    R3D_Close(); CloseWindow();
}

/* ------------------------------------------------------------------ render */
static int draw_frame(bb3d_gpu *g, bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, int presentation, int W, int H, bb3d_frame *out, bb3d_gpu_stats *st) {
    const bb3d_matlib *lib = bb3d_world_materials(w); m4 C = conv_m4(); double t0, t1, t2, t3; int i, n, y; bb3d_gpu_stats S;
    R3D_Environment *env = R3D_GetEnvironment();
    memset(&S, 0, sizeof S); g->frame++;
    if (g->rw != W || g->rh != H) {                        /* persistent target: recreated only on resize */
        if (g->rw) UnloadRenderTexture(g->rt);
        g->rt = LoadRenderTexture(W, H); g->rw = W; g->rh = H; S.target_recreated = 1;
        if (!IsRenderTextureValid(g->rt)) { g->rw = g->rh = 0; return -1; }
        R3D_SetResolution(W, H);
    }
    if (!out->rgba || out->w != W || out->h != H) { bb3d_frame_free(out); if (bb3d_frame_alloc(out, W, H)) return -1; }
    R3D_SetAntiAliasingMode((o->flags & BB3D_DRAW_QUALITY) ? R3D_ANTI_ALIASING_MODE_SMAA : R3D_ANTI_ALIASING_MODE_FXAA);
    clear_lights(g);
    if (presentation) {
        R3D_Light sun = R3D_CreateLight(R3D_LIGHT_DIR);
        R3D_SetLightDirection(sun, Vector3Normalize((Vector3){ -0.45f, -1.0f, -0.35f }));
        R3D_SetLightTemperature(sun, 6200); R3D_SetLightEnergy(sun, 1.4f);
        if (o->flags & BB3D_DRAW_SHADOWS) { R3D_EnableShadow(sun); R3D_SetShadowSoftness(sun, 6.0f); }
        R3D_EnableLight(sun); g->lights[g->nl++] = sun;
        env->ambient.color = (Color){ 228, 233, 240, 255 }; env->ambient.energy = 0.45f;
        add_scene_lights(g, s, o->shot, 0.8f);
    } else {
        env->ambient.color = (Color){ 235, 232, 225, 255 }; env->ambient.energy = 0.22f;
        add_scene_lights(g, s, o->shot, 1.6f);
    }
    t0 = bb3d_now_ms();
    { R3D_View v; memset(&v, 0, sizeof v); v.camera = camera_from_view(&o->view); v.target = g->rt;
      R3D_BeginPro(v);
      n = bb3d_world_instance_count(w);
      for (i = 0; i < n; i++) {
          const bb3d_mesh *m; int mid, kind, t, mats[64], nm = 0, q; m4 xf; uint32_t e; v3 sc; Matrix X;
          bb3d_world_instance(w, i, &m, &mid, &xf, &e);
          if (!m || m->nt == 0) continue;
          kind = BB3D_ENTITY_KIND(e);
          if (kind == BB3D_KIND_LIGHT && !(o->flags & BB3D_DRAW_FIXTURES)) continue;
          if (kind == BB3D_KIND_CAMERA && (!(o->flags & BB3D_DRAW_CAMERAS) || BB3D_ENTITY_INDEX(e) == o->exclude_camera)) continue;
          if (bb3d_entity_wall_hidden(s, &o->view, e)) continue;
          sc = v3make(v3len(v3make(xf.m[0], xf.m[1], xf.m[2])), v3len(v3make(xf.m[4], xf.m[5], xf.m[6])), v3len(v3make(xf.m[8], xf.m[9], xf.m[10])));
          X = to_rl(m4mul(C, xf));
          if (m->tmat && lib) { for (t = 0; t < m->nt && nm < 64; t++) { for (q = 0; q < nm && mats[q] != m->tmat[t]; q++) {} if (q == nm) mats[nm++] = m->tmat[t]; } }
          else mats[nm++] = 0;
          for (q = 0; q < nm; q++) {
              gmesh *gm = get_mesh(g, m, lib, mats[q], sc); gmat *ma;
              if (!gm) continue;
              ma = get_mat(g, lib, mats[q], e == BB3D_ENTITY(BB3D_KIND_ROOM, 1));
              R3D_DrawMeshPro(gm->gpu, ma->m, X);
              S.draws++; S.tris += gm->tris;
          }
      }
      R3D_End(); }
    rlDrawRenderBatchActive(); glFinish();
    t1 = bb3d_now_ms();
    { Image img = LoadImageFromTexture(g->rt.texture);    /* GPU -> CPU readback */
      t2 = bb3d_now_ms();
      ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
      for (y = 0; y < H; y++) memcpy(out->rgba + (size_t)y * W * 4, (uint8_t *)img.data + (size_t)(H - 1 - y) * W * 4, (size_t)W * 4);
      UnloadImage(img); }
    for (i = 0; i < W * H; i++) { out->depth[i] = 1.0f; out->ids[i] = 0; }   /* ids: CPU pick pass on demand */
    bb3d_render_overlays(w, s, o, out);
    t3 = bb3d_now_ms();
    sweep(g, 120);
    S.render_ms = t1 - t0; S.readback_ms = t2 - t1; S.overlay_ms = t3 - t2; S.total_ms = t3 - t0;
    S.meshes_live = 0; for (i = 0; i < g->nmesh; i++) S.meshes_live += g->mesh[i].tris > 0;
    S.materials_live = g->nmat; for (i = 0; i < g->nmat; i++) S.textures_live += g->mat[i].has_tex[0] + g->mat[i].has_tex[1] + g->mat[i].has_tex[2];
    S.target_w = W; S.target_h = H; S.vram_est_bytes = g->vram_est + (size_t)W * H * 4 * 6;
    if (st) *st = S;
    return 0;
}
static int gpu_render(bb3d_gpu *g, bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, int presentation, bb3d_frame *out, bb3d_gpu_stats *st) {
    int W = out->w > 0 ? out->w : 1280, H = out->h > 0 ? out->h : 720;
    if (!g) return -1;
    return draw_frame(g, w, s, o, presentation, W, H, out, st);
}
static int gpu_render_shot(bb3d_gpu *g, bb3d_world *w, const bb3d_scene *s, int shot, float t, int long_px, unsigned extra, bb3d_frame *out, bb3d_gpu_stats *st) {
    bb3d_render_opts o; bb3d_cam_state cs; int W, H;
    if (!g || shot < 0 || shot >= s->n_shots) return -1;
    bb3d_shot_camera(s, &s->shots[shot], t, &cs);
    if (cs.aspect < 1) { H = long_px; W = (int)(long_px * cs.aspect + 0.5f); } else { W = long_px; H = (int)(long_px / cs.aspect + 0.5f); }
    bb3d_world_sync(w, s, shot, t, NULL);
    memset(&o, 0, sizeof o); bb3d_view_shot(&o.view, &cs);
    o.flags = BB3D_DRAW_SHOT | extra; o.shot = shot; o.time_s = t; o.exclude_camera = bb3d_find_camera(s, s->shots[shot].camera);
    return draw_frame(g, w, s, &o, 0, W, H, out, st);
}

static const bb3d_gpu_backend BACKEND = {
    BB3D_GPU_API_VERSION, "r3d-0.11.0+raylib-c1ab645",
    gpu_precheck, gpu_create, gpu_render, gpu_render_shot, gpu_trim, gpu_live, gpu_destroy
};
GPU_EXPORT const bb3d_gpu_backend *bb3d_gpu_get_backend(void) { return &BACKEND; }
