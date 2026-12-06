/* d3dtool — headless CLI for the Director 3D spike: validation, rendering, storyboard/GLB export,
 * self-tests, simulated AI workflow, measurements, module load/unload and external engine adapters.
 * Prints machine-readable "RESULT <name> PASS|FAIL|NOT_RUN <detail>" lines for CI. */
#include "../src/core/bb3d_scene.h"
#include "../src/core/bb3d_render.h"
#include "../src/core/bb3d_story.h"
#include "../src/core/bb3d_material.h"
#include "../src/core/bb3d_glb.h"
#include "../src/core/bb3d_assets.h"
#include "../src/core/bb3d_revise.h"
#include "../src/core/bb3d_adapters.h"
#include "../src/core/bb3d_proc.h"
#include "../src/core/bb3d_sys.h"
#include "../src/core/bb3d_json.h"
#include "../include/director_3d_api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

static int g_fail = 0, g_pass = 0, g_notrun = 0;
static FILE *g_json = NULL; static int g_json_n = 0;
static void result(const char *name, int status, const char *fmt, ...) {
    char d[600]; va_list ap; const char *st = status > 0 ? "PASS" : status == 0 ? "FAIL" : "NOT_RUN";
    va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("RESULT %-34s %-7s %s\n", name, st, d); fflush(stdout);
    if (status > 0) g_pass++; else if (status == 0) g_fail++; else g_notrun++;
    if (g_json) {
        bj_writer w; bjw_init(&w); w.depth = 1; w.need_comma[1] = g_json_n > 0;
        bjw_obj_begin(&w, NULL); bjw_str(&w, "test", name); bjw_str(&w, "status", st); bjw_str(&w, "detail", d); bjw_obj_end(&w);
        if (w.buf) fputs(w.buf, g_json);
        bjw_free(&w); g_json_n++;
    }
}


static bb3d_scene *scene_alloc(void) { bb3d_scene *s = (bb3d_scene *)malloc(sizeof *s); if (s) bb3d_scene_init(s); return s; }
static int load_or_report(bb3d_scene *s, const char *path) {
    bb3d_errors e; int i;
    if (bb3d_scene_load(s, path, &e)) { fprintf(stderr, "%s: invalid scene (%d problems)\n", path, e.n); for (i = 0; i < e.n; i++) fprintf(stderr, "  - %s\n", e.msg[i]); return -1; }
    return 0;
}
static int shot_index(const bb3d_scene *s, const char *arg) {
    int i = bb3d_find_shot(s, arg);
    if (i >= 0) return i;
    i = atoi(arg); return i >= 0 && i < s->n_shots ? i : -1;
}

/* ------------------------------------------------------------------ simple commands */
static int cmd_validate(int argc, char **argv) {
    int i, bad = 0;
    for (i = 0; i < argc; i++) {
        bb3d_scene *s = scene_alloc(); bb3d_errors e; int k;
        if (bb3d_scene_load(s, argv[i], &e)) { printf("INVALID %s\n", argv[i]); for (k = 0; k < e.n; k++) printf("  - %s\n", e.msg[k]); bad++; }
        else printf("VALID   %s  scene=%s rev=%d objects=%d actors=%d lights=%d cameras=%d shots=%d hash=%016llx\n", argv[i], s->scene_id, s->revision,
                    s->n_objects, s->n_actors, s->n_lights, s->n_cameras, s->n_shots, (unsigned long long)bb3d_scene_hash(s));
        free(s);
    }
    return bad ? 1 : 0;
}
static int cmd_reframe(const char *in, const char *out) {
    bb3d_scene *s = scene_alloc(); int i;
    if (load_or_report(s, in)) return 1;
    for (i = 0; i < s->n_shots; i++) if (s->shots[i].framing != BB3D_FRAMING_CUSTOM) bb3d_apply_framing(s, i, s->shots[i].framing);
    if (bb3d_scene_save(s, out)) { fprintf(stderr, "cannot write %s\n", out); return 1; }
    printf("reframed %d shots -> %s\n", s->n_shots, out); free(s); return 0;
}
static const struct bb3d_matlib *g_matlib = NULL;   /* --materials=<pack dir>: optional material pack */
static bb3d_world *tool_world(void) { bb3d_world *w = bb3d_world_create(); if (w && g_matlib) bb3d_world_set_materials(w, g_matlib); return w; }
static unsigned g_quality = 0;   /* BB3D_DRAW_QUALITY when --quality is given */
static int g_no_guides = 0, g_location_only = 0, g_clean = 0;   /* --clean: overviews without editor overlays (visual comparisons) */
static float g_yaw = 28, g_pitch = 30, g_distk = 1;   /* --yaw=D --pitch=D --dist=K for perspective overviews */   /* --no-guides, --location-only (photo comparisons: drop the shot plan's people and equipment) */
static void strip_plan(bb3d_scene *s) {
    int i, n;
    if (!g_location_only) return;
    s->n_actors = 0;
    for (i = 0, n = 0; i < s->n_lights; i++) if (s->lights[i].origin) s->lights[n++] = s->lights[i];
    s->n_lights = n;
    for (i = 0, n = 0; i < s->n_objects; i++) if (s->objects[i].origin) s->objects[n++] = s->objects[i];
    s->n_objects = n;
    for (i = 0; i < s->n_cameras; i++) if (!s->cameras[i].origin) s->cameras[i].body[0] = 0;
    for (i = 0; i < s->n_shots; i++) { s->shots[i].n_lights = 0; if (bb3d_find_actor(s, s->shots[i].subject) >= 0) s->shots[i].subject[0] = 0; }
}
static int cmd_render(const char *path, const char *shot, float t, const char *out, int long_px) {
    bb3d_scene *s = scene_alloc(); bb3d_world *w = tool_world(); bb3d_frame f; int si; char dir[600];
    memset(&f, 0, sizeof f);
    if (load_or_report(s, path)) return 1;
    strip_plan(s);
    si = shot_index(s, shot); if (si < 0) { fprintf(stderr, "unknown shot %s\n", shot); return 1; }
    bb3d_dirname(dir, sizeof dir, path); bb3d_world_set_base_dir(w, dir);
    if (bb3d_render_shot(w, s, si, t, long_px, (g_no_guides ? 0 : BB3D_DRAW_SAFE_GUIDES) | g_quality, &f) || bb3d_png_write(out, &f)) { fprintf(stderr, "render failed\n"); return 1; }
    printf("wrote %s (%dx%d) pixel_hash=%016llx\n", out, f.w, f.h, (unsigned long long)bb3d_frame_hash(&f));
    bb3d_frame_free(&f); bb3d_world_destroy(w); free(s); return 0;
}
static int render_overview(bb3d_world *w, const bb3d_scene *s, const char *mode, int W, int H, int shot, uint32_t sel, bb3d_frame *f) {
    bb3d_render_opts o; float ext = (s->room.width > s->room.depth ? s->room.width : s->room.depth);
    memset(&o, 0, sizeof o);
    if (!f->rgba || f->w != W || f->h != H) { bb3d_frame_free(f); if (bb3d_frame_alloc(f, W, H)) return -1; }
    if (!strcmp(mode, "top")) bb3d_view_top(&o.view, v3make(0, 0, 0), ext + 0.5f, (float)W / H);
    else if (!strcmp(mode, "iso")) bb3d_view_iso(&o.view, v3make(0, 0, 0.8f), ext * 1.05f, (float)W / H);
    else bb3d_view_orbit(&o.view, v3make(0, s->room.indoor ? 0.3f : 1.0f, 0.9f), g_yaw, g_pitch, (s->room.indoor ? ext * 1.25f : ext * 0.75f) * g_distk, 50, (float)W / H);
    o.flags = (g_clean ? (BB3D_DRAW_FIXTURES | BB3D_DRAW_CAMERAS | BB3D_DRAW_SHADOWS) : BB3D_DRAW_OVERVIEW) | g_quality; o.shot = shot; o.exclude_camera = -1; o.selected = sel;
    bb3d_world_sync(w, s, shot, 0, NULL);
    bb3d_render(w, s, &o, f);
    return 0;
}
static int cmd_overview(const char *path, const char *out, const char *mode, int W, int H, int shot) {
    bb3d_scene *s = scene_alloc(); bb3d_world *w = tool_world(); bb3d_frame f; memset(&f, 0, sizeof f);
    if (load_or_report(s, path)) return 1;
    strip_plan(s);
    if (render_overview(w, s, mode, W, H, shot, 0, &f) || bb3d_png_write(out, &f)) return 1;
    printf("wrote %s\n", out); bb3d_frame_free(&f); bb3d_world_destroy(w); free(s); return 0;
}
static int cmd_storyboard(const char *path, const char *dir) {
    bb3d_scene *s = scene_alloc(); bb3d_world *w = tool_world(); bb3d_story_result r; double t0;
    if (load_or_report(s, path)) return 1;
    t0 = bb3d_now_ms();
    if (bb3d_storyboard_export(w, s, dir, &r)) { fprintf(stderr, "storyboard failed\n"); return 1; }
    printf("storyboard %s: %d files in %.1f ms, sheet %s\n", s->scene_id, r.frames_written, bb3d_now_ms() - t0, r.sheet_path);
    bb3d_world_destroy(w); free(s); return 0;
}
static int cmd_export_glb(const char *path, const char *out, const char *shot) {
    bb3d_scene *s = scene_alloc(); bb3d_world *w = tool_world(); int si = 0; bb3d_glb_info gi; char err[200];
    if (load_or_report(s, path)) return 1;
    if (shot) si = shot_index(s, shot);
    bb3d_world_sync(w, s, si, 0, NULL);
    if (bb3d_glb_export(out, s, w, si)) { fprintf(stderr, "export failed\n"); return 1; }
    if (bb3d_glb_inspect(out, &gi, err, sizeof err)) { fprintf(stderr, "re-read failed: %s\n", err); return 1; }
    printf("wrote %s: nodes=%d meshes=%d tris=%d cameras=%d lights=%d bytes=%lld\n", out, gi.nodes, gi.meshes, gi.triangles, gi.cameras, gi.lights, bb3d_file_size(out));
    bb3d_world_destroy(w); free(s); return 0;
}
static int cmd_inspect_glb(const char *path) {
    bb3d_glb_info gi; char err[200];
    if (bb3d_glb_inspect(path, &gi, err, sizeof err)) { printf("INVALID %s: %s\n", path, err); return 1; }
    printf("{\"file\":\"%s\",\"nodes\":%d,\"meshes\":%d,\"primitives\":%d,\"triangles\":%d,\"instanced_triangles\":%d,\"materials\":%d,\"cameras\":%d,\"lights\":%d,\"skins\":%d,\"animations\":%d,"
           "\"primitives_with_normals\":%d,\"imported_with_authored_normals\":%d,\"normal_vs_face_mean_deg\":%.2f,\"bbox_zup\":[[%.3f,%.3f,%.3f],[%.3f,%.3f,%.3f]]}\n", path, gi.nodes, gi.meshes, gi.primitives, gi.triangles, gi.instanced_triangles, gi.materials, gi.cameras, gi.lights, gi.skins, gi.animations,
           gi.primitives_with_normals, gi.has_normals, (double)gi.normal_face_dev_deg, (double)gi.lo[0], (double)gi.lo[1], (double)gi.lo[2], (double)gi.hi[0], (double)gi.hi[1], (double)gi.hi[2]);
    return 0;
}
static int cmd_assets(const char *out_json, const char *png_dir) {
    bj_writer jw; int i; bb3d_frame f; memset(&f, 0, sizeof f);
    if (png_dir) bb3d_mkdirs(png_dir);
    bjw_init(&jw); bjw_obj_begin(&jw, NULL); bjw_str(&jw, "kind", "blueberry.director3d.asset_inventory");
    bjw_str(&jw, "provenance", "original procedural geometry, generated in code (src/core/bb3d_assets.c); no external files");
    bjw_arr_begin(&jw, "assets");
    for (i = 0; i < bb3d_asset_count(); i++) {
        const bb3d_asset_info *a = bb3d_asset_at(i); bb3d_mesh m; v3 lo, hi; double t0 = bb3d_now_ms(), ms; float sz[3];
        bb3d_mesh_init(&m); bb3d_asset_build(a->id, &m, NULL); ms = bb3d_now_ms() - t0; bb3d_mesh_bounds(&m, &lo, &hi);
        sz[0] = hi.x - lo.x; sz[1] = hi.y - lo.y; sz[2] = hi.z - lo.z;
        bjw_obj_begin(&jw, NULL); bjw_str(&jw, "id", a->id); bjw_str(&jw, "category", bb3d_category_name(a->category));
        bjw_str(&jw, "name_en", a->name_en); bjw_str(&jw, "name_fa", a->name_fa);
        bjw_int(&jw, "triangles", m.nt); bjw_int(&jw, "vertices", m.nv); bjw_int(&jw, "mesh_bytes", (long long)(m.nv * 12 + m.nt * 16));
        bjw_vec3(&jw, "bbox_size_m", sz); bjw_num(&jw, "build_ms", ms);
        bjw_obj_end(&jw);
        if (png_dir) {
            /* thumbnail through the normal pipeline: a one-object scene */
            bb3d_scene *s = scene_alloc(); bb3d_world *w = tool_world(); bb3d_render_opts o; char p[600]; float ext = sz[0] > sz[2] ? sz[0] : sz[2];
            if (sz[1] > ext) ext = sz[1];
            snprintf(s->scene_id, sizeof s->scene_id, "asset"); s->room.width = s->room.depth = 4; s->room.wall_north = 0;
            if (!strcmp(a->id, "mannequin")) { s->n_actors = 1; snprintf(s->actors[0].id, BB3D_ID_LEN, "a"); strcpy(s->actors[0].asset, "mannequin"); s->actors[0].height = 1.75f; s->actors[0].yaw = 200; s->actors[0].color[0] = 0.2f; s->actors[0].color[1] = 0.33f; s->actors[0].color[2] = 0.52f; }
            else { s->n_objects = 1; snprintf(s->objects[0].id, BB3D_ID_LEN, "o"); snprintf(s->objects[0].asset, BB3D_ID_LEN, "%s", a->id); s->objects[0].scale[0] = s->objects[0].scale[1] = s->objects[0].scale[2] = 1; s->objects[0].rot[0] = 200; }
            s->n_lights = 1; snprintf(s->lights[0].id, BB3D_ID_LEN, "k"); s->lights[0].type = BB3D_LIGHT_SUN; s->lights[0].intensity = 1.0f; s->lights[0].color_temp_k = 5600; s->lights[0].enabled = 1;
            s->lights[0].pos[0] = -3; s->lights[0].pos[1] = -4; s->lights[0].pos[2] = 6;
            if (!f.rgba) bb3d_frame_alloc(&f, 256, 256);
            memset(&o, 0, sizeof o);
            bb3d_view_orbit(&o.view, v3make(0, 0, sz[2] * 0.5f), 25, 18, ext * 1.9f + 0.15f, 40, 1);
            o.flags = BB3D_DRAW_SHADOWS | BB3D_DRAW_FIXTURES | BB3D_DRAW_GRID; o.shot = -1; o.exclude_camera = -1;
            bb3d_world_sync(w, s, -1, 0, NULL); bb3d_render(w, s, &o, &f);
            { uint8_t wcol[4] = {255, 255, 255, 255}; char lab[64]; snprintf(lab, sizeof lab, "%s %dt", a->id, m.nt); bb3d_draw_text(&f, 6, 6, lab, wcol, 1); }
            snprintf(p, sizeof p, "%s/asset_%s.png", png_dir, a->id); bb3d_png_write(p, &f);
            bb3d_world_destroy(w); free(s);
        }
        bb3d_mesh_free(&m);
    }
    bjw_arr_end(&jw); bjw_obj_end(&jw);
    bb3d_write_file(out_json, jw.buf, jw.len); bjw_free(&jw); bb3d_frame_free(&f);
    printf("wrote %s (%d assets)\n", out_json, bb3d_asset_count());
    return 0;
}

