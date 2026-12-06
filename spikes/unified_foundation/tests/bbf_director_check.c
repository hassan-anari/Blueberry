/* bbf_director_check - QA-only tool (never staged in a user runtime).
 * Drives a Director module directory (bbf_director.dll + director_3d.dll) through the unchanged module ABI v1 and
 * director.scene@1: load, open scene, render, edit, render again (must differ), save, close, destroy, unload (both
 * DLLs must be unmapped), reload, reopen the saved scene and render it. Used for the frozen engine (PR #6 @ 1bb1044)
 * and for the newer engine revision (bbb9a9d) dropped into the same adapter directory.
 *
 *   bbf_director_check <module_dir> <scene.json> <out_dir> <label>
 * Prints one JSON line with the result; exit 0 only if every step passed. */
#include "bbf/bbf_core.h"
#include "bbf/bbf_module.h"
#include "bbf/bbf_caps.h"
#include "miniz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define SO ".dll"
#define ENGINE "director_3d.dll"
#else
#define SO ".so"
#define ENGINE "libdirector_3d.so"
#endif

static void hlog(int lvl, const char *mod, const char *msg) { fprintf(stderr, "[%d] %s: %s\n", lvl, mod, msg); }
static const void *hreq(const char *a, const char *b, bbf_module_inst **p) { (void)a; (void)b; if (p) *p = NULL; return NULL; }
static const char *hpath(int k) { (void)k; return "."; }
static const char *hloc(void) { return "fa"; }
static int hnet(void) { return 0; }

static int png(const char *path, const uint8_t *rgba, int w, int h) {
    size_t n = 0; void *p = tdefl_write_image_to_png_file_in_memory(rgba, w, h, 4, &n); int rc;
    if (!p) return -1;
    rc = bbf_write_file(path, p, n); mz_free(p); return rc;
}
static uint64_t fnv(const uint8_t *d, size_t n) { uint64_t h = 1469598103934665603ULL; size_t i; for (i = 0; i < n; i++) { h ^= d[i]; h *= 1099511628211ULL; } return h; }

typedef struct loaded { void *lib; const bbf_module_desc *desc; bbf_module_inst *inst; const bbf_director_v1 *d; } loaded;
static int load(const char *dir, loaded *L, char *err, size_t el) {
    static bbf_host_api host; char p[1200]; bbf_module_entry_fn entry;
    memset(&host, 0, sizeof host); host.abi = BBF_MODULE_ABI; host.size = sizeof host; host.core_api = BBF_CORE_API_VERSION;
    host.log = hlog; host.require = hreq; host.path = hpath; host.locale = hloc; host.network_available = hnet;
    memset(L, 0, sizeof *L);
    bbf_path_join(p, sizeof p, dir, "bbf_director" SO);
    if (!(L->lib = bbf_dl_open(p, err, el))) return -1;
    entry = (bbf_module_entry_fn)bbf_dl_sym(L->lib, BBF_MODULE_ENTRY_SYMBOL);
    if (!entry || !(L->desc = entry(BBF_MODULE_ABI))) { snprintf(err, el, "no module entry"); return -2; }
    if (L->desc->create(&host, dir, &L->inst, err, el)) return -3;
    L->d = (const bbf_director_v1 *)L->desc->query(L->inst, BBF_CAP_DIRECTOR);
    if (!L->d) { snprintf(err, el, "director.scene@1 not provided"); return -4; }
    return 0;
}
static void unload(loaded *L) {
    if (L->inst) { L->desc->cancel_all(L->inst); L->desc->destroy(L->inst); }
    if (L->lib) bbf_dl_close(L->lib);
    memset(L, 0, sizeof *L);
}

