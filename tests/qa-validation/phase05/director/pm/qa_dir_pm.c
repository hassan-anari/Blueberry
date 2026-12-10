/* PH05-M-QA01 — the canonical Director packages through the REAL package manager (QA-owned, CI only).
 * Links bb_packages_testtrust (src/packages built with BBF_PKG_TEST_TRUST=1; the only build in which a "test-*" key can be
 * trusted) and uses the public contract include/bbf/bbf_pkg.h only. Then loads the installed bb_director.dll exactly as
 * the Core host does (src/core/bbf_host.c: package_dir = folder of the verified entry binary) and asks it to use a pinned
 * asset pack installed by the same package manager.
 *
 *   qa_dir_pm ROOT CANON GPU HIST QAVAR
 *     CANON  dir with the canonical bb.director / bb.materials.core / bb.assets.interior archives+manifests+sigs (artifacts 16302699748 + 16303298835)
 *     GPU    dir with bb.director.gpu.r3d-0.5.0.* (artifact 16305037400)
 *     HIST   dir with the superseded 8912a46 bb.director-0.5.0.* (artifact 16301829241), or "-"
 *     QAVAR  dir with QA diagnostic re-signed asset packs (pack_identity_sha256 removed; NOT canonical), or "-"
 * PH05-M02 targeted validation copy (CORRECTIONS.md C-03): CANON = bb.director 0.5.2 + asset packs 1.0.1 (run 48372999699),
 * GPU = bb.director.gpu.r3d 0.5.2 (same run); HIST = a QA diagnostic bb.director 0.5.2 with different archive bytes, validly
 * signed with the public test key (no superseded build of 0.5.2 exists); QAVAR = "-" (the canonical 1.0.1 manifests are
 * schema-1 conformant, so the F2 work-around variant is no longer needed and PM20/PM21 are skipped). */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_file.h"
#include "bbf_interop_v1.h"
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_KEY_ID "test-director-ci"
#define TEST_PUB "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00"
static int g_fail, g_pass;
static void rec(const char *id, const char *st, const char *fmt, ...) {
    char d[2400]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %-5s %s\n", st, id, d); fflush(stdout);
    if (!strcmp(st, "FAIL")) g_fail++; else if (!strcmp(st, "PASS")) g_pass++;
}
#define CHECK(id, c, ...) rec(id, (c) ? "PASS" : "FAIL", __VA_ARGS__)

static bbf_pkgmgr *open_pm(const char *root, const char *sub, int trust, bbf_error *e) {
    char r[800], pk[800], tmp[800], u[800], b[800]; bbf_pkg_config c; bbf_store_config sc; bbf_pkgmgr *pm;
    snprintf(r, sizeof r, "%s/%s", root, sub);
    snprintf(pk, sizeof pk, "%s/packages", r); snprintf(tmp, sizeof tmp, "%s/temp", r); snprintf(u, sizeof u, "%s/user", r); snprintf(b, sizeof b, "%s/backups", r);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(b);
    memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    if (!(pm = bbf_pkg_open(&c, e))) return NULL;
    memset(&sc, 0, sizeof sc); sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    if (trust && bbf_pkg_trust_add(pm, TEST_KEY_ID, TEST_PUB, "native,asset", e) != BBF_OK) { printf("  trust_add: %s\n", e->message); bbf_pkg_close(pm); return NULL; }
    return pm;
}
static int imp(bbf_pkgmgr *pm, const char *dir, const char *id, const char *ver, bbf_error *e) { memset(e, 0, sizeof *e); return bbf_pkg_import(pm, dir, id, ver, NULL, e); }