/* ------------------------------------------------------------------ module loading */
typedef struct { void *h; const bb3d_api *api; } module;
static int module_load(module *m, const char *path) {
    bb3d_get_api_fn fn;
    memset(m, 0, sizeof *m);
#ifdef _WIN32
    m->h = (void *)LoadLibraryA(path); if (!m->h) return -1;
    fn = (bb3d_get_api_fn)(void (*)(void))GetProcAddress((HMODULE)m->h, BB3D_GET_API_SYMBOL);
#else
    m->h = dlopen(path, RTLD_NOW | RTLD_LOCAL); if (!m->h) return -1;
    *(void **)(&fn) = dlsym(m->h, BB3D_GET_API_SYMBOL);
#endif
    if (!fn) return -1;
    m->api = fn();
    return m->api && m->api->api_version == BB3D_API_VERSION ? 0 : -1;
}
static void module_unload(module *m) {
#ifdef _WIN32
    if (m->h) FreeLibrary((HMODULE)m->h);
#else
    if (m->h) dlclose(m->h);
#endif
    memset(m, 0, sizeof *m);
}
static int module_is_mapped(const char *name) {
#ifdef _WIN32
    return GetModuleHandleA(name) != NULL;
#else
    FILE *f = fopen("/proc/self/maps", "r"); char line[1024]; int found = 0;
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) if (strstr(line, name)) { found = 1; break; }
    fclose(f); return found;
#endif
}

/* ------------------------------------------------------------------ self-test */
static int write_synthetic_glb(const char *path, int tris) {
    /* minimal valid GLB with `tris` unindexed triangles (oversized-geometry rejection test) */
    char json[600]; size_t jl, bl = (size_t)tris * 36, pad; uint32_t h[3], ch[2]; FILE *f; float *v; int i;
    snprintf(json, sizeof json, "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
             "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":%lu}],\"buffers\":[{\"byteLength\":%lu}]}",
             tris * 3, (unsigned long)bl, (unsigned long)bl);
    jl = strlen(json); pad = (4 - jl % 4) % 4;
    f = fopen(path, "wb"); if (!f) return -1;
    h[0] = 0x46546C67; h[1] = 2; h[2] = (uint32_t)(12 + 8 + jl + pad + 8 + bl); fwrite(h, 4, 3, f);
    ch[0] = (uint32_t)(jl + pad); ch[1] = 0x4E4F534A; fwrite(ch, 4, 2, f); fwrite(json, 1, jl, f); for (i = 0; i < (int)pad; i++) fputc(' ', f);
    ch[0] = (uint32_t)bl; ch[1] = 0x004E4942; fwrite(ch, 4, 2, f);
    v = (float *)calloc(9, sizeof(float));
    for (i = 0; i < tris; i++) { v[3] = 1; v[7] = 1; fwrite(v, 4, 9, f); }
    free(v); fclose(f); return 0;
}
static int errors_contain(const bb3d_errors *e, const char *needle) { int i; for (i = 0; i < e->n; i++) if (strstr(e->msg[i], needle)) return 1; return 0; }

