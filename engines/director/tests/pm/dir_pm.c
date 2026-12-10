/* PH05-M02 (M-DIRECTOR, CI only) — the canonical Director packages through the REAL package manager.
 * Links bb_packages_testtrust (src/packages built with BBF_PKG_TEST_TRUST=1, the only build in which a "test-*" key can be
 * trusted) and uses only the public contract include/bbf/bbf_pkg.h. Then loads the installed bb_director.dll exactly as
 * src/core/bbf_host.c does (bbf_pkg_native_entry -> LoadLibrary -> entry(1) -> create(host, folder of the entry binary))
 * and renders a scene that pins the asset packs the same package manager installed.
 *
 *   dir_pm ROOT CANON GPU DEVPKG DIR_VERSION PACK_VERSION
 *     ROOT          scratch root (one packages root per scenario below it)
 *     CANON         dir with the canonical bb.director / bb.materials.core / bb.assets.interior archives + manifests + sigs
 *     GPU           dir with bb.director.gpu.r3d-<DIR_VERSION>.*
 *     DEVPKG        the same canonical bb.director extracted in the development layout (<root>/<id>/<version>/, with the
 *                   asset packs beside it) — reference render for the image comparison
 * Output: "PASS|FAIL|INFO id details" lines; ROOT/<name>.png renders; ROOT/gpu_backend_path.txt (bbf_pkg-verified path of the
 * optional backend, for the TEST-ONLY engineering resolver step; product loading stays blocked, F8). */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include "bbf_interop_v1.h"
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_KEY_ID "test-director-ci"
#define TEST_PUB "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00"
static int g_fail, g_pass;
static const char *DV, *PV;
static void rec(const char *id, const char *st, const char *fmt, ...) {
    char d[3000]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %-5s %s\n", st, id, d); fflush(stdout);
    if (!strcmp(st, "FAIL")) g_fail++; else if (!strcmp(st, "PASS")) g_pass++;
}
#define CHECK(id, c, ...) rec(id, (c) ? "PASS" : "FAIL", __VA_ARGS__)

static char g_pkgroot[1024];
static const char *hpath(int k) { return k == BBF_ROOT_PACKAGES ? g_pkgroot : ""; }
static void hlog(int l, const char *m, const char *s) { (void)l; (void)m; (void)s; }

static bbf_pkgmgr *open_pm(const char *root, const char *sub, int trust, bbf_error *e, char *pkroot, size_t pkcap) {
    char r[900], pk[900], tmp[900], u[900], b[900]; bbf_pkg_config c; bbf_store_config sc; bbf_pkgmgr *pm;
    snprintf(r, sizeof r, "%s/%s", root, sub);
    snprintf(pk, sizeof pk, "%s/packages", r); snprintf(tmp, sizeof tmp, "%s/temp", r); snprintf(u, sizeof u, "%s/user", r); snprintf(b, sizeof b, "%s/backups", r);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(b);
    if (pkroot) snprintf(pkroot, pkcap, "%s", pk);
    memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    if (!(pm = bbf_pkg_open(&c, e))) return NULL;
    memset(&sc, 0, sizeof sc); sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    if (trust && bbf_pkg_trust_add(pm, TEST_KEY_ID, TEST_PUB, "native,asset", e) != BBF_OK) { printf("  trust_add: %s\n", e->message); bbf_pkg_close(pm); return NULL; }
    return pm;
}
static int imp(bbf_pkgmgr *pm, const char *dir, const char *id, const char *ver, bbf_error *e) { memset(e, 0, sizeof *e); return bbf_pkg_import(pm, dir, id, ver, NULL, e); }