/* minimal director@1 run through the installed DLL */
static void hlog(int l, const char *m, const char *s) { (void)l; (void)m; (void)s; }
static int run_scene(const char *dll, const char *pkgdir, const char *scene, const char *out_png, char *msg, size_t mc, int *valid) {
    HMODULE h = LoadLibraryA(dll); bbf_module_entry_fn f; const bbf_module_desc *d; bbf_module_inst *m = NULL; const bbf_engine_v1 *e; bbf_host_api host; char err[300], *res = NULL, *req; int st; size_t n;
    const char *pp[1] = { out_png };
    if (!h) return -100;
    f = (bbf_module_entry_fn)(void *)GetProcAddress(h, BBF_MODULE_ENTRY_SYMBOL); if (!f || !(d = f(BBF_MODULE_ABI))) return -101;
    memset(&host, 0, sizeof host); host.abi = 1; host.size = sizeof host; host.core_api = BBF_CORE_API_VERSION; host.log = hlog;
    if (d->create(&host, pkgdir, &m, err, sizeof err) != BBF_OK) return -102;
    e = (const bbf_engine_v1 *)d->query(m, BBF_CAP_DIRECTOR_V1);
    n = strlen(scene) + 1024; req = (char *)malloc(n);
    snprintf(req, n, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"a1b2c3d4-0000-4000-8000-0000000000aa\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{\"schema\":\"blueberry.director_validate_request.v1\",\"scene\":%s},\"deadline_ms\":null}", scene);
    st = e->run(m, req, NULL, 0, NULL, &res, err, sizeof err);
    *valid = res && strstr(res, "\"valid\":true") != NULL; e->free_mem(res); res = NULL;
    snprintf(req, n, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"a1b2c3d4-0000-4000-8000-0000000000ab\",\"capability\":\"director@1\",\"operation\":\"render_preview\",\"input\":{\"schema\":\"blueberry.director_preview_request.v1\",\"scene\":%s,\"shot_id\":\"wide\",\"width\":320,\"height\":180,\"output\":{\"kind\":\"local_file\",\"display_name\":\"p.png\",\"handle\":\"0e1f2a3b-4c5d-4e6f-8a7b-8c9d0e1f2a3b\"}},\"deadline_ms\":null}", scene);
    st = e->run(m, req, pp, 1, NULL, &res, err, sizeof err);
    msg[0] = 0; if (res) { const char *q = strstr(res, "\"message\":"); snprintf(msg, mc, "%.200s", q ? q + 10 : ""); }
    e->free_mem(res); free(req); d->destroy(m); FreeLibrary(h);
    return st;
}