static int cmd_selftest(const char *scenes_dir, const char *fixtures_dir, const char *out_dir, const char *dll) {
    static const char *SCENES[] = { "01_talking_head.json", "02_cafe_product_demo.json", "03_outdoor_street.json" };
    char p[700], p2[700], jp[700]; int i, k;
    bb3d_mkdirs(out_dir);
    snprintf(jp, sizeof jp, "%s/selftest.json", out_dir);
    g_json = fopen(jp, "wb"); if (g_json) fputs("{\"kind\":\"blueberry.director3d.selftest\",\"results\":[", g_json);

    /* 1. built-in scenes validate, render, round-trip, deterministic, storyboard, GLB */
    for (i = 0; i < 3; i++) {
        bb3d_scene *s = scene_alloc(), *s2 = scene_alloc(); bb3d_errors e; bb3d_world *w = tool_world(); bb3d_frame f1, f2; char *j1, *j2;
        uint64_t h1, h2; bb3d_story_result sr; bb3d_glb_info gi; char err[200]; char name[64];
        memset(&f1, 0, sizeof f1); memset(&f2, 0, sizeof f2);
        snprintf(p, sizeof p, "%s/%s", scenes_dir, SCENES[i]);
        snprintf(name, sizeof name, "scene_valid[%d]", i + 1);
        if (bb3d_scene_load(s, p, &e)) { result(name, 0, "%s: %s", SCENES[i], e.n ? e.msg[0] : "?"); free(s); free(s2); bb3d_world_destroy(w); continue; }
        result(name, s->n_shots >= 3 ? 1 : 0, "%s objects=%d actors=%d lights=%d cameras=%d shots=%d", s->scene_id, s->n_objects, s->n_actors, s->n_lights, s->n_cameras, s->n_shots);
        /* JSON round trip: save -> load -> canonical JSON identical */
        snprintf(p2, sizeof p2, "%s/roundtrip_%s", out_dir, SCENES[i]);
        bb3d_scene_save(s, p2);
        k = bb3d_scene_load(s2, p2, &e);
        j1 = bb3d_scene_to_json(s); j2 = bb3d_scene_to_json(s2);
        snprintf(name, sizeof name, "json_roundtrip[%d]", i + 1);
        result(name, !k && j1 && j2 && !strcmp(j1, j2), "canonical bytes %lu, hash %016llx", (unsigned long)(j1 ? strlen(j1) : 0), (unsigned long long)bb3d_scene_hash(s));
        free(j1); free(j2);
        /* deterministic reconstruction: render from the original and from the reloaded scene, fresh worlds */
        bb3d_render_shot(w, s, 0, 0, 480, 0, &f1); h1 = bb3d_frame_hash(&f1);
        { bb3d_world *w2 = tool_world(); bb3d_render_shot(w2, s2, 0, 0, 480, 0, &f2); bb3d_world_destroy(w2); }
        h2 = bb3d_frame_hash(&f2);
        snprintf(name, sizeof name, "deterministic_render[%d]", i + 1);
        result(name, h1 == h2, "%016llx vs %016llx (%dx%d)", (unsigned long long)h1, (unsigned long long)h2, f1.w, f1.h);
        /* all shots render, subject visible in its own shot */
        {
            int ok = 1, sidx; char det[300] = "";
            for (sidx = 0; sidx < s->n_shots; sidx++) {
                bb3d_shot_facts fa; bb3d_shot_facts_get(w, s, sidx, 0, &fa);
                if (s->shots[sidx].subject[0] && (!fa.subject_visible || fa.subject_fill < 0.05f)) ok = 0;
                { size_t L = strlen(det); snprintf(det + L, sizeof det - L, "%s%s fill=%.2f d=%.2fm %.0fmm ", sidx ? "| " : "", s->shots[sidx].id, (double)fa.subject_fill, (double)fa.distance_m, (double)fa.focal_equiv_mm); }
            }
            snprintf(name, sizeof name, "shots_frame_subject[%d]", i + 1);
            result(name, ok, "%s", det);
        }
        /* storyboard */
        snprintf(p2, sizeof p2, "%s/storyboard", out_dir);
        k = bb3d_storyboard_export(w, s, p2, &sr);
        snprintf(name, sizeof name, "storyboard_export[%d]", i + 1);
        result(name, !k && sr.frames_written >= s->n_shots + 1 && bb3d_file_size(sr.sheet_path) > 0, "%d PNGs, sheet %s", sr.frames_written, sr.sheet_path);
        /* storyboard frame == interactive preview frame (same renderer, same camera evaluation) */
        {
            char sp[800]; snprintf(sp, sizeof sp, "%s/%s_r%d_storyboard.json", p2, s->scene_id, s->revision);
            bb3d_render_shot(w, s, 0, 0, 960, BB3D_DRAW_QUALITY, &f1);   /* storyboards use the quality preview */
            {
                size_t n; char *mj = bb3d_read_file(sp, &n, 1 << 20); char hx[20]; snprintf(hx, sizeof hx, "%016llx", (unsigned long long)bb3d_frame_hash(&f1));
                snprintf(name, sizeof name, "storyboard_matches_preview[%d]", i + 1);
                result(name, mj && strstr(mj, hx) != NULL, "preview pixel hash %s %s in storyboard manifest", hx, mj && strstr(mj, hx) ? "found" : "NOT found");
                free(mj);
            }
        }
        /* GLB export + re-import with cgltf */
        snprintf(p2, sizeof p2, "%s/%s_r%d.glb", out_dir, s->scene_id, s->revision);
        bb3d_world_sync(w, s, 0, 0, NULL);
        k = bb3d_glb_export(p2, s, w, -1);   /* whole scene, every camera body included */
        snprintf(name, sizeof name, "glb_export_reimport[%d]", i + 1);
        if (k || bb3d_glb_inspect(p2, &gi, err, sizeof err)) result(name, 0, "%s", k ? "export failed" : err);
        else {
            bb3d_world_stats st; bb3d_world_sync(w, s, 0, 0, &st);
            result(name, gi.instanced_triangles == st.triangles && gi.cameras == s->n_cameras, "glb unique-mesh tris=%d, instanced tris=%d == world tris=%d; nodes=%d meshes=%d cameras=%d lights=%d bytes=%lld",
                   gi.triangles, gi.instanced_triangles, st.triangles, gi.nodes, gi.meshes, gi.cameras, gi.lights, bb3d_file_size(p2));
        }
        bb3d_frame_free(&f1); bb3d_frame_free(&f2); bb3d_world_destroy(w); free(s); free(s2);
    }

    /* 2. malformed and hostile inputs are rejected with a clear message */
    {
        static const struct { const char *file, *expect; } BAD[] = {
            { "bad_json_syntax.json", "JSON" }, { "bad_trailing_comma.json", "JSON" }, { "bad_schema_version.json", "schema_version" },
            { "bad_unknown_field.json", "unknown field" }, { "bad_out_of_range.json", "out of range" }, { "bad_nan_string.json", "must be a number" },
            { "bad_missing_asset.json", "unknown asset" }, { "bad_duplicate_id.json", "duplicate id" }, { "bad_shot_camera.json", "unknown camera" },
            { "bad_path_traversal.json", "safe relative path" }, { "bad_absolute_path.json", "safe relative path" }, { "bad_import_hash.json", "sha256 mismatch" },
            { "bad_too_many_objects.json", "limit" }, { "bad_deep_nesting.json", "nesting deeper" }, { "bad_duplicate_key.json", "duplicate key" },
            { "bad_invalid_utf8.json", "UTF-8" }, { "bad_id_chars.json", "not a valid id" }, { "bad_camera_degenerate.json", "at least 5 cm" },
        };
        int n = (int)(sizeof BAD / sizeof BAD[0]), ok = 0; char det[900] = "";
        for (i = 0; i < n; i++) {
            bb3d_scene *s = scene_alloc(); bb3d_errors e; int r;
            snprintf(p, sizeof p, "%s/invalid/%s", fixtures_dir, BAD[i].file);
            r = bb3d_scene_load(s, p, &e);
            if (r && errors_contain(&e, BAD[i].expect)) ok++;
            else { size_t L = strlen(det); snprintf(det + L, sizeof det - L, "%s[%s] ", BAD[i].file, r ? (e.n ? e.msg[0] : "?") : "ACCEPTED"); }
            if (i < 3 || !det[0]) printf("    %s -> %s\n", BAD[i].file, r && e.n ? e.msg[0] : "accepted");
            free(s);
        }
        result("malformed_inputs_rejected", ok == n, "%d/%d rejected with the expected message %s", ok, n, det);
    }
    /* 3. missing file, oversized scene file */
    {
        bb3d_scene *s = scene_alloc(); bb3d_errors e; FILE *f;
        k = bb3d_scene_load(s, "does/not/exist.json", &e);
        result("missing_scene_file", k && errors_contain(&e, "cannot read"), "%s", e.n ? e.msg[0] : "");
        snprintf(p, sizeof p, "%s/oversized_scene.json", out_dir);
        f = fopen(p, "wb"); if (f) { int z; fputs("{\"pad\":\"", f); for (z = 0; z < (1 << 20) + 10; z++) fputc('a', f); fputs("\"}", f); fclose(f); }
        k = bb3d_scene_load(s, p, &e);
        result("oversized_scene_file", k && errors_contain(&e, "1 MiB"), "%s", e.n ? e.msg[0] : "");
        remove(p); free(s);
    }
    /* 4. imported asset: valid GLB accepted and rendered; oversized geometry and oversized file rejected */
    {
        bb3d_mesh m; char err[200]; long long sz;
        snprintf(p, sizeof p, "%s/big_tris.glb", out_dir);
        write_synthetic_glb(p, BB3D_IMPORT_MAX_TRIS + 1);
        bb3d_mesh_init(&m); k = bb3d_glb_import(p, &m, BB3D_IMPORT_MAX_TRIS, err, sizeof err); bb3d_mesh_free(&m);
        result("oversized_geometry_rejected", k != 0 && strstr(err, "exceeds"), "%s", err);
        remove(p);
        snprintf(p, sizeof p, "%s/big_file.glb", out_dir);
        write_synthetic_glb(p, (int)(BB3D_IMPORT_MAX_BYTES / 36) + 1000);
        sz = bb3d_file_size(p);
        bb3d_mesh_init(&m); k = bb3d_glb_import(p, &m, 10000000, err, sizeof err); bb3d_mesh_free(&m);
        result("oversized_file_rejected", k != 0 && strstr(err, "limit"), "%lld bytes: %s", sz, err);
        remove(p);
        snprintf(p, sizeof p, "%s/import_ok.glb", fixtures_dir);
        snprintf(p2, sizeof p2, "%s/import_scene.json", fixtures_dir);
        {
            bb3d_scene *s = scene_alloc(); bb3d_errors e; bb3d_world *w = tool_world(); bb3d_frame f; bb3d_world_stats st; memset(&f, 0, sizeof f);
            if (bb3d_file_size(p) < 0) result("import_glb_scene", -1, "fixture %s missing", p);
            else if (bb3d_scene_load(s, p2, &e)) result("import_glb_scene", 0, "%s", e.n ? e.msg[0] : "?");
            else { bb3d_world_set_base_dir(w, fixtures_dir); bb3d_render_shot(w, s, 0, 0, 480, 0, &f); bb3d_world_sync(w, s, 0, 0, &st);
                   result("import_glb_scene", st.triangles > 100, "scene with import: world tris=%d", st.triangles); }
            bb3d_frame_free(&f); bb3d_world_destroy(w); free(s);
        }
    }
    /* 5. cancellation */
    {
        bb3d_scene *s = scene_alloc(); bb3d_world *w = tool_world(); bb3d_story_result sr; char d[700];
        snprintf(p, sizeof p, "%s/%s", scenes_dir, SCENES[1]);
        if (!load_or_report(s, p)) {
            snprintf(d, sizeof d, "%s/cancelled", out_dir);
            bb3d_world_set_cancel_after(w, 2);
            k = bb3d_storyboard_export(w, s, d, &sr);
            snprintf(p2, sizeof p2, "%s/%s_r%d_storyboard.png", d, s->scene_id, s->revision);
            result("storyboard_cancellation", k == BB3D_CANCELLED && bb3d_file_size(p2) < 0, "returned %d after %d frames, sheet %s", k, sr.frames_written, bb3d_file_size(p2) < 0 ? "not written" : "WRITTEN");
        }
        bb3d_world_destroy(w); free(s);
    }
    {
        bb3d_proc_result r;
#ifdef _WIN32
        const char *av[] = { "C:\\Windows\\System32\\ping.exe", "-n", "6", "127.0.0.1", NULL };
#else
        const char *av[] = { "/bin/sleep", "5", NULL };
#endif
        snprintf(p, sizeof p, "%s/proc_timeout.txt", out_dir);
        k = bb3d_proc_run(av, NULL, NULL, p, NULL, 400, &r);
        result("engine_process_timeout_kill", !k && r.timed_out && r.elapsed_ms < 3000, "started=%d timed_out=%d elapsed=%.0f ms", r.started, r.timed_out, r.elapsed_ms);
    }
    /* 6. repeated create/destroy and multiple revisions: memory returns */
    {
        bb3d_scene *s = scene_alloc(); double rss0, rss1, peak; int c; bb3d_frame f; memset(&f, 0, sizeof f);
        snprintf(p, sizeof p, "%s/%s", scenes_dir, SCENES[2]);
        load_or_report(s, p);
        { bb3d_world *w = tool_world(); bb3d_render_shot(w, s, 0, 0, 480, 0, &f); bb3d_world_destroy(w); }
        rss0 = bb3d_rss_mb(0);
        for (c = 0; c < 150; c++) { bb3d_world *w = tool_world(); bb3d_render_shot(w, s, c % s->n_shots, 0.5f * (c % 8), 480, 0, &f); bb3d_world_destroy(w); }
        rss1 = bb3d_rss_mb(0); peak = bb3d_rss_mb(1);
        result("repeated_create_destroy_150", rss1 - rss0 < 8.0, "rss before %.1f MB, after %.1f MB (delta %.2f), peak %.1f MB", rss0, rss1, rss1 - rss0, peak);
        bb3d_frame_free(&f); free(s);
    }

    /* 8. location layer (photo-derived environments): validation, round trip, import + starter plan, constraint, quality */
    {
        static const char *PLANS[] = { "owner_01_home_office.plan.json", "owner_02_coffee_shop.plan.json", "owner_03_clothing_boutique.plan.json" };
        char ldir[700]; bb3d_dirname(ldir, sizeof ldir, scenes_dir); 
        if (!ldir[0] || !strcmp(ldir, ".")) snprintf(ldir, sizeof ldir, "locations"); else { size_t L = strlen(ldir); snprintf(ldir + L, sizeof ldir - L, "/locations"); }
        if (!strchr(scenes_dir, '/') && !strchr(scenes_dir, '\\')) snprintf(ldir, sizeof ldir, "locations");
        for (i = 0; i < 3; i++) {
            bb3d_scene *s = scene_alloc(), *s2 = scene_alloc(); bb3d_errors e; char name[64]; char *a, *b, *la, *lb; int nl = 0, j;
            snprintf(p, sizeof p, "%s/%s", ldir, PLANS[i]);
            snprintf(name, sizeof name, "location_plan_valid[%d]", i + 1);
            if (bb3d_scene_load(s, p, &e)) { result(name, 0, "%s: %s", PLANS[i], e.n ? e.msg[0] : "?"); free(s); free(s2); continue; }
            for (j = 0; j < s->n_objects; j++) nl += s->objects[j].origin;
            result(name, s->loc.present && nl > 0 && s->n_shots >= 3, "%s: location %s r%d (%s) %d location objects, %d plan objects, %d shots, %d photo(s)", s->scene_id, s->loc.id, s->loc.revision, s->loc.gen_kind, nl, s->n_objects - nl, s->n_shots, s->loc.n_photos);
            /* round trip: plan + layer saved side by side, reloaded, both canonical JSONs identical */
            snprintf(p2, sizeof p2, "%s/loc_roundtrip_%d/%s", out_dir, i + 1, PLANS[i]);
            { char d2[700]; bb3d_dirname(d2, sizeof d2, p2); bb3d_mkdirs(d2); }
            k = bb3d_scene_save_layers(s, p2);
            if (!k) k = bb3d_scene_load(s2, p2, &e);
            a = bb3d_scene_to_json(s); b = bb3d_scene_to_json(s2); la = bb3d_location_to_json(s); lb = k ? NULL : bb3d_location_to_json(s2);
            snprintf(name, sizeof name, "location_roundtrip[%d]", i + 1);
            result(name, !k && a && b && la && lb && !strcmp(la, lb) && s->n_objects == s2->n_objects && s->n_shots == s2->n_shots && bb3d_scene_hash(s) == bb3d_scene_hash(s2),
                   "layer %lu bytes identical=%d, plan hash %016llx vs %016llx%s", (unsigned long)(la ? strlen(la) : 0), la && lb && !strcmp(la, lb), (unsigned long long)bb3d_scene_hash(s), (unsigned long long)(k ? 0 : bb3d_scene_hash(s2)), k ? (e.n ? e.msg[0] : " reload failed") : "");
            free(a); free(b); free(la); free(lb); free(s); free(s2);
        }
        /* invalid location layers: each rejected with the expected message */
        {
            char tsv[700]; size_t n; char *t; int total = 0, okc = 0;
            snprintf(tsv, sizeof tsv, "%s/invalid_location/EXPECTED.tsv", fixtures_dir);
            t = bb3d_read_file(tsv, &n, 1 << 16);
            if (!t) result("location_invalid_rejected", 0, "cannot read %s", tsv);
            else {
                char *line = strtok(t, "\n");
                while (line) {
                    char *tab = strchr(line, '\t'); bb3d_scene *s = scene_alloc(); bb3d_errors e; int r, hit = 0, q;
                    { size_t L = strlen(line); while (L && (line[L - 1] == '\r' || line[L - 1] == ' ')) line[--L] = 0; }   /* tolerate CRLF checkouts */
                    if (tab) {
                        *tab = 0; total++;
                        snprintf(p, sizeof p, "%s/invalid_location/%s", fixtures_dir, line);
                        memset(&e, 0, sizeof e);
                        r = bb3d_location_import(s, p, &e);
                        for (q = 0; q < e.n; q++) if (strstr(e.msg[q], tab + 1)) hit = 1;
                        if (r && hit) okc++;
                        printf("    %s -> %s\n", line, e.n ? e.msg[0] : (r ? "rejected (no message)" : "ACCEPTED"));
                    }
                    free(s); line = strtok(NULL, "\n");
                }
                result("location_invalid_rejected", total >= 15 && okc == total, "%d/%d invalid location layers rejected with the expected message", okc, total);
                free(t);
            }
        }
        /* Import Location Scene: bare layer (multi-photo public-domain room) -> starter plan; owner layer too */
        {
            static const char *LAYERS[] = { "supp_cabinet_room_1946.location.json", "owner_01_home_office.location.json" };
            for (i = 0; i < 2; i++) {
                bb3d_scene *s = scene_alloc(); bb3d_errors e; char name[64]; int ring = 0, phone = 0, nl = 0, j, vert = 0; double t0 = bb3d_now_ms(), dt; bb3d_world *w = tool_world(); bb3d_world_stats st;
                snprintf(p, sizeof p, "%s/%s", ldir, LAYERS[i]);
                snprintf(name, sizeof name, "location_import_starter_plan[%d]", i + 1);
                if (bb3d_location_import(s, p, &e)) { result(name, 0, "%s: %s", LAYERS[i], e.n ? e.msg[0] : "?"); free(s); bb3d_world_destroy(w); continue; }
                dt = bb3d_now_ms() - t0;
                for (j = 0; j < s->n_lights; j++) ring += s->lights[j].type == BB3D_LIGHT_RING && !s->lights[j].origin;
                for (j = 0; j < s->n_cameras; j++) if (!s->cameras[j].origin && !strcmp(s->cameras[j].body, "phone_on_tripod")) { phone++; vert = s->cameras[j].aspect_h > s->cameras[j].aspect_w; }
                for (j = 0; j < s->n_objects; j++) nl += s->objects[j].origin;
                bb3d_world_sync(w, s, 0, 0, &st);
                result(name, !bb3d_scene_validate(s, &e) && s->n_actors == 1 && ring == 1 && phone == 1 && vert && s->n_shots >= 3 && nl > 0,
                       "%s: %d location objects + presenter, %d phone (9:16=%d), %d ring light, %d shots; import+plan %.2f ms, world %d tris", s->loc.id, nl, phone, vert, ring, s->n_shots, dt, st.triangles);
                if (i == 0) { snprintf(p2, sizeof p2, "%s/imported_supp/supp_cabinet_room_1946.plan.json", out_dir); { char d2[700]; bb3d_dirname(d2, sizeof d2, p2); bb3d_mkdirs(d2); } bb3d_scene_save_layers(s, p2); }
                bb3d_world_destroy(w); free(s);
            }
        }
        /* equipment constraint on a photo-derived room: only the shot plan changes, the location layer is untouched */
        {
            bb3d_scene *r1 = scene_alloc(), *r2 = scene_alloc(); bb3d_errors e; bb3d_constraint c; bb3d_revision_report rep; char *l1 = NULL, *l2 = NULL; int same = 1, j, ring = 0, soft = 0, n1 = 0, n2 = 0;
            snprintf(p, sizeof p, "%s/%s", ldir, PLANS[2]);
            snprintf(p2, sizeof p2, "%s/ai/boutique_constraint_ring_only.json", fixtures_dir);
            if (bb3d_scene_load(r1, p, &e) || bb3d_constraint_load(&c, p2, &e) || bb3d_apply_constraint(r1, &c, r2, &rep, &e)) result("location_preserved_under_constraint", 0, "%s", e.n ? e.msg[0] : "?");
            else {
                for (j = 0; j < r1->n_objects; j++) if (r1->objects[j].origin) { n1++; }
                for (j = 0; j < r2->n_objects; j++) if (r2->objects[j].origin) { n2++; }
                for (j = 0; j < r1->n_objects && j < r2->n_objects; j++) if (r1->objects[j].origin && bb3d_object_hash(&r1->objects[j]) != bb3d_object_hash(&r2->objects[j])) same = 0;
                for (j = 0; j < r2->n_lights; j++) if (!r2->lights[j].origin) { ring += r2->lights[j].type == BB3D_LIGHT_RING; soft += r2->lights[j].type == BB3D_LIGHT_SOFTBOX; }
                l1 = bb3d_location_to_json(r1); l2 = bb3d_location_to_json(r2);
                result("location_preserved_under_constraint", same && n1 == n2 && l1 && l2 && !strcmp(l1, l2) && ring == 1 && soft == 0 && r2->revision == r1->revision + 1,
                       "r%d->r%d: %d location objects identical by hash, layer JSON identical=%d; plan lights now %d ring / %d softbox; removed=%d added=%d modified=%d",
                       r1->revision, r2->revision, n2, l1 && l2 && !strcmp(l1, l2), ring, soft, rep.removed, rep.added, rep.modified);
                snprintf(p2, sizeof p2, "%s/loc_constraint_r2/%s", out_dir, PLANS[2]); { char d2[700]; bb3d_dirname(d2, sizeof d2, p2); bb3d_mkdirs(d2); } bb3d_scene_save_layers(r2, p2);
            }
            free(l1); free(l2); free(r1); free(r2);
        }
        /* quality preview: deterministic, differs from interactive, storyboard export uses it */
        {
            bb3d_scene *s = scene_alloc(); bb3d_errors e; bb3d_world *w = tool_world(); bb3d_frame a, b, c; double t0, tq, ti; bb3d_story_result sr;
            memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); memset(&c, 0, sizeof c);
            snprintf(p, sizeof p, "%s/%s", ldir, PLANS[1]);
            if (bb3d_scene_load(s, p, &e)) result("quality_preview_deterministic", 0, "%s", e.n ? e.msg[0] : "?");
            else {
                bb3d_world_sync(w, s, 0, 0, NULL);
                t0 = bb3d_now_ms(); bb3d_render_shot(w, s, 0, 0, 960, 0, &c); ti = bb3d_now_ms() - t0;
                t0 = bb3d_now_ms(); bb3d_render_shot(w, s, 0, 0, 960, BB3D_DRAW_QUALITY, &a); tq = bb3d_now_ms() - t0;
                { bb3d_world *w2 = tool_world(); bb3d_render_shot(w2, s, 0, 0, 960, BB3D_DRAW_QUALITY, &b); bb3d_world_destroy(w2); }
                result("quality_preview_deterministic", bb3d_frame_hash(&a) == bb3d_frame_hash(&b) && bb3d_frame_hash(&a) != bb3d_frame_hash(&c),
                       "quality %016llx == %016llx, interactive %016llx; 540x960 interactive %.1f ms, quality %.1f ms", (unsigned long long)bb3d_frame_hash(&a), (unsigned long long)bb3d_frame_hash(&b), (unsigned long long)bb3d_frame_hash(&c), ti, tq);
                snprintf(p2, sizeof p2, "%s/storyboard_quality", out_dir);
                k = bb3d_storyboard_export(w, s, p2, &sr);
                {
                    char sp[800]; size_t n; char *mj; char hx[20];
                    snprintf(sp, sizeof sp, "%s/%s_r%d_storyboard.json", p2, s->scene_id, s->revision); mj = bb3d_read_file(sp, &n, 1 << 20);
                    snprintf(hx, sizeof hx, "%016llx", (unsigned long long)bb3d_frame_hash(&a));
                    result("quality_storyboard", !k && sr.frames_written >= s->n_shots + 1 && mj && strstr(mj, hx) && strstr(mj, "\"quality"), "%d PNGs on a photo-derived room, quality frame hash %s %s in manifest", sr.frames_written, hx, mj && strstr(mj, hx) ? "found" : "NOT found");
                    free(mj);
                }
            }
            bb3d_frame_free(&a); bb3d_frame_free(&b); bb3d_frame_free(&c); bb3d_world_destroy(w); free(s);
        }
    }

    /* 9. GLB normals (final validation fix): exporter writes the smoothed vertex normals, importer keeps authored NORMAL */
    {
        bb3d_scene *s = scene_alloc(); bb3d_errors e; bb3d_world *w = tool_world(); bb3d_glb_info a, b, c2; char err[200], pa[700], pb[700]; int ra, rb;
        memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); memset(&c2, 0, sizeof c2);
        snprintf(p, sizeof p, "%s/%s", scenes_dir, SCENES[0]);
        if (bb3d_scene_load(s, p, &e)) result("glb_normals_roundtrip", 0, "%s", e.n ? e.msg[0] : "?");
        else {
            bb3d_world_sync(w, s, 0, 0, NULL);
            snprintf(pa, sizeof pa, "%s/normals_fixed.glb", out_dir); snprintf(pb, sizeof pb, "%s/normals_legacy_flat.glb", out_dir);
            bb3d_glb_set_normal_modes(1, 1); ra = bb3d_glb_export(pa, s, w, -1);
            bb3d_glb_set_normal_modes(1, 0); rb = bb3d_glb_export(pb, s, w, -1);
            bb3d_glb_set_normal_modes(1, 1);
            if (ra || rb || bb3d_glb_inspect(pa, &a, err, sizeof err) || bb3d_glb_inspect(pb, &b, err, sizeof err)) result("glb_normals_roundtrip", 0, "export/inspect failed %s", err);
            else {
                bb3d_glb_set_normal_modes(0, 1); bb3d_glb_inspect(pa, &c2, err, sizeof err); bb3d_glb_set_normal_modes(1, 1);
                result("glb_normals_roundtrip", a.primitives_with_normals == a.primitives && a.has_normals && a.normal_face_dev_deg > 2.0f && b.normal_face_dev_deg < 1.0f && !c2.has_normals,
                       "fixed export: %d/%d primitives with NORMAL, re-imported normals deviate %.2f deg from faces (smooth); legacy flat export %.2f deg; legacy importer drops NORMAL (has_normals=%d)",
                       a.primitives_with_normals, a.primitives, (double)a.normal_face_dev_deg, (double)b.normal_face_dev_deg, c2.has_normals);
            }
        }
        bb3d_world_destroy(w); free(s);
    }
    /* 7. module boundary: load, use and unload the DLL repeatedly */
    if (dll) {
        module m; int cycles = 30, okc = 0; double rss0 = 0, rss1 = 0, t_load = 0;
        for (k = 0; k < cycles; k++) {
            double t0 = bb3d_now_ms();
            if (module_load(&m, dll)) { break; }
            t_load += bb3d_now_ms() - t0;
            {
                bb3d_scene *s = m.api->scene_new(); bb3d_errors e; bb3d_world *w = m.api->world_create(); bb3d_frame f; memset(&f, 0, sizeof f);
                snprintf(p, sizeof p, "%s/%s", scenes_dir, SCENES[0]);
                if (!m.api->scene_load(s, p, &e) && !m.api->render_shot(w, s, 0, 0, 480, 0, &f)) okc++;
                m.api->frame_free(&f); m.api->world_destroy(w); m.api->scene_free(s);
            }
            module_unload(&m);
            if (k == 0) rss0 = bb3d_rss_mb(0);
        }
        rss1 = bb3d_rss_mb(0);
        {
            const char *base = strrchr(dll, '/'); const char *b2 = strrchr(dll, '\\'); if (b2 > base) base = b2; base = base ? base + 1 : dll;
            result("module_load_unload_30", okc == cycles && module_is_mapped(base) == 0, "%d/%d cycles used the API; mapped after unload: %d; avg load %.2f ms; rss after 1st %.1f MB, after %d: %.1f MB",
                   okc, cycles, module_is_mapped(base), t_load / (okc ? okc : 1), rss0, cycles, rss1);
        }
    } else result("module_load_unload_30", -1, "no DLL path given");

    if (g_json) { fprintf(g_json, "\n],\"pass\":%d,\"fail\":%d,\"not_run\":%d}\n", g_pass, g_fail, g_notrun); fclose(g_json); g_json = NULL; }
    printf("SUMMARY pass=%d fail=%d not_run=%d\n", g_pass, g_fail, g_notrun);
    return g_fail ? 1 : 0;
}