/* canonical identity (provenance.pack_identity_sha256 in the signed manifest) — F2 moved it there */
static int manifest_identity(const char *canon, const char *id, const char *ver, char out[65]) {
    char p[1024], *b = NULL, *q; size_t n;
    snprintf(p, sizeof p, "%s/%s-%s.manifest.json", canon, id, ver);
    out[0] = 0;
    if (bbf_read_file(p, &b, &n) != BBF_OK) return -1;
    q = strstr(b, "\"pack_identity_sha256\": \"");
    if (q) { memcpy(out, q + 25, 64); out[64] = 0; }
    { int top = strstr(b, "\n \"pack_identity_sha256\"") != NULL; bbf_free(b); return q && !top ? 0 : -1; }
}

static char *scene_json(const char *mat, const char *ast) {
    char *s = (char *)malloc(4096);
    snprintf(s, 4096, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\","
        "\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"pm\",\"fa\":\"\\u0635\\u062d\\u0646\\u0647\"},\"units\":\"m\",\"up_axis\":\"z\","
        "\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},"
        "\"objects\":[{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},{\"id\":\"chair\",\"asset\":\"chair_arm_modern\",\"pos\":[1.6,0.8,0],\"rot\":[0,0,-30],\"scale\":[1,1,1]}],"
        "\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}}],"
        "\"asset_packages\":[{\"package_id\":\"bb.assets.interior\",\"version\":\"%s\",\"sha256\":\"%s\"},{\"package_id\":\"bb.materials.core\",\"version\":\"%s\",\"sha256\":\"%s\"}]}",
        PV, ast, PV, mat);
    return s;
}
/* load the engine like the Core host and render; *placeholder = message mentions placeholders */
static int run_scene(const char *dll, const char *pkgdir, const bbf_host_api *host, const char *scene, const char *out_png, int *valid, int *placeholder, char *msg, size_t mc) {
    HMODULE h; bbf_module_entry_fn f; const bbf_module_desc *d; bbf_module_inst *m = NULL; const bbf_engine_v1 *e; char err[300], *res = NULL, *req; int st, aw; size_t n;
    const char *pp[1] = { out_png };
    wchar_t w[1024];
    MultiByteToWideChar(CP_UTF8, 0, dll, -1, w, 1024);
    if (!(h = LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH))) return -100;
    f = (bbf_module_entry_fn)(void *)GetProcAddress(h, BBF_MODULE_ENTRY_SYMBOL); if (!f || !(d = f(BBF_MODULE_ABI))) { FreeLibrary(h); return -101; }
    if (d->create(host, pkgdir, &m, err, sizeof err) != BBF_OK) { FreeLibrary(h); return -102; }
    e = (const bbf_engine_v1 *)d->query(m, BBF_CAP_DIRECTOR_V1);
    n = strlen(scene) + 1024; req = (char *)malloc(n);
    snprintf(req, n, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"a1b2c3d4-0000-4000-8000-0000000000aa\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{\"schema\":\"blueberry.director_validate_request.v1\",\"scene\":%s},\"deadline_ms\":null}", scene);
    st = e->run(m, req, NULL, 0, NULL, &res, err, sizeof err);
    *valid = res && strstr(res, "\"valid\":true") != NULL; e->free_mem(res); res = NULL;
    snprintf(req, n, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"a1b2c3d4-0000-4000-8000-0000000000ab\",\"capability\":\"director@1\",\"operation\":\"render_preview\",\"input\":{\"schema\":\"blueberry.director_preview_request.v1\",\"scene\":%s,\"shot_id\":\"wide\",\"width\":640,\"height\":360,\"output\":{\"kind\":\"local_file\",\"display_name\":\"p.png\",\"handle\":\"0e1f2a3b-4c5d-4e6f-8a7b-8c9d0e1f2a3b\"}},\"deadline_ms\":60000}", scene);
    st = e->run(m, req, pp, 1, NULL, &res, err, sizeof err);
    msg[0] = 0; *placeholder = -1;
    if (res) { const char *q = strstr(res, "\"message\":"); snprintf(msg, mc, "%.220s", q ? q + 10 : ""); *placeholder = strstr(res, "placeholder") != NULL; }
    e->free_mem(res); free(req);
    aw = d->active_work(m);
    d->destroy(m); FreeLibrary(h);
    return aw ? -103 : st;
}
static void dirname_of(const char *p, char *out, size_t cap) { size_t n = strlen(p); snprintf(out, cap, "%s", p); while (n && out[n - 1] != '/' && out[n - 1] != '\\') n--; if (n) out[n - 1] = 0; }
static void sha_file(const char *p, char out[65]) { uint64_t b; out[0] = 0; if (bbf_sha256_file(p, out, &b) != BBF_OK) out[0] = 0; }