int main(int argc, char **argv) {
    loaded L; char err[512] = "", p[1300], saved[1300]; int ok = 1, w = 0, h = 0, w2 = 0, h2 = 0, w3 = 0, h3 = 0, rc;
    uint8_t *a = NULL, *b = NULL, *c = NULL; uint64_t ha = 0, hb = 0, hc = 0, s0 = 0, s1 = 0; double t0, load_ms = 0, unload_ms = 0, reload_ms = 0, render_ms = 0;
    int unmapped = 0, engine_unmapped = 0; const char *bi = ""; char build[256] = "";
    bbf_director_scene *s;
    if (argc < 5) { fprintf(stderr, "usage: bbf_director_check <module_dir> <scene.json> <out_dir> <label>\n"); return 2; }
    bbf_mkdirs(argv[3]);
    t0 = bbf_now();
    if (load(argv[1], &L, err, sizeof err)) { printf("{\"label\":\"%s\",\"ok\":false,\"step\":\"load\",\"error\":\"%s\"}\n", argv[4], err); return 1; }
    load_ms = (bbf_now() - t0) * 1000; bi = L.d->build_info(L.inst); bbf_strlcpy(build, bi ? bi : "", sizeof build);
    s = L.d->scene_open(L.inst, argv[2], err, sizeof err);
    if (!s) { printf("{\"label\":\"%s\",\"ok\":false,\"step\":\"scene_open\",\"error\":\"%s\"}\n", argv[4], err); unload(&L); return 1; }
    t0 = bbf_now();
    rc = L.d->render_shot_rgba(L.inst, s, 0, 0.f, 640, &a, &w, &h, err, sizeof err); ok &= rc == 0 && a && w > 0 && h > 0;
    render_ms = (bbf_now() - t0) * 1000;
    if (a) { ha = fnv(a, (size_t)w * h * 4); bbf_path_join(p, sizeof p, argv[3], "render_before.png"); png(p, a, w, h); }
    s0 = L.d->scene_hash(L.inst, s);
    L.d->move_actor(L.inst, s, 0, 0.6f, 0.f);
    s1 = L.d->scene_hash(L.inst, s); ok &= s1 != s0;
    rc = L.d->render_shot_rgba(L.inst, s, 0, 0.f, 640, &b, &w2, &h2, err, sizeof err); ok &= rc == 0 && b != NULL;
    if (b) { hb = fnv(b, (size_t)w2 * h2 * 4); bbf_path_join(p, sizeof p, argv[3], "render_after_edit.png"); png(p, b, w2, h2); }
    ok &= ha != hb;
    bbf_path_join(saved, sizeof saved, argv[3], "scene_saved.json");
    ok &= L.d->scene_save(L.inst, s, saved, err, sizeof err) == 0;
    L.d->scene_close(L.inst, s);
    if (a) L.d->free_mem(a);
    if (b) L.d->free_mem(b);
    t0 = bbf_now(); unload(&L); unload_ms = (bbf_now() - t0) * 1000;
    unmapped = !bbf_dl_is_loaded("bbf_director" SO); engine_unmapped = !bbf_dl_is_loaded(ENGINE);
    ok &= unmapped && engine_unmapped;
    t0 = bbf_now();
    if (load(argv[1], &L, err, sizeof err)) { ok = 0; }
    else {
        reload_ms = (bbf_now() - t0) * 1000;
        s = L.d->scene_open(L.inst, saved, err, sizeof err); ok &= s != NULL;
        if (s) {
            ok &= L.d->scene_hash(L.inst, s) == s1;
            rc = L.d->render_shot_rgba(L.inst, s, 0, 0.f, 640, &c, &w3, &h3, err, sizeof err); ok &= rc == 0 && c != NULL;
            if (c) { hc = fnv(c, (size_t)w3 * h3 * 4); bbf_path_join(p, sizeof p, argv[3], "render_reopened.png"); png(p, c, w3, h3); L.d->free_mem(c); }
            ok &= hc == hb;
            L.d->scene_close(L.inst, s);
        }
        unload(&L);
    }
    printf("{\"label\":\"%s\",\"ok\":%s,\"build_info\":\"%s\",\"w\":%d,\"h\":%d,\"render_ms\":%.1f,\"load_ms\":%.1f,\"unload_ms\":%.1f,\"reload_ms\":%.1f,"
           "\"render_changed_after_edit\":%s,\"scene_hash_changed\":%s,\"reopened_hash_equal\":%s,\"reopened_render_equal\":%s,"
           "\"adapter_unmapped\":%s,\"engine_unmapped\":%s,\"last_error\":\"%s\"}\n",
           argv[4], ok ? "true" : "false", build, w, h, render_ms, load_ms, unload_ms, reload_ms,
           ha != hb ? "true" : "false", s1 != s0 ? "true" : "false", hc == hb ? "true" : "false", hc == hb ? "true" : "false",
           unmapped ? "true" : "false", engine_unmapped ? "true" : "false", ok ? "" : err);
    return ok ? 0 : 1;
}