static int cmd_import_location(const char *loc, const char *out_plan) {
    bb3d_scene *s = scene_alloc(); bb3d_errors e; int i, nl = 0; double t0 = bb3d_now_ms(), dt;
    memset(&e, 0, sizeof e);
    if (bb3d_location_import(s, loc, &e)) { printf("INVALID %s\n", loc); for (i = 0; i < e.n; i++) printf("  - %s\n", e.msg[i]); free(s); return 1; }
    dt = bb3d_now_ms() - t0;
    for (i = 0; i < s->n_objects; i++) nl += s->objects[i].origin;
    if (out_plan) { char d2[700]; bb3d_dirname(d2, sizeof d2, out_plan); if (d2[0]) bb3d_mkdirs(d2); }
    if (out_plan && bb3d_scene_save_layers(s, out_plan)) { fprintf(stderr, "cannot write %s\n", out_plan); free(s); return 1; }
    printf("IMPORTED %s  location=%s r%d generator=%s photos=%d objects=%d starter_shots=%d in %.2f ms%s%s\n", loc, s->loc.id, s->loc.revision, s->loc.gen_kind, s->loc.n_photos, nl, s->n_shots, dt, out_plan ? " -> " : "", out_plan ? out_plan : "");
    free(s); return 0;
}
/* ------------------------------------------------------------------ A/B/C/D renderer comparison (one asset, identical camera) */
static int write_text(const char *path, const char *txt);
static int abcd_copy(const char *from, const char *to) { size_t n; char *d = bb3d_read_file(from, &n, 64u << 20); int r; if (!d) return -1; r = bb3d_write_file(to, d, n); free(d); return r; }
static double abcd_render(bb3d_world *w, const bb3d_scene *s, unsigned flags, int long_px, const char *out, uint64_t *hash) {
    bb3d_frame f; double t0; memset(&f, 0, sizeof f);
    bb3d_world_sync(w, s, 0, 0, NULL);
    t0 = bb3d_now_ms();
    if (bb3d_render_shot(w, s, 0, 0, long_px, flags | BB3D_DRAW_SAFE_GUIDES, &f)) return -1;   /* guides on, like the legacy "render" command (A) */
    t0 = bb3d_now_ms() - t0;
    bb3d_png_write(out, &f); if (hash) *hash = bb3d_frame_hash(&f); bb3d_frame_free(&f);
    return t0;
}
static double abcd_jolteon(const char *jolteon, const bb3d_scene *s, bb3d_world *w, const char *dir, const char *tag, int W, int H, int *exit_code) {
    char glb[800], script[800], o1[800], o2[800], png[200], gname[160], sname[160]; const char *av[8]; bb3d_proc_result r; char *txt; int k;
    snprintf(gname, sizeof gname, "%s.glb", tag); snprintf(sname, sizeof sname, "%s.jolt", tag); snprintf(png, sizeof png, "%s.png", tag);
    snprintf(glb, sizeof glb, "%s/%s", dir, gname); bb3d_world_sync(w, s, 0, 0, NULL); bb3d_glb_export(glb, s, w, 0);
    snprintf(script, sizeof script, "%s/%s", dir, sname); txt = bb3d_emit_jolteon(s, 0, gname, W, H); write_text(script, txt); free(txt);
    av[0] = jolteon; av[1] = "eval"; av[2] = sname; av[3] = "--no-strict"; av[4] = "--out"; av[5] = png; av[6] = NULL;
    snprintf(o1, sizeof o1, "%s/%s_stdout.txt", dir, tag); snprintf(o2, sizeof o2, "%s/%s_stderr.txt", dir, tag);
    k = bb3d_proc_run(av, dir, NULL, o1, o2, 180000, &r);
    *exit_code = k ? -1 : r.exit_code;
    return r.elapsed_ms;
}
static int cmd_abcd(const char *scene_path, const char *forma_glb, const char *out_dir, const char *jolteon) {
    bb3d_scene *s = scene_alloc(), *c = scene_alloc(); bb3d_world *w = tool_world(), *wc = tool_world(), *wl = tool_world(); bj_writer jw; char p[800], dst[800], hex[65], err[200];
    double t; uint64_t h; bb3d_glb_info gi; bb3d_world_stats st; int ex, W = 960, H = 540;
    if (load_or_report(s, scene_path)) return 1;
    bb3d_mkdirs(out_dir);
    bjw_init(&jw); bjw_obj_begin(&jw, NULL);
    bjw_str(&jw, "kind", "blueberry.director3d.abcd"); bjw_str(&jw, "scene", s->scene_id); bjw_str(&jw, "asset", s->objects[0].asset);
    bjw_str(&jw, "note", "A = legacy renderer built from 1bb1044 (rendered by the workflow with the legacy d3dtool on the same JSON); B/C/D here; identical camera/framing");
    bb3d_world_sync(w, s, 0, 0, &st); bjw_int(&jw, "B_triangles_world", st.triangles);
    snprintf(p, sizeof p, "%s/B_interactive.png", out_dir); t = abcd_render(w, s, 0, W, p, &h); bjw_num(&jw, "B_interactive_ms", t);
    snprintf(p, sizeof p, "%s/B_quality.png", out_dir); t = abcd_render(w, s, BB3D_DRAW_QUALITY, W, p, &h); bjw_num(&jw, "B_quality_ms", t);
    printf("B %s: %d tris; quality %.1f ms\n", s->objects[0].asset, st.triangles, t);
    /* C: Forma geometry (development-time baked GLB) swapped in for the library asset, same transform, same camera */
    if (forma_glb && bb3d_file_size(forma_glb) > 0) {
        snprintf(dst, sizeof dst, "%s/forma_asset.glb", out_dir); abcd_copy(forma_glb, dst); bb3d_sha256_file(dst, hex);
        *c = *s; c->n_imports = 1;
        snprintf(c->imports[0].id, BB3D_ID_LEN, "forma_asset"); snprintf(c->imports[0].file, sizeof c->imports[0].file, "forma_asset.glb"); snprintf(c->imports[0].sha256, 65, "%s", hex);
        snprintf(c->objects[0].asset, BB3D_ID_LEN, "import:forma_asset");
        bb3d_world_set_base_dir(wc, out_dir); bb3d_world_set_base_dir(wl, out_dir);
        if (!bb3d_glb_inspect(dst, &gi, err, sizeof err)) { bjw_int(&jw, "C_forma_triangles", gi.triangles); bjw_int(&jw, "C_forma_primitives_with_normals", gi.primitives_with_normals); bjw_num(&jw, "C_forma_normal_vs_face_deg", gi.normal_face_dev_deg); bjw_int(&jw, "C_forma_glb_bytes", bb3d_file_size(dst)); }
        snprintf(p, sizeof p, "%s/C_forma_quality.png", out_dir); t = abcd_render(wc, c, BB3D_DRAW_QUALITY, W, p, &h); bjw_num(&jw, "C_quality_ms", t);
        snprintf(p, sizeof p, "%s/C_forma_interactive.png", out_dir); t = abcd_render(wc, c, 0, W, p, &h); bjw_num(&jw, "C_interactive_ms", t);
        /* GLB-loss demonstration: the same Forma file through the legacy importer path (NORMAL ignored, re-smoothed at 50 deg) */
        bb3d_glb_set_normal_modes(0, 1);
        snprintf(p, sizeof p, "%s/C_forma_quality_normals_ignored.png", out_dir); t = abcd_render(wl, c, BB3D_DRAW_QUALITY, W, p, &h);
        bb3d_glb_set_normal_modes(1, 1);
        printf("C forma %s: %d tris, NORMAL on %d prims, mean vertex-vs-face %.2f deg\n", s->objects[0].asset, gi.triangles, gi.primitives_with_normals, (double)gi.normal_face_dev_deg);
    } else bjw_str(&jw, "C", "NOT_RUN: no Forma GLB");
    /* D: Jolteon renders the Blueberry export (fixed vertex normals, and legacy flat normals) and the Forma geometry, same camera */
    if (jolteon && bb3d_file_size(jolteon) > 0) {
        t = abcd_jolteon(jolteon, s, w, out_dir, "D_jolteon_blueberry", W, H, &ex); bjw_num(&jw, "D_blueberry_ms", t); bjw_int(&jw, "D_blueberry_exit", ex); printf("D jolteon blueberry: exit %d %.0f ms\n", ex, t);
        bb3d_glb_set_normal_modes(1, 0);
        t = abcd_jolteon(jolteon, s, w, out_dir, "D_jolteon_blueberry_flat_normals_legacy_export", W, H, &ex); bjw_num(&jw, "D_blueberry_flat_ms", t); bjw_int(&jw, "D_blueberry_flat_exit", ex);
        bb3d_glb_set_normal_modes(1, 1);
        if (c->n_imports) { t = abcd_jolteon(jolteon, c, wc, out_dir, "D_jolteon_forma", W, H, &ex); bjw_num(&jw, "D_forma_ms", t); bjw_int(&jw, "D_forma_exit", ex); printf("D jolteon forma: exit %d %.0f ms\n", ex, t); }
    } else bjw_str(&jw, "D", "NOT_RUN: no Jolteon binary");
    bjw_obj_end(&jw);
    snprintf(p, sizeof p, "%s/abcd.json", out_dir); bb3d_write_file(p, jw.buf, jw.len); bjw_free(&jw);
    bb3d_world_destroy(w); bb3d_world_destroy(wc); bb3d_world_destroy(wl); free(s); free(c);
    return 0;
}
/* ------------------------------------------------------------------ simulated AI workflow */
static int cmd_ai_sim(const char *fx, const char *out_dir) {
    bb3d_script sc; bb3d_constraint c; bb3d_errors e; bb3d_scene *r1 = scene_alloc(), *r2 = scene_alloc(); bb3d_world *w = tool_world();
    bb3d_revision_report rep; bb3d_world_stats st1, st2; bb3d_story_result sr; char p[700]; int i, ok = 1; double t0, t_apply, t_sync;
    bj_writer jw;
    bb3d_mkdirs(out_dir);
    snprintf(p, sizeof p, "%s/ai/cafe_approved_script.json", fx);
    if (bb3d_script_load(&sc, p, &e)) { result("ai_script_load", 0, "%s", e.msg[0]); return 1; }
    result("ai_script_load", 1, "%s: %d approved shots (fa: %s)", sc.script_id, sc.n_shots, sc.shots[0].description.fa);
    snprintf(p, sizeof p, "%s/ai/cafe_scene_proposal_r1.json", fx);
    if (bb3d_scene_load(r1, p, &e)) { result("ai_proposal_validated", 0, "%s", e.msg[0]); return 1; }
    result("ai_proposal_validated", 1, "untrusted proposal passed schema/bounds/reference validation (provenance=%s)", r1->provenance);
    if (bb3d_script_check(&sc, r1, &e)) { result("ai_proposal_matches_script", 0, "%s", e.msg[0]); ok = 0; } else result("ai_proposal_matches_script", 1, "content and shot ids match the approved script");
    t0 = bb3d_now_ms(); bb3d_world_sync(w, r1, 0, 0, &st1); t_sync = bb3d_now_ms() - t0;
    result("ai_scene_assembled_r1", st1.triangles > 0, "generated %d meshes, %d instances, %d tris in %.2f ms", st1.meshes_generated, st1.instances, st1.triangles, t_sync);
    snprintf(p, sizeof p, "%s/r1", out_dir);
    bb3d_storyboard_export(w, r1, p, &sr);
    result("ai_storyboard_r1", sr.frames_written > 0, "%s", sr.sheet_path);
    snprintf(p, sizeof p, "%s/ai/cafe_constraint_ring_only.json", fx);
    if (bb3d_constraint_load(&c, p, &e)) { result("ai_constraint_load", 0, "%s", e.msg[0]); return 1; }
    result("ai_constraint_load", 1, "%s", c.reason.en);
    t0 = bb3d_now_ms();
    if (bb3d_apply_constraint(r1, &c, r2, &rep, &e)) { result("ai_revision_r2", 0, "%s", e.n ? e.msg[0] : "?"); return 1; }
    t_apply = bb3d_now_ms() - t0;
    for (i = 0; i < rep.n_log; i++) printf("    %s\n", rep.log[i]);
    result("ai_revision_r2", r2->revision == 2 && r2->parent_revision == 1, "removed=%d added=%d modified=%d unchanged=%d in %.3f ms", rep.removed, rep.added, rep.modified, rep.unchanged, t_apply);
    /* unaffected objects/actors byte-identical */
    {
        int same = 1; for (i = 0; i < r1->n_objects; i++) if (bb3d_object_hash(&r1->objects[i]) != bb3d_object_hash(&r2->objects[i])) same = 0;
        for (i = 0; i < r1->n_actors; i++) if (bb3d_actor_hash(&r1->actors[i]) != bb3d_actor_hash(&r2->actors[i])) same = 0;
        result("ai_unaffected_preserved", same && r1->n_objects == r2->n_objects, "%d objects + %d actors identical by content hash", r2->n_objects, r2->n_actors);
    }
    {
        int ring = 0, soft = 0; for (i = 0; i < r2->n_lights; i++) { ring += r2->lights[i].type == BB3D_LIGHT_RING; soft += r2->lights[i].type == BB3D_LIGHT_SOFTBOX; }
        result("ai_constraint_satisfied", ring == 1 && soft == 0, "r2 lights: %d ring, %d softbox, %d total", ring, soft, r2->n_lights);
    }
    t0 = bb3d_now_ms(); bb3d_world_sync(w, r2, 0, 0, &st2); t_sync = bb3d_now_ms() - t0;
    result("ai_incremental_regeneration", st2.meshes_generated < st1.meshes_generated && st2.meshes_reused > 0,
           "r1->r2 in the same session: generated %d new meshes, reused %d, evicted %d (r1 cold build generated %d) in %.2f ms",
           st2.meshes_generated, st2.meshes_reused, st2.meshes_evicted, st1.meshes_generated, t_sync);
    snprintf(p, sizeof p, "%s/cafe-product-01_r2.json", out_dir); bb3d_scene_save(r2, p);
    snprintf(p, sizeof p, "%s/r2", out_dir);
    bb3d_storyboard_export(w, r2, p, &sr);
    result("ai_storyboard_r2", sr.frames_written > 0, "%s", sr.sheet_path);
    bjw_init(&jw); bjw_obj_begin(&jw, NULL);
    bjw_str(&jw, "kind", "blueberry.director3d.ai_simulation"); bjw_str(&jw, "note", "deterministic fixtures; no AI provider was called");
    bjw_str(&jw, "script", sc.script_id); bjw_int(&jw, "base_revision", r1->revision); bjw_int(&jw, "new_revision", r2->revision);
    bjw_int(&jw, "removed", rep.removed); bjw_int(&jw, "added", rep.added); bjw_int(&jw, "modified", rep.modified); bjw_int(&jw, "unchanged", rep.unchanged);
    bjw_int(&jw, "meshes_generated_r1", st1.meshes_generated); bjw_int(&jw, "meshes_generated_r2", st2.meshes_generated); bjw_int(&jw, "meshes_reused_r2", st2.meshes_reused);
    bjw_arr_begin(&jw, "log"); for (i = 0; i < rep.n_log; i++) bjw_str(&jw, NULL, rep.log[i]); bjw_arr_end(&jw);
    bjw_obj_end(&jw);
    snprintf(p, sizeof p, "%s/ai_simulation_report.json", out_dir); bb3d_write_file(p, jw.buf, jw.len); bjw_free(&jw);
    bb3d_world_destroy(w); free(r1); free(r2);
    printf("SUMMARY pass=%d fail=%d\n", g_pass, g_fail);
    return g_fail || !ok ? 1 : 0;
}

