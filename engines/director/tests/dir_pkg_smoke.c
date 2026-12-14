/* Clean-extraction / installed-layout smoke test (PH05 M8/M9). Loads the engine DLL from an extracted package folder
 * the way a host would (LoadLibrary + bbf_module_entry, package_dir = <packages_root>/bb.director/<version>), lets the
 * engine index the sibling asset packages itself, and renders a scene that pins them.
 * usage: dir_pkg_smoke <engine_package_dir> <scene_fixture.json> <out_dir> <expect_packs 0|1> */
#include "dir_testlib.h"
#include "dir_testdl.h"
#include "dir_engine.h"
#include "../src/core/bb3d_sys.h"
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

int main(int argc, char **argv) {
    char dll[800], p[800], err[400], mat[65] = "", ast[65] = "", *raw, *scene, *req, *res = NULL, *a; size_t len; int expect, st, w = 0, h = 0;
    const bbf_module_desc *d; bbf_module_inst *m = NULL; const bbf_engine_v1 *t; bbf_module_entry_fn ent; const char *paths[1];
#if defined(_WIN32)
    HMODULE lib;
#else
    void *lib;
#endif
    t_utf8_args(&argc, &argv);
    if (argc < 5) { fprintf(stderr, "usage: dir_pkg_smoke <engine_package_dir> <scene.json> <out_dir> <expect_packs>\n"); return 2; }
    expect = atoi(argv[4]); bb3d_mkdirs(argv[3]);
    snprintf(p, sizeof p, "%s/pkg_smoke_%d.txt", argv[3], expect); t_open_log(p);
#if defined(_WIN32)
    snprintf(dll, sizeof dll, "%s\\bb_director.dll", argv[1]);
    lib = (HMODULE)dir_test_dl_open(dll); ent = lib ? (bbf_module_entry_fn)(void *)GetProcAddress(lib, BBF_MODULE_ENTRY_SYMBOL) : NULL;
#else
    snprintf(dll, sizeof dll, "%s/bb_director.so", argv[1]);
    lib = dlopen(dll, RTLD_NOW | RTLD_LOCAL); ent = lib ? (bbf_module_entry_fn)dlsym(lib, BBF_MODULE_ENTRY_SYMBOL) : NULL;
#endif
    if (!t_case("pkg.load_entry", ent != NULL, "%s", dll)) return t_summary("dir_pkg_smoke");
    d = ent(BBF_MODULE_ABI);
    t_case("pkg.create_with_package_dir", d && d->create(NULL, argv[1], &m, err, sizeof err) == BBF_OK, "%s", err);
    t = (const bbf_engine_v1 *)d->query(m, "director@1");
    snprintf(p, sizeof p, "%s/../../bb.materials.core/1.0.1/pack.json", argv[1]); bb3d_sha256_file(p, mat);
    snprintf(p, sizeof p, "%s/../../bb.assets.interior/1.0.1/pack.json", argv[1]); bb3d_sha256_file(p, ast);
    if (!mat[0]) memset(mat, 'a', 64), mat[64] = 0;
    if (!ast[0]) memset(ast, 'b', 64), ast[64] = 0;
    raw = t_read(argv[2], &len);
    a = strstr(raw, "\"asset_packages\"");
    scene = (char *)malloc(len + 600);
    memcpy(scene, raw, (size_t)(a - raw));
    sprintf(scene + (a - raw), "\"asset_packages\":[{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"%s\"},{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"%s\"}]}", mat, ast);
    { char *q = strstr(scene, "\"product_box\""); if (q) { memmove(q + 15, q + 13, strlen(q + 13) + 1); memcpy(q, "\"sofa_two_seat\"", 15); } }
    req = (char *)malloc(strlen(scene) + 600);
    sprintf(req, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"11111111-2222-4333-8444-555555555556\",\"capability\":\"director@1\",\"operation\":\"render_preview\","
                 "\"input\":{\"schema\":\"blueberry.director_preview_request.v1\",\"scene\":%s,\"shot_id\":\"wide\",\"width\":1080,\"height\":1920,"
                 "\"output\":{\"kind\":\"local_file\",\"display_name\":\"smoke.png\",\"handle\":\"8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f61\"}},\"deadline_ms\":60000}", scene);
    snprintf(p, sizeof p, "%s/pkg_smoke_%d_vertical.png", argv[3], expect); paths[0] = p;
    st = t->run(m, req, paths, 1, NULL, &res, err, sizeof err);
    t_png_dims(p, &w, &h);
    t_case("pkg.render_preview_from_installed_layout", st == BBF_OK && w == 1080 && h == 1920, "%s", res ? strstr(res, "\"message\"") : err);
    if (expect) t_case("pkg.asset_packs_resolved", res && !strstr(res, "placeholder"), NULL);
    else t_case("pkg.cpu_only_no_packs_placeholder", res && strstr(res, "placeholder"), "CPU-only install without optional packs");
    if (res) t->free_mem(res);
    t_case("pkg.active_work_zero", d->active_work(m) == 0, NULL);
    d->destroy(m);
#if defined(_WIN32)
    FreeLibrary(lib);
#else
    dlclose(lib);
#endif
    free(req); free(scene); free(raw);
    return t_summary("dir_pkg_smoke");
}