int main(int argc, char **argv) {
    const char *root, *canon, *gpu, *hist, *qav; bbf_error e; bbf_pkgmgr *pm; int rc, rc2; char v[64], dir[1024], dll[1024], gdll[1024];
    if (argc != 6) { fprintf(stderr, "usage: qa_dir_pm ROOT CANON GPU HIST QAVAR\n"); return 2; }
    root = argv[1]; canon = argv[2]; gpu = argv[3]; hist = argv[4]; qav = argv[5];
    memset(&e, 0, sizeof e);
    /* untrusted first: nothing imports without the signer */
    pm = open_pm(root, "untrusted", 0, &e);
    rc = pm ? imp(pm, canon, "bb.director", "0.5.2", &e) : -999;
    CHECK("PM00", rc == BBF_E_UNTRUSTED || rc == BBF_E_VERIFY, "no trust key: import of bb.director 0.5.2 refused -> %d (%s) %s", rc, bbf_status_name(rc), e.message);
    if (pm) bbf_pkg_close(pm);

    pm = open_pm(root, "main", 1, &e);
    if (!pm) { rec("PM01", "FAIL", "open test-trust package manager: %s", e.message); return 1; }
    rc = imp(pm, canon, "bb.director", "0.5.2", &e);
    CHECK("PM01", rc == BBF_OK && bbf_pkg_active(pm, "bb.director", v, sizeof v, dir, sizeof dir) == 1 && !strcmp(v, "0.5.2"), "real bbf_pkg import of the canonical bb.director 0.5.2 (class native) -> rc %d %s; active dir %s", rc, rc ? e.message : "", rc ? "" : dir);
    rc = bbf_pkg_native_entry(pm, "bb.director", dll, sizeof dll, &e);
    CHECK("PM02", rc == BBF_OK && strstr(dll, "bb_director.dll"), "bbf_pkg_native_entry re-verifies and returns the entry binary -> rc %d %s", rc, rc ? e.message : dll);
    rc = imp(pm, canon, "bb.director", "0.5.2", &e);
    CHECK("PM03", rc == BBF_OK || rc == BBF_E_CONFLICT, "re-import of the identical canonical package is idempotent or refused, never a second copy -> %d", rc);
    rc = imp(pm, canon, "bb.materials.core", "1.0.1", &e);
    CHECK("PM04", rc == BBF_OK && bbf_pkg_active(pm, "bb.materials.core", v, sizeof v, NULL, 0) == 1, "real import of the canonical bb.materials.core 1.0.1 (class asset) -> rc %d (%s) %s", rc, bbf_status_name(rc), rc ? e.message : "");
    rc2 = imp(pm, canon, "bb.assets.interior", "1.0.1", &e);
    CHECK("PM05", rc2 == BBF_OK && bbf_pkg_active(pm, "bb.assets.interior", v, sizeof v, NULL, 0) == 1, "real import of the canonical bb.assets.interior 1.0.1 (class asset, depends bb.materials.core 1.0.1) -> rc %d (%s) %s", rc2, bbf_status_name(rc2), rc2 ? e.message : "");
    rc = imp(pm, gpu, "bb.director.gpu.r3d", "0.5.2", &e);
    CHECK("PM06", rc == BBF_OK && bbf_pkg_active(pm, "bb.director.gpu.r3d", v, sizeof v, NULL, 0) == 1, "real import of bb.director.gpu.r3d 0.5.2 (class native, depends bb.director 0.5.2) -> rc %d %s", rc, rc ? e.message : "");
    rc = bbf_pkg_native_entry(pm, "bb.director.gpu.r3d", gdll, sizeof gdll, &e);
    {   HMODULE h = rc == BBF_OK ? LoadLibraryExA(gdll, NULL, DONT_RESOLVE_DLL_REFERENCES) : NULL; int has_entry = h && GetProcAddress(h, BBF_MODULE_ENTRY_SYMBOL) != NULL, has_be = h && GetProcAddress(h, "bb3d_gpu_get_backend") != NULL;
        rec("PM07", rc == BBF_OK && !has_entry ? "INFO" : "INFO", "GPU package entry via bbf_pkg_native_entry -> rc %d; the binary exports bbf_module_entry: %s, bb3d_gpu_get_backend: %s (the Core module host would refuse it: \"entry point bbf_module_entry missing\")", rc, has_entry ? "yes" : "no", has_be ? "yes" : "no");
        if (h) FreeLibrary(h); }
    if (strcmp(hist, "-")) {
        rc = imp(pm, hist, "bb.director", "0.5.2", &e);
        rc2 = bbf_pkg_native_entry(pm, "bb.director", gdll, sizeof gdll, &e);
        CHECK("PM08", rc != BBF_OK && rc2 == BBF_OK, "[QA diagnostic, not canonical] validly test-signed bb.director 0.5.2 with different archive bytes (same id@version) over the canonical one -> rc %d (%s); canonical entry still verifies (%d)", rc, bbf_status_name(rc), rc2);
    }
    /* the installed engine, as the Core host loads it, with an installed pinned pack */
    {   char pkgdir[1024], msg[300], out[1024]; int st, valid; size_t n = strlen(dll);
        const char *scene = "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\",\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"pm\"},\"units\":\"m\",\"up_axis\":\"z\",\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},\"objects\":[{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]}],\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}}],\"asset_packages\":[{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159\"},{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"7ff54f913f56d9114df5e8c01f8ac4b6a35022da6580807365e0ab93c04c100c\"}]}";
        snprintf(pkgdir, sizeof pkgdir, "%s", dll); while (n && pkgdir[n - 1] != '/' && pkgdir[n - 1] != '\\') n--; if (n) pkgdir[n - 1] = 0;
        snprintf(out, sizeof out, "%s/pm_render.png", root);
        if (bbf_pkg_active(pm, "bb.assets.interior", v, sizeof v, NULL, 0) == 1) {
            st = run_scene(dll, pkgdir, scene, out, msg, sizeof msg, &valid);
            CHECK("PM10", st == BBF_OK && !strstr(msg, "placeholder"), "engine loaded from the PM store (package_dir = %s) renders a scene pinning the PM-installed bb.assets.interior: rc %d, valid %d, message %s", pkgdir, st, valid, msg);
        } else rec("PM10", "FAIL", "skipped with the canonical asset packs: they did not import (PM04/PM05)");
    }
    bbf_pkg_close(pm);

    /* dependency enforcement in a fresh store */
    pm = open_pm(root, "deps", 1, &e);
    rc = pm ? imp(pm, gpu, "bb.director.gpu.r3d", "0.5.2", &e) : -999;
    CHECK("PM11", rc != BBF_OK && (!pm || bbf_pkg_active(pm, "bb.director.gpu.r3d", v, sizeof v, NULL, 0) != 1), "bb.director.gpu.r3d without bb.director installed -> rc %d (%s) %s", rc, bbf_status_name(rc), e.message);
    if (pm) bbf_pkg_close(pm);
    /* QA diagnostic variant: asset packs re-signed without the extra manifest key */
    if (strcmp(qav, "-")) {
        char pkgdir[1024], msg[300], out[1024]; int st, valid; size_t n;
        const char *scene = "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\",\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"pm\"},\"units\":\"m\",\"up_axis\":\"z\",\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},\"objects\":[{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]}],\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}}],\"asset_packages\":[{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159\"},{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"7ff54f913f56d9114df5e8c01f8ac4b6a35022da6580807365e0ab93c04c100c\"}]}";
        pm = open_pm(root, "qavariant", 1, &e);
        rc = pm ? imp(pm, canon, "bb.director", "0.5.2", &e) : -999;
        rc2 = pm ? imp(pm, qav, "bb.materials.core", "1.0.1", &e) : -999;
        { int rc3 = pm ? imp(pm, qav, "bb.assets.interior", "1.0.1", &e) : -999;
          rec("PM20", rc == BBF_OK && rc2 == BBF_OK && rc3 == BBF_OK ? "PASS" : "FAIL", "[QA diagnostic, not canonical] asset packs re-signed with the same test key after removing \"pack_identity_sha256\": import rc %d / %d / %d %s", rc, rc2, rc3, e.message); }
        if (pm && bbf_pkg_native_entry(pm, "bb.director", dll, sizeof dll, &e) == BBF_OK) {
            n = strlen(dll); snprintf(pkgdir, sizeof pkgdir, "%s", dll); while (n && pkgdir[n - 1] != '/' && pkgdir[n - 1] != '\\') n--; if (n) pkgdir[n - 1] = 0;
            snprintf(out, sizeof out, "%s/pm_render_qavariant.png", root);
            st = run_scene(dll, pkgdir, scene, out, msg, sizeof msg, &valid);
            CHECK("PM21", st == BBF_OK && !strstr(msg, "placeholder"), "[QA diagnostic] engine loaded as the Core host loads it (package_dir = %s) finds the PM-installed pinned packs: rc %d, valid %d, message %s", pkgdir, st, valid, msg);
        }
        if (pm) bbf_pkg_close(pm);
    }
    /* tamper: one flipped byte in a copy of the canonical archive */
    {   char t[1024], src[1024], dst[1024]; char *b; size_t n2; const char *names[] = { "bb.director-0.5.2.zip", "bb.director-0.5.2.manifest.json", "bb.director-0.5.2.manifest.json.sig" }; int i;
        snprintf(t, sizeof t, "%s/tamper_in", root); bbf_mkdirs(t);
        for (i = 0; i < 3; i++) { snprintf(src, sizeof src, "%s/%s", canon, names[i]); snprintf(dst, sizeof dst, "%s/%s", t, names[i]);
            if (bbf_read_file(src, &b, &n2) == BBF_OK) { if (i == 0) b[n2 / 2] ^= 0x01; bbf_write_file_atomic(dst, b, n2); bbf_free(b); } }
        pm = open_pm(root, "tamper", 1, &e);
        rc = pm ? imp(pm, t, "bb.director", "0.5.2", &e) : -999;
        CHECK("PM30", rc != BBF_OK && (!pm || bbf_pkg_active(pm, "bb.director", v, sizeof v, NULL, 0) != 1), "canonical archive with one flipped byte -> rc %d (%s), nothing active", rc, bbf_status_name(rc));
        if (pm) bbf_pkg_close(pm);
    }
    printf("qa_dir_pm: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