/* ------------------------------------------------------------------ measurements */
static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static int cmd_bench(const char *scenes_dir, const char *out_json, const char *dll) {
    static const char *SCENES[] = { "01_talking_head.json", "02_cafe_product_demo.json", "03_outdoor_street.json",
        "@owner_01_home_office.plan.json", "@owner_02_coffee_shop.plan.json", "@owner_03_clothing_boutique.plan.json", "@supp_cabinet_room_1946.plan.json" };
    char ldir[700];
    bj_writer jw; int i, k; char p[700]; double rss_start = bb3d_rss_mb(0);
    bjw_init(&jw); bjw_obj_begin(&jw, NULL);
    bjw_str(&jw, "kind", "blueberry.director3d.bench"); bjw_str(&jw, "renderer", "CPU rasteriser, single thread");
    bjw_num(&jw, "rss_at_start_mb", rss_start);
#ifdef _WIN32
    bjw_str(&jw, "os", "windows");
#else
    bjw_str(&jw, "os", "linux");
#endif
    bb3d_dirname(ldir, sizeof ldir, scenes_dir);
    if (!ldir[0] || !strcmp(ldir, ".") || (!strchr(scenes_dir, '/') && !strchr(scenes_dir, '\\'))) snprintf(ldir, sizeof ldir, "locations"); else { size_t L = strlen(ldir); snprintf(ldir + L, sizeof ldir - L, "/locations"); }
    bjw_str(&jw, "storyboard_mode", bb3d_storyboard_quality() ? "quality" : "interactive");
    bjw_arr_begin(&jw, "scenes");
    for (i = 0; i < 7; i++) {
        bb3d_scene *s = scene_alloc(); bb3d_errors e; bb3d_world *w; bb3d_world_stats st; bb3d_frame pv, vp; bb3d_render_opts o;
        double t0, load_ms = 0, gen_ms, warm_ms, prev[30], vpt[60], sb_ms, glb_ms; int n_load = 20; bb3d_story_result sr;
        memset(&pv, 0, sizeof pv); memset(&vp, 0, sizeof vp);
        double qprev[10], qvp[5];
        if (SCENES[i][0] == '@') snprintf(p, sizeof p, "%s/%s", ldir, SCENES[i] + 1); else snprintf(p, sizeof p, "%s/%s", scenes_dir, SCENES[i]);
        if (bb3d_scene_load(s, p, &e)) { printf("bench: cannot load %s: %s\n", p, e.n ? e.msg[0] : "?"); free(s); continue; }
        for (k = 0; k < n_load; k++) { t0 = bb3d_now_ms(); bb3d_scene_load(s, p, &e); load_ms += bb3d_now_ms() - t0; }
        load_ms /= n_load;
        w = tool_world();
        t0 = bb3d_now_ms(); bb3d_world_sync(w, s, 0, 0, &st); gen_ms = bb3d_now_ms() - t0;
        t0 = bb3d_now_ms(); bb3d_world_sync(w, s, 0, 0, NULL); warm_ms = bb3d_now_ms() - t0;
        for (k = 0; k < 30; k++) { t0 = bb3d_now_ms(); bb3d_render_shot(w, s, k % s->n_shots, 0, 960, 0, &pv); prev[k] = bb3d_now_ms() - t0; }
        qsort(prev, 30, sizeof(double), cmp_d);
        bb3d_frame_alloc(&vp, 1280, 720);
        for (k = 0; k < 60; k++) {
            memset(&o, 0, sizeof o);
            bb3d_view_orbit(&o.view, v3make(0, 0.3f, 0.9f), 6.0f * k, 28, s->room.indoor ? 6.5f : 13.0f, 50, 1280.0f / 720.0f);
            o.flags = BB3D_DRAW_OVERVIEW; o.shot = 0; o.exclude_camera = -1;
            t0 = bb3d_now_ms(); bb3d_world_sync(w, s, 0, 0, NULL); bb3d_render(w, s, &o, &vp); vpt[k] = bb3d_now_ms() - t0;
        }
        qsort(vpt, 60, sizeof(double), cmp_d);
        for (k = 0; k < 10; k++) { t0 = bb3d_now_ms(); bb3d_render_shot(w, s, k % s->n_shots, 0, 960, BB3D_DRAW_QUALITY, &pv); qprev[k] = bb3d_now_ms() - t0; }
        qsort(qprev, 10, sizeof(double), cmp_d);
        for (k = 0; k < 5; k++) {
            memset(&o, 0, sizeof o);
            bb3d_view_orbit(&o.view, v3make(0, 0.3f, 0.9f), 20.0f * k, 28, s->room.indoor ? 6.5f : 13.0f, 50, 1280.0f / 720.0f);
            o.flags = BB3D_DRAW_OVERVIEW | BB3D_DRAW_QUALITY; o.shot = 0; o.exclude_camera = -1;
            t0 = bb3d_now_ms(); bb3d_render(w, s, &o, &vp); qvp[k] = bb3d_now_ms() - t0;
        }
        qsort(qvp, 5, sizeof(double), cmp_d);
        snprintf(p, sizeof p, "%s_bench_out", out_json);
        t0 = bb3d_now_ms(); bb3d_storyboard_export(w, s, p, &sr); sb_ms = bb3d_now_ms() - t0;
        snprintf(p, sizeof p, "%s_bench_out/%s.glb", out_json, s->scene_id);
        t0 = bb3d_now_ms(); bb3d_glb_export(p, s, w, 0); glb_ms = bb3d_now_ms() - t0;
        bjw_obj_begin(&jw, NULL);
        bjw_str(&jw, "scene", s->scene_id); bjw_int(&jw, "triangles", st.triangles); bjw_int(&jw, "instances", st.instances); bjw_int(&jw, "meshes", st.meshes_generated);
        bjw_num(&jw, "scene_load_validate_ms_avg20", load_ms); bjw_num(&jw, "scene_generation_cold_ms", gen_ms); bjw_num(&jw, "scene_sync_warm_ms", warm_ms);
        bjw_num(&jw, "preview_540x960_ms_median", prev[15]); bjw_num(&jw, "preview_540x960_ms_p95", prev[28]); bjw_num(&jw, "preview_540x960_ms_max", prev[29]);
        bjw_num(&jw, "viewport_1280x720_ms_median", vpt[30]); bjw_num(&jw, "viewport_1280x720_ms_p95", vpt[56]); bjw_num(&jw, "viewport_1280x720_ms_max", vpt[59]);
        bjw_num(&jw, "quality_preview_540x960_ms_median", qprev[5]); bjw_num(&jw, "quality_preview_540x960_ms_max", qprev[9]);
        bjw_num(&jw, "quality_viewport_1280x720_ms_median", qvp[2]); bjw_num(&jw, "quality_viewport_1280x720_ms_max", qvp[4]);
        bjw_str(&jw, "source", p);
        bjw_num(&jw, "storyboard_export_ms", sb_ms); bjw_int(&jw, "storyboard_files", sr.frames_written); bjw_num(&jw, "glb_export_ms", glb_ms);
        bjw_int(&jw, "glb_bytes", bb3d_file_size(p)); bjw_int(&jw, "geometry_cache_bytes", (long long)st.cache_bytes);
        bjw_num(&jw, "rss_mb_with_scene_open", bb3d_rss_mb(0));
        bjw_obj_end(&jw);
        printf("bench %-28s load %.2f ms | gen %.2f ms | warm %.3f ms | preview med %.1f ms p95 %.1f | viewport med %.1f p95 %.1f ms | quality preview %.0f ms viewport %.0f ms | storyboard %.0f ms | glb %.1f ms | %d tris\n",
               s->scene_id, load_ms, gen_ms, warm_ms, prev[15], prev[28], vpt[30], vpt[56], qprev[5], qvp[2], sb_ms, glb_ms, st.triangles);
        bb3d_frame_free(&pv); bb3d_frame_free(&vp); bb3d_world_destroy(w); free(s);
    }
    bjw_arr_end(&jw);
    bjw_num(&jw, "rss_after_all_scenes_closed_mb", bb3d_rss_mb(0));
    bjw_num(&jw, "rss_peak_mb", bb3d_rss_mb(1));
    if (dll) {
        module m; double r0 = bb3d_rss_mb(0), t0 = bb3d_now_ms(), tl, r1, r2;
        if (!module_load(&m, dll)) {
            tl = bb3d_now_ms() - t0; r1 = bb3d_rss_mb(0); module_unload(&m); r2 = bb3d_rss_mb(0);
            bjw_obj_begin(&jw, "module"); bjw_num(&jw, "load_ms", tl); bjw_num(&jw, "rss_before_mb", r0); bjw_num(&jw, "rss_loaded_mb", r1); bjw_num(&jw, "rss_after_unload_mb", r2); bjw_obj_end(&jw);
        }
    }
    bjw_obj_end(&jw);
    bb3d_write_file(out_json, jw.buf, jw.len); bjw_free(&jw);
    printf("wrote %s\n", out_json);
    return 0;
}