int main(int argc, char **argv) {
    const char *root, *canon, *gpu, *devpkg; bbf_error e; bbf_pkgmgr *pm; int rc, rc2; char v[64], dir[1024], dll[1024], gdll[1024], pkroot[1024];
    char mat[65], ast[65], cmat[65], cast[65], p[1200];
    if (argc != 7) { fprintf(stderr, "usage: dir_pm ROOT CANON GPU DEVPKG DIR_VERSION PACK_VERSION\n"); return 2; }
    root = argv[1]; canon = argv[2]; gpu = argv[3]; devpkg = argv[4]; DV = argv[5]; PV = argv[6];
    memset(&e, 0, sizeof e);
    /* F2: identity lives in provenance, not at top level */
    CHECK("P000", !manifest_identity(canon, "bb.materials.core", PV, cmat) && !manifest_identity(canon, "bb.assets.interior", PV, cast),
          "canonical asset manifests carry pack_identity_sha256 only inside provenance: materials %s, interior %s", cmat, cast);

    pm = open_pm(root, "untrusted", 0, &e, NULL, 0);
    rc = pm ? imp(pm, canon, "bb.director", DV, &e) : -999;
    CHECK("P001", rc == BBF_E_UNTRUSTED || rc == BBF_E_VERIFY, "no trust key: bb.director %s refused -> %d (%s)", DV, rc, bbf_status_name(rc));
    if (pm) bbf_pkg_close(pm);

    pm = open_pm(root, "main pm", 1, &e, pkroot, sizeof pkroot);
    if (!pm) { rec("P002", "FAIL", "open test-trust package manager: %s", e.message); return 1; }
    rc = imp(pm, canon, "bb.director", DV, &e);
    CHECK("P002", rc == BBF_OK && bbf_pkg_active(pm, "bb.director", v, sizeof v, dir, sizeof dir) == 1 && !strcmp(v, DV), "real bbf_pkg import of canonical bb.director %s (native) -> %d %s; active payload %s", DV, rc, rc ? e.message : "", rc ? "" : dir);
    rc = bbf_pkg_native_entry(pm, "bb.director", dll, sizeof dll, &e);
    CHECK("P003", rc == BBF_OK && strstr(dll, "bb_director.dll"), "bbf_pkg_native_entry re-verifies the entry -> %d %s", rc, rc ? e.message : dll);
    rc = imp(pm, canon, "bb.assets.interior", PV, &e);
    CHECK("P004", rc != BBF_OK && bbf_pkg_active(pm, "bb.assets.interior", v, sizeof v, NULL, 0) != 1, "bb.assets.interior %s before its exact dependency bb.materials.core %s -> refused %d (%s) %s", PV, PV, rc, bbf_status_name(rc), e.message);
    rc = imp(pm, canon, "bb.materials.core", PV, &e);
    CHECK("P005", rc == BBF_OK && bbf_pkg_active(pm, "bb.materials.core", v, sizeof v, NULL, 0) == 1 && !strcmp(v, PV), "F2: real import of canonical bb.materials.core %s (asset, schema 1) -> %d (%s) %s", PV, rc, bbf_status_name(rc), rc ? e.message : "");
    rc = imp(pm, canon, "bb.assets.interior", PV, &e);
    CHECK("P006", rc == BBF_OK && bbf_pkg_active(pm, "bb.assets.interior", v, sizeof v, dir, sizeof dir) == 1, "F2: real import of canonical bb.assets.interior %s (asset, depends bb.materials.core %s) -> %d (%s) %s", PV, PV, rc, bbf_status_name(rc), rc ? e.message : dir);
    rc = imp(pm, canon, "bb.materials.core", PV, &e);
    CHECK("P007", rc == BBF_OK || rc == BBF_E_CONFLICT, "identical re-import of bb.materials.core %s is idempotent, never a second copy -> %d", PV, rc);
    /* installed identity == canonical identity == what scenes pin */
    snprintf(p, sizeof p, "%s/store/bb.materials.core/%s/payload/pack.json", pkroot, PV); sha_file(p, mat);
    snprintf(p, sizeof p, "%s/store/bb.assets.interior/%s/payload/pack.json", pkroot, PV); sha_file(p, ast);
    CHECK("P008", mat[0] && ast[0] && !strcmp(mat, cmat) && !strcmp(ast, cast), "store payload SHA-256(pack.json) equals the signed provenance identity (materials %.12s, interior %.12s)", mat, ast);
    rc = imp(pm, gpu, "bb.director.gpu.r3d", DV, &e);
    CHECK("P009", rc == BBF_OK && bbf_pkg_active(pm, "bb.director.gpu.r3d", v, sizeof v, NULL, 0) == 1, "bb.director.gpu.r3d %s (class native, depends bb.director %s) imports -> %d %s", DV, DV, rc, rc ? e.message : "");
    rc = bbf_pkg_native_entry(pm, "bb.director.gpu.r3d", gdll, sizeof gdll, &e);
    {   wchar_t w[1024]; HMODULE h; int has_entry = 0, has_be = 0; FILE *o;
        MultiByteToWideChar(CP_UTF8, 0, gdll, -1, w, 1024);
        h = rc == BBF_OK ? LoadLibraryExW(w, NULL, DONT_RESOLVE_DLL_REFERENCES) : NULL;
        has_entry = h && GetProcAddress(h, BBF_MODULE_ENTRY_SYMBOL) != NULL; has_be = h && GetProcAddress(h, "bb3d_gpu_get_backend") != NULL;
        if (h) FreeLibrary(h);
        CHECK("P010", rc == BBF_OK && !has_entry && has_be, "F8: the GPU package entry is a runtime library (bb3d_gpu_get_backend: %s), not a native module (bbf_module_entry: %s); the Core module host must not load it as a module (product route blocked, see COMPAT proposal)", has_be ? "yes" : "no", has_entry ? "yes" : "no");
        snprintf(p, sizeof p, "%s/gpu_backend_path.txt", root);
        if (rc == BBF_OK && (o = fopen(p, "wb")) != NULL) { fputs(gdll, o); fclose(o); }
    }
    /* F3: the installed engine, as the Core host loads it, with the PM-installed pinned packs */
    {   char pkgdir[1024], msg[300], out[1200], h1[65], h2[65], h3[65], h0[65], *scene = scene_json(mat, ast), *nopin; int st, valid, ph; bbf_host_api host;
        dirname_of(dll, pkgdir, sizeof pkgdir);
        snprintf(out, sizeof out, "%s/pm_store_render.png", root);
        st = run_scene(dll, pkgdir, NULL, scene, out, &valid, &ph, msg, sizeof msg); sha_file(out, h1);
        CHECK("P011", st == BBF_OK && valid && ph == 0, "F3: engine loaded from the PM store (package_dir = %s, host table without services) resolves the PM-installed pinned packs: rc %d valid %d placeholder %d message %s", pkgdir, st, valid, ph, msg);
        memset(&host, 0, sizeof host); host.abi = BBF_MODULE_ABI; host.size = (uint32_t)sizeof host; host.core_api = BBF_CORE_API_VERSION; host.log = hlog; host.path = hpath;
        snprintf(g_pkgroot, sizeof g_pkgroot, "%s", pkroot);
        snprintf(out, sizeof out, "%s/pm_hostroot_render.png", root);
        st = run_scene(dll, "", &host, scene, out, &valid, &ph, msg, sizeof msg); sha_file(out, h2);
        CHECK("P012", st == BBF_OK && valid && ph == 0 && !strcmp(h1, h2), "F3: same through host->path(BBF_ROOT_PACKAGES) = %s: rc %d placeholder %d, image identical %d", pkroot, st, ph, !strcmp(h1, h2));
        snprintf(p, sizeof p, "%s/bb_director.dll", devpkg);
        snprintf(out, sizeof out, "%s/pm_dev_render.png", root);
        st = run_scene(p, devpkg, NULL, scene, out, &valid, &ph, msg, sizeof msg); sha_file(out, h3);
        CHECK("P013", st == BBF_OK && ph == 0 && h1[0] && !strcmp(h1, h3), "F3 image check: PM-store render %.16s == development-layout render %.16s of the same canonical packages (%s)", h1, h3, devpkg);
        nopin = scene_json("0000000000000000000000000000000000000000000000000000000000000000", "0000000000000000000000000000000000000000000000000000000000000000");
        snprintf(out, sizeof out, "%s/pm_mismatch_render.png", root);
        st = run_scene(dll, pkgdir, NULL, nopin, out, &valid, &ph, msg, sizeof msg); sha_file(out, h0);
        CHECK("P014", st == BBF_OK && ph == 1 && !valid && strcmp(h0, h1), "wrong pinned identity with the same installed versions -> placeholders, never substituted (valid %d, placeholder %d)", valid, ph);
        free(scene); free(nopin);
    }
    bbf_pkg_close(pm);

    pm = open_pm(root, "deps", 1, &e, NULL, 0);
    rc = pm ? imp(pm, gpu, "bb.director.gpu.r3d", DV, &e) : -999;
    CHECK("P020", rc != BBF_OK && (!pm || bbf_pkg_active(pm, "bb.director.gpu.r3d", v, sizeof v, NULL, 0) != 1), "bb.director.gpu.r3d without bb.director -> %d (%s)", rc, bbf_status_name(rc));
    if (pm) bbf_pkg_close(pm);
    {   char t[1024], src[1200], dst[1200]; char *b; size_t n2; int i; char names[3][200];
        snprintf(names[0], 200, "bb.assets.interior-%s.zip", PV); snprintf(names[1], 200, "bb.assets.interior-%s.manifest.json", PV); snprintf(names[2], 200, "bb.assets.interior-%s.manifest.json.sig", PV);
        snprintf(t, sizeof t, "%s/tamper_in", root); bbf_mkdirs(t);
        for (i = 0; i < 3; i++) { snprintf(src, sizeof src, "%s/%s", canon, names[i]); snprintf(dst, sizeof dst, "%s/%s", t, names[i]);
            if (bbf_read_file(src, &b, &n2) == BBF_OK) { if (i == 0) b[n2 / 2] ^= 0x01; bbf_write_file_atomic(dst, b, n2); bbf_free(b); } }
        snprintf(src, sizeof src, "%s/bb.materials.core-%s.zip", canon, PV);
        pm = open_pm(root, "tamper", 1, &e, NULL, 0);
        rc2 = pm ? imp(pm, canon, "bb.materials.core", PV, &e) : -999;
        rc = pm ? imp(pm, t, "bb.assets.interior", PV, &e) : -999;
        CHECK("P021", rc2 == BBF_OK && rc != BBF_OK && (!pm || bbf_pkg_active(pm, "bb.assets.interior", v, sizeof v, NULL, 0) != 1), "canonical asset archive with one flipped byte -> %d (%s), nothing active", rc, bbf_status_name(rc));
        if (pm) bbf_pkg_close(pm);
    }
    printf("dir_pm: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