/* ------------------------------------------------------------------ external engines (Forma / Jolteon / BoneDry) */
static int write_text(const char *path, const char *txt) { return txt ? bb3d_write_file(path, txt, strlen(txt)) : -1; }
static char *slurp(const char *p) { size_t n; return bb3d_read_file(p, &n, 1 << 20); }
static void jstr_file(bj_writer *jw, const char *key, const char *path, size_t maxlen) {
    char *t = slurp(path); if (!t) { bjw_str(jw, key, ""); return; }
    if (strlen(t) > maxlen) t[maxlen] = 0;
    bjw_str(jw, key, t); free(t);
}
/* parse Jolteon's "  <name>: uv=[u0..u1,v0..v1]" line for an object */
static int jolteon_uv(const char *stdout_path, const char *name, float uv[4]) {
    char *t = slurp(stdout_path), key[80], *q; int ok = 0;
    if (!t) return -1;
    snprintf(key, sizeof key, "  %s: uv=[", name);
    q = strstr(t, key);
    if (q && sscanf(q + strlen(key), "%f..%f,%f..%f", &uv[0], &uv[1], &uv[2], &uv[3]) == 4) ok = 1;
    free(t); return ok ? 0 : -1;
}
static int cmd_engines(const char *scene_path, const char *out_dir, const char *forma, const char *jolteon, const char *bonedry) {
    bb3d_scene *s = scene_alloc(); bb3d_world *w = tool_world(); char p[800], o1[800], o2[800], ab[800]; bj_writer jw; bb3d_proc_result r; int k;
    char *txt; bb3d_glb_info gi; char err[200];
    if (load_or_report(s, scene_path)) return 1;
    bb3d_mkdirs(out_dir);
    bjw_init(&jw); bjw_obj_begin(&jw, NULL);
    bjw_str(&jw, "kind", "blueberry.director3d.engine_interop"); bjw_str(&jw, "scene", s->scene_id);
    /* ---- Forma: scene -> Forma-Pipe -> GLB + PNG */
    bjw_obj_begin(&jw, "forma");
    if (!forma || bb3d_file_size(forma) < 0) { bjw_str(&jw, "status", "NOT_RUN"); bjw_str(&jw, "reason", "forma binary not available"); result("forma_scene_generation", -1, "binary not available"); }
    else {
        const char *av[16]; int n = 0;
        snprintf(p, sizeof p, "%s/scene.forma", out_dir); txt = bb3d_emit_forma(s, 0); write_text(p, txt); free(txt);
        av[n++] = forma; av[n++] = "eval"; av[n++] = "--scene"; av[n++] = "--strict"; av[n++] = "--no-fs"; av[n++] = "--out"; av[n++] = "forma_scene.glb";
        av[n++] = "--render"; av[n++] = "forma_preview.png"; av[n++] = "--view"; av[n++] = "iso"; av[n++] = "scene.forma"; av[n] = NULL;
        snprintf(o1, sizeof o1, "%s/forma_stdout.txt", out_dir); snprintf(o2, sizeof o2, "%s/forma_stderr.txt", out_dir);
        k = bb3d_proc_run(av, out_dir, NULL, o1, o2, 60000, &r);
        snprintf(p, sizeof p, "%s/forma_scene.glb", out_dir);
        bjw_int(&jw, "exit_code", r.exit_code); bjw_num(&jw, "wall_ms", r.elapsed_ms); bjw_bool(&jw, "timed_out", r.timed_out);
        bjw_int(&jw, "glb_bytes", bb3d_file_size(p)); jstr_file(&jw, "stdout_head", o1, 1500); jstr_file(&jw, "stderr_head", o2, 1500);
        if (!k && r.exit_code == 0 && !bb3d_glb_inspect(p, &gi, err, sizeof err)) {
            bjw_int(&jw, "glb_nodes", gi.nodes); bjw_int(&jw, "glb_triangles", gi.triangles); bjw_int(&jw, "glb_materials", gi.materials);
            bjw_vec3(&jw, "glb_bbox_min_zup", gi.lo); bjw_vec3(&jw, "glb_bbox_max_zup", gi.hi);
            bjw_str(&jw, "status", "PASS");
            result("forma_scene_generation", 1, "exit 0 in %.0f ms, GLB %lld bytes, %d tris, bbox z %.2f..%.2f m", r.elapsed_ms, bb3d_file_size(p), gi.triangles, (double)gi.lo[2], (double)gi.hi[2]);
            /* Forma geometry imported into the Blueberry viewport */
            {
                bb3d_scene *si = scene_alloc(); bb3d_world *wi = tool_world(); bb3d_frame f; bb3d_render_opts o; char hex[65];
                memset(&f, 0, sizeof f);
                *si = *s; si->n_objects = 1; si->n_actors = 0; si->n_imports = 1;
                bb3d_sha256_file(p, hex);
                snprintf(si->imports[0].id, BB3D_ID_LEN, "forma_set"); snprintf(si->imports[0].file, sizeof si->imports[0].file, "forma_scene.glb"); snprintf(si->imports[0].sha256, 65, "%s", hex);
                memset(&si->objects[0], 0, sizeof si->objects[0]);
                snprintf(si->objects[0].id, BB3D_ID_LEN, "forma_set"); snprintf(si->objects[0].asset, BB3D_ID_LEN, "import:forma_set"); si->objects[0].scale[0] = si->objects[0].scale[1] = si->objects[0].scale[2] = 1;
                si->room.wall_north = si->room.wall_south = si->room.wall_east = si->room.wall_west = 0; si->room.floor_color[0] = si->room.floor_color[1] = si->room.floor_color[2] = 0.3f;
                bb3d_world_set_base_dir(wi, out_dir);
                bb3d_frame_alloc(&f, 960, 540); memset(&o, 0, sizeof o);
                bb3d_view_orbit(&o.view, v3make(0, 0.3f, 0.9f), 28, 30, s->room.indoor ? 7.0f : 14.0f, 50, 960.0f / 540);
                o.flags = BB3D_DRAW_OVERVIEW & ~BB3D_DRAW_FRUSTA & ~BB3D_DRAW_CAM_PATHS; o.shot = 0; o.exclude_camera = -1;
                { bb3d_world_stats st; bb3d_world_sync(wi, si, 0, 0, &st);
                  bb3d_render(wi, si, &o, &f);
                  snprintf(o1, sizeof o1, "%s/forma_geometry_in_blueberry_viewport.png", out_dir); bb3d_png_write(o1, &f);
                  result("forma_glb_into_blueberry_viewport", st.triangles > gi.triangles / 2, "imported %d tris from Forma GLB and rendered", st.triangles); }
                bb3d_frame_free(&f); bb3d_world_destroy(wi); free(si);
            }
        } else { bjw_str(&jw, "status", "FAIL"); result("forma_scene_generation", 0, "proc=%d exit=%d timed_out=%d %s", k, r.exit_code, r.timed_out, err); }
    }
    bjw_obj_end(&jw);
    /* ---- Jolteon: render (a) our GLB export with the shot camera, (b) the Forma GLB; compare framing */
    bjw_obj_begin(&jw, "jolteon");
    if (!jolteon || bb3d_file_size(jolteon) < 0) { bjw_str(&jw, "status", "NOT_RUN"); result("jolteon_shot_render", -1, "binary not available"); }
    else {
        int shot = 0, W = 270, H = 480; const char *av[8]; bb3d_view v; bb3d_cam_state cs; float box[4], uv[4];
        bb3d_world_sync(w, s, shot, 0, NULL);
        snprintf(p, sizeof p, "%s/blueberry_scene.glb", out_dir); bb3d_glb_export(p, s, w, shot);
        snprintf(p, sizeof p, "%s/shot_bb.jolt", out_dir); txt = bb3d_emit_jolteon(s, shot, "blueberry_scene.glb", W, H); write_text(p, txt); free(txt);
        av[0] = jolteon; av[1] = "eval"; av[2] = "shot_bb.jolt"; av[3] = "--no-strict"; av[4] = "--out"; av[5] = "jolteon_blueberry_glb_shot.png"; av[6] = NULL;
        snprintf(o1, sizeof o1, "%s/jolteon_bb_stdout.txt", out_dir); snprintf(o2, sizeof o2, "%s/jolteon_bb_stderr.txt", out_dir);
        k = bb3d_proc_run(av, out_dir, NULL, o1, o2, 120000, &r);
        snprintf(ab, sizeof ab, "%s/jolteon_blueberry_glb_shot.png", out_dir);
        bjw_int(&jw, "exit_code", r.exit_code); bjw_num(&jw, "wall_ms", r.elapsed_ms); jstr_file(&jw, "stdout_head", o1, 2500); jstr_file(&jw, "stderr_head", o2, 800);
        result("jolteon_shot_render", !k && r.exit_code == 0 && bb3d_file_size(ab) > 0, "exit %d in %.0f ms (%dx%d, engine fast, CPU)", r.exit_code, r.elapsed_ms, W, H);
        /* framing agreement: subject bounds in Jolteon's report vs Blueberry's own projection of the same camera */
        {
            const bb3d_shot *sh = &s->shots[shot]; int ai = bb3d_find_actor(s, sh->subject);
            bb3d_shot_camera(s, sh, 0, &cs); bb3d_view_shot(&v, &cs);
            if (ai >= 0 && !bb3d_entity_screen_box(w, &v, W, H, BB3D_ENTITY(BB3D_KIND_ACTOR, ai), box) && !jolteon_uv(o1, s->actors[ai].id, uv)) {
                /* Jolteon reports the visible (clipped, occlusion-aware) extent; compare our geometric box clipped to the frame on
                 * the edges occlusion cannot move: top of the subject and its horizontal extent */
                float bu0 = fmaxf(0, box[0] / W), bu1 = fminf(1, box[2] / W), bv0 = fmaxf(0, box[1] / H), bv1 = fminf(1, box[3] / H);
                float d = fmaxf(fabsf(bv0 - uv[2]), fmaxf(fabsf(bu0 - uv[0]), fabsf(bu1 - uv[1])));
                bjw_arr_begin(&jw, "subject_uv_jolteon"); for (k = 0; k < 4; k++) bjw_num(&jw, NULL, uv[k]); bjw_arr_end(&jw);
                bjw_arr_begin(&jw, "subject_uv_blueberry_clipped"); bjw_num(&jw, NULL, bu0); bjw_num(&jw, NULL, bu1); bjw_num(&jw, NULL, bv0); bjw_num(&jw, NULL, bv1); bjw_arr_end(&jw);
                bjw_num(&jw, "framing_max_abs_diff_top_and_sides", d);
                result("jolteon_framing_agrees", d < 0.03f, "subject Jolteon u[%.3f..%.3f] v[%.3f..%.3f] vs Blueberry u[%.3f..%.3f] v[%.3f..%.3f] (bottom edge may differ: occlusion); top/sides max diff %.3f of frame",
                       (double)uv[0], (double)uv[1], (double)uv[2], (double)uv[3], (double)bu0, (double)bu1, (double)bv0, (double)bv1, (double)d);
            } else result("jolteon_framing_agrees", 0, "could not read subject bounds from Jolteon output");
        }
        snprintf(p, sizeof p, "%s/forma_scene.glb", out_dir);
        if (bb3d_file_size(p) > 0) {
            snprintf(p, sizeof p, "%s/shot_forma.jolt", out_dir); txt = bb3d_emit_jolteon(s, shot, "forma_scene.glb", W, H); write_text(p, txt); free(txt);
            av[2] = "shot_forma.jolt"; av[5] = "jolteon_forma_glb_shot.png";
            snprintf(o1, sizeof o1, "%s/jolteon_forma_stdout.txt", out_dir); snprintf(o2, sizeof o2, "%s/jolteon_forma_stderr.txt", out_dir);
            k = bb3d_proc_run(av, out_dir, NULL, o1, o2, 120000, &r);
            snprintf(ab, sizeof ab, "%s/jolteon_forma_glb_shot.png", out_dir);
            result("forma_to_jolteon_render", !k && r.exit_code == 0 && bb3d_file_size(ab) > 0, "Forma GLB rendered by Jolteon with the shot camera: exit %d in %.0f ms", r.exit_code, r.elapsed_ms);
            bjw_int(&jw, "forma_glb_exit_code", r.exit_code); bjw_num(&jw, "forma_glb_wall_ms", r.elapsed_ms);
        } else result("forma_to_jolteon_render", -1, "no Forma GLB");
        bjw_str(&jw, "status", "RUN");
    }
    bjw_obj_end(&jw);
    /* ---- BoneDry: walking clip for an actor with a blocking path, animated GLB checked with cgltf */
    bjw_obj_begin(&jw, "bonedry");
    if (!bonedry || bb3d_file_size(bonedry) < 0) { bjw_str(&jw, "status", "NOT_RUN"); result("bonedry_walk_clip", -1, "binary not available"); }
    else {
        int ai = -1, j; const char *av[12];
        for (j = 0; j < s->n_actors; j++) if (s->actors[j].n_path >= 2) ai = j;
        if (ai < 0) ai = 0;
        snprintf(p, sizeof p, "%s/actor.bd", out_dir); txt = bb3d_emit_bonedry(s, ai, 3.0f); write_text(p, txt); free(txt);
        av[0] = bonedry; av[1] = "eval"; av[2] = "--out"; av[3] = "bonedry_walk.png"; av[4] = "--out"; av[5] = "bonedry_walk.glb"; av[6] = "actor.bd"; av[7] = NULL;
        snprintf(o1, sizeof o1, "%s/bonedry_stdout.txt", out_dir); snprintf(o2, sizeof o2, "%s/bonedry_stderr.txt", out_dir);
        k = bb3d_proc_run(av, out_dir, NULL, o1, o2, 60000, &r);
        snprintf(p, sizeof p, "%s/bonedry_walk.glb", out_dir);
        bjw_int(&jw, "exit_code", r.exit_code); bjw_num(&jw, "wall_ms", r.elapsed_ms); jstr_file(&jw, "stdout_head", o1, 1500); jstr_file(&jw, "stderr_head", o2, 800);
        if (!k && r.exit_code == 0 && !bb3d_glb_inspect(p, &gi, err, sizeof err)) {
            bjw_int(&jw, "glb_skins", gi.skins); bjw_int(&jw, "glb_animations", gi.animations); bjw_int(&jw, "glb_triangles", gi.triangles); bjw_int(&jw, "glb_nodes", gi.nodes);
            result("bonedry_walk_clip", gi.animations > 0, "exit 0 in %.0f ms; animated GLB parsed by cgltf: nodes=%d skins=%d animations=%d tris=%d", r.elapsed_ms, gi.nodes, gi.skins, gi.animations, gi.triangles);
            bjw_str(&jw, "status", "PASS");
        } else { result("bonedry_walk_clip", 0, "proc=%d exit=%d %s", k, r.exit_code, err); bjw_str(&jw, "status", "FAIL"); }
    }
    bjw_obj_end(&jw);
    bjw_obj_end(&jw);
    snprintf(p, sizeof p, "%s/engine_interop.json", out_dir); bb3d_write_file(p, jw.buf, jw.len); bjw_free(&jw);
    bb3d_world_destroy(w); free(s);
    printf("SUMMARY pass=%d fail=%d not_run=%d\n", g_pass, g_fail, g_notrun);
    return 0; /* engine outcomes are evidence, not gates */
}
static int cmd_emit(const char *engine, const char *scene_path) {
    bb3d_scene *s = scene_alloc(); char *t = NULL;
    if (load_or_report(s, scene_path)) return 1;
    if (!strcmp(engine, "forma")) t = bb3d_emit_forma(s, 0);
    else if (!strcmp(engine, "jolteon")) t = bb3d_emit_jolteon(s, 0, "scene.glb", 540, 960);
    else if (!strcmp(engine, "bonedry")) t = bb3d_emit_bonedry(s, 0, 3);
    if (t) fputs(t, stdout);
    free(t); free(s); return t ? 0 : 1;
}

static void usage(void) {
    puts("d3dtool — Blueberry Director 3D spike (phase01r-b)\n"
         "  validate SCENE...                         schema/bounds/reference validation\n"
         "  reframe IN OUT                            apply shot framing presets, write canonical JSON\n"
         "  render SCENE SHOT T OUT.png [LONG_PX]     camera-view PNG of a shot at time T\n"
         "  overview SCENE OUT.png [persp|top|iso] [W H] [SHOT]\n"
         "  storyboard SCENE OUTDIR                   storyboard PNGs + sheet + manifest\n"
         "  export-glb SCENE OUT.glb [SHOT]           glTF 2.0 binary export (re-read with cgltf)\n"
         "  inspect-glb FILE.glb                      counts and bounds (cgltf)\n"
         "  assets OUT.json [PNGDIR]                  asset inventory (+ thumbnails)\n"
         "  selftest SCENES FIXTURES OUTDIR [DLL]     automated tests (RESULT lines + selftest.json)\n"
         "  ai-sim FIXTURES OUTDIR                    simulated AI workflow with deterministic fixtures\n"
         "  bench SCENES OUT.json [DLL]               measurements\n"
         "  engines SCENE OUTDIR [--forma EXE] [--jolteon EXE] [--bonedry EXE]\n"
         "  emit forma|jolteon|bonedry SCENE          print the engine script the adapter generates\n"
         "  import-location LOC.json [OUT.plan.json]  validate a location layer, add the starter plan, save both layers\n"
         "  abcd COMPARE_SCENE FORMA.glb|- OUTDIR [JOLTEON_EXE]  B/C/D renderer comparison renders + abcd.json\n"
         "  materials-test PACKS_ROOT LOCATIONS_DIR OUT   material/asset pack tests (Fix A)\n"
         "  pack-refs SCENE                           versioned pack references + resolution (exit 3 = unresolved)\n"
         "  flags: --packs-file=<Lab>/packs/INSTALLED --materials=DIR[,DIR] --quality --no-guides --location-only --yaw=D --pitch=D --dist=K");
}
#include "d3dtool_materials.inc.c"

int main(int argc, char **argv) {
    { int a, b2 = 1; for (a = 1; a < argc; a++) { if (!strcmp(argv[a], "--quality")) g_quality = BB3D_DRAW_QUALITY; else if (!strcmp(argv[a], "--clean")) g_clean = 1; else if (!strcmp(argv[a], "--no-guides")) g_no_guides = 1; else if (!strcmp(argv[a], "--location-only")) g_location_only = 1; else if (!strncmp(argv[a], "--yaw=", 6)) g_yaw = (float)atof(argv[a] + 6); else if (!strncmp(argv[a], "--pitch=", 8)) g_pitch = (float)atof(argv[a] + 8); else if (!strncmp(argv[a], "--dist=", 7)) g_distk = (float)atof(argv[a] + 7);
        else if (!strncmp(argv[a], "--packs-file=", 13)) { char e[300] = "", root[700], d1[700]; bb3d_dirname(d1, sizeof d1, argv[a] + 13); bb3d_dirname(root, sizeof root, d1);
            g_matlib = bb3d_matlib_load_installed(argv[a] + 13, root, e, sizeof e);
            if (g_matlib) fprintf(stderr, "packs (%s): %d active, %d materials, %d catalog models%s%s\n", argv[a] + 13, g_matlib->npacks, g_matlib->n, g_matlib->ncatalog, e[0] ? " | " : "", e);
            else fprintf(stderr, "packs: %s (continuing with flat colours)\n", e); }
        else if (!strncmp(argv[a], "--materials=", 12)) { char e[256] = "", list[2048], *tok; snprintf(list, sizeof list, "%s", argv[a] + 12); tok = strtok(list, ",");
            g_matlib = tok ? bb3d_matlib_load(tok, e, sizeof e) : NULL;
            while (g_matlib && (tok = strtok(NULL, ",")) != NULL) if (bb3d_matlib_add_pack((bb3d_matlib *)g_matlib, tok, e, sizeof e)) fprintf(stderr, "pack %s: %s\n", tok, e);
            if (!g_matlib) { fprintf(stderr, "material pack: %s (continuing with flat colours)\n", e); }
            else fprintf(stderr, "material pack %s %s: %d materials, %d textures (%zu bytes decoded), %d missing\n", g_matlib->id, g_matlib->version, g_matlib->n, g_matlib->ntex, g_matlib->texture_bytes, g_matlib->missing_textures); } else argv[b2++] = argv[a]; } argc = b2; }
    if (argc < 2) { usage(); return 2; }
    if (!strcmp(argv[1], "validate") && argc >= 3) return cmd_validate(argc - 2, argv + 2);
    if (!strcmp(argv[1], "reframe") && argc == 4) return cmd_reframe(argv[2], argv[3]);
    if (!strcmp(argv[1], "abcd") && argc >= 5) return cmd_abcd(argv[2], strcmp(argv[3], "-") ? argv[3] : NULL, argv[4], argc >= 6 ? argv[5] : NULL);
    if (!strcmp(argv[1], "import-location") && (argc == 3 || argc == 4)) return cmd_import_location(argv[2], argc == 4 ? argv[3] : NULL);
    if (!strcmp(argv[1], "render") && argc >= 6) return cmd_render(argv[2], argv[3], (float)atof(argv[4]), argv[5], argc > 6 ? atoi(argv[6]) : 960);
    if (!strcmp(argv[1], "overview") && argc >= 4) return cmd_overview(argv[2], argv[3], argc > 4 ? argv[4] : "persp", argc > 6 ? atoi(argv[5]) : 1280, argc > 6 ? atoi(argv[6]) : 720, argc > 7 ? atoi(argv[7]) : 0);
    if (!strcmp(argv[1], "storyboard") && argc == 4) return cmd_storyboard(argv[2], argv[3]);
    if (!strcmp(argv[1], "export-glb") && argc >= 4) return cmd_export_glb(argv[2], argv[3], argc > 4 ? argv[4] : NULL);
    if (!strcmp(argv[1], "inspect-glb") && argc == 3) return cmd_inspect_glb(argv[2]);
    if (!strcmp(argv[1], "assets") && argc >= 3) return cmd_assets(argv[2], argc > 3 ? argv[3] : NULL);
    if (!strcmp(argv[1], "selftest") && argc >= 5) return cmd_selftest(argv[2], argv[3], argv[4], argc > 5 ? argv[5] : NULL);
    if (!strcmp(argv[1], "ai-sim") && argc == 4) return cmd_ai_sim(argv[2], argv[3]);
    if (!strcmp(argv[1], "bench") && argc >= 4) return cmd_bench(argv[2], argv[3], argc > 4 ? argv[4] : NULL);
    if (!strcmp(argv[1], "emit") && argc == 4) return cmd_emit(argv[2], argv[3]);
    if (!strcmp(argv[1], "pack-refs") && argc == 3) return cmd_pack_refs(argv[2]);
    if (!strcmp(argv[1], "materials-test") && argc == 5) return cmd_materials_test(argv[2], argv[3], argv[4]);
    if (!strcmp(argv[1], "engines") && argc >= 4) {
        const char *f = NULL, *j = NULL, *b = NULL; int i;
        for (i = 4; i + 1 < argc; i += 2) { if (!strcmp(argv[i], "--forma")) f = argv[i + 1]; else if (!strcmp(argv[i], "--jolteon")) j = argv[i + 1]; else if (!strcmp(argv[i], "--bonedry")) b = argv[i + 1]; }
        return cmd_engines(argv[2], argv[3], f, j, b);
    }
    usage(); return 2;
}
