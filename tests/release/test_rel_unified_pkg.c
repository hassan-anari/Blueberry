/* PH09-REL-INT01 (release engineering) — unified engineering installation: optional packages through the EXISTING
 * package manager on an INSTALLED test-trust core.
 *
 * Usage: test_rel_unified_pkg install|check DATA_ROOT ENG_DIR
 *   DATA_ROOT  the installed core's per-user data root (%LOCALAPPDATA%\Blueberry of the scenario profile)
 *   ENG_DIR    the owner-acquired engineering/ folder (PH09-REL-INT02: acquire_installer_packages.py ->
 *              packaging/distribution/recovery/acquire_integrated_engineering.py, Draft Releases, never an artifact):
 *              director/, media/packages/{runtime.ffmpeg-min,module.media}/, asr/module.asr/, subtitle/packages/
 * install: verifies every file against the accepted identities, adds the engineering TEST keys (test-trust build only,
 *          exactly as the product's own engineering actions do), imports Director 0.8.2 + packs 1.0.1, runtime.ffmpeg-min
 *          8.1.4-bb.4, module.media 1.1.1, module.asr 1.1.0, font.base 1.0.0, bb.tpl.core 1.0.0 and bb.subtitle 1.1.0
 *          through bbf_pkg_import into the installation's package root, verifies each and resolves director_view@1,
 *          media@1, asr@1 and subtitle@1 through the real native host (module availability).
 * check:   no import: the same packages are still active and verified and the module still resolves (after in-app
 *          update, repair and rollback of the core).
 * sem:     BB-PRODUCT-INT06 (usage: test_rel_unified_pkg sem DATA_ROOT ENG_DIR SEM_DIR ENGINE_MANIFEST_SHA256): after
 *          `install`, the optional Semantic set acquired by the owner procedure (tools/release/acquire_semantic_optional.py:
 *          bb.subtitle 1.2.0-eng.1 + runtime.semantic-ort 1.32.0-bb.2 from the restricted drafts) plus the FAKE fixture model
 *          bb.semantic.test-fixture 0.0.1 (engines/semantic/packaging/make_packages.py fixture; TEST key
 *          test-j-semantic-model; no weights) is installed into the INSTALLED core's package root through the product's
 *          own installer (bbsem_install: engine + runtime product pins and compiled engineering keys; fixture model pins),
 *          subtitle@1 resolves from the FP32 engine through the host, then the set is removed and 1.1.0 is active again.
 * Output: "CASE id PASS|FAIL details" and "SUMMARY test_rel_unified_pkg pass=N fail=M". Never staged or shipped. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_interop.h"
#include "bbsem_install.h"   /* BB-PRODUCT-INT06: the product's optional Semantic installer (engines/semantic/activation) */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* accepted identities (packaging/distribution/package-inventory.v1.json + releases.v1.json; the same pins the integrated
 * product gate verifies: DIR_CANON_SUMS / DIR_PACK_SUMS / MEDIA_SUMS / ASR_SUMS / SUBTITLE_SUMS). Import order follows the
 * manifests' dependencies. TEST keys are PUBLIC keys of fixed-seed engineering signers (accepted only by a test-trust
 * package manager): Director kit index, src/ui/bb_media_run.c (Media/ASR), the Subtitle kit's test_key.json. */
#define DIRECTOR_SIG_SHA "60ae59979b3285fda9e2a3de25bf93865344402c0fc0307e3fab36d5763fe670"   /* bb.director-0.8.2.manifest.json.sig */
typedef struct pkg_row { const char *id, *ver, *sub, *zip, *manifest, *key, *pub, *allow; } pkg_row;
static const pkg_row k_accepted[] = {
    { "bb.director", "0.8.2", "director", "e2aec9903598e11a9b5a60f22cd11fb32e9c0b4bf63c73b4d54184d4fc4a9485", "53c2c2ddf5b15fec7ce1221537f952c61fe244904bcc84fd301e4af4ca9c30db", "test-director-ci", "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00", "native,asset" },
    { "bb.materials.core", "1.0.1", "director", "8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f", "796add12ca0a6136a53bc60af8a36d5a20a8df3bc172151f3c135ba33b5ba0fa", "test-director-ci", "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00", "native,asset" },
    { "bb.assets.interior", "1.0.1", "director", "37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c", "10c10a91168b69f717a17d77482f922af2b1b1112e116c1f791005ad4fb7640a", "test-director-ci", "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00", "native,asset" },
    { "runtime.ffmpeg-min", "8.1.4-bb.4", "media/packages/runtime.ffmpeg-min", "6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50", "9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f", "test-g-media-native", "e906b0e016e678e3f67e47215bf0f1abf47f3dcd8b4f64c74c7642127f25c9c2", "native" },
    { "module.media", "1.1.1", "media/packages/module.media", "3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4", "589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18", "test-g-media-native", "e906b0e016e678e3f67e47215bf0f1abf47f3dcd8b4f64c74c7642127f25c9c2", "native" },
    { "module.asr", "1.1.0", "asr/module.asr", "a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af", "6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e", "test-h-asr-native", "d87c98f88a745c3ac3a7a312bec420dac377fbce09be365a05263daec8e80563", "native" },
    { "font.base", "1.0.0", "subtitle/packages", "6a8db242ca1a9163263ace6a044e36a44bef5c949b41e825391012696b2faa61", "0993ecd5567fa1cab7ec78bba1690c9bad04d50473466776f3652acd547c9ff3", "test-bb-subtitle-ci", "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751", "native,data" },
    { "bb.tpl.core", "1.0.0", "subtitle/packages", "e34e7d08c07fb177e8ade83a1ed1ca55b8c1879d64eb1016a4407e39c3995fc4", "e3a06a25001244317918fef3344483004ac248ba2c92d48fdd878f2cf204fcc3", "test-bb-subtitle-ci", "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751", "native,data" },
    { "bb.subtitle", "1.1.0", "subtitle/packages", "ac5dd6362a06e67d1817166875076365976fe56e05cfaaf6e01e03bb2fe710c9", "d30b47065721ad31a2bf21c74aa9eb5aea2961966918a2f2ecd566229440317b", "test-bb-subtitle-ci", "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751", "native,data" },
};
#define NPKG ((int)(sizeof k_accepted / sizeof k_accepted[0]))
/* module availability: each module package's capability, resolved through the native host */
static const struct { const char *module, *cap; } k_caps[] = {
    { "bb.director", BBF_CAP_DIRECTOR_VIEW_V1 }, { "module.media", BBF_CAP_MEDIA_V1 }, { "module.asr", BBF_CAP_ASR_V1 }, { "bb.subtitle", BBF_CAP_SUBTITLE_V1 },
};

static int g_pass, g_fail;
static void t_case(const char *id, int ok, const char *fmt, ...) BBF_PRINTF(3, 4);
static void t_case(const char *id, int ok, const char *fmt, ...) {
    char d[900];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(d, sizeof d, fmt, ap);
    va_end(ap);
    printf("CASE %s %s %s\n", id, ok ? "PASS" : "FAIL", d);
    fflush(stdout);
    if (ok) g_pass++; else g_fail++;
}
/* formatting through vsnprintf: bounded, truncation is acceptable for diagnostics and paths are far below the caps */
static void fmtb(char *b, size_t cap, const char *f, ...) { va_list ap; va_start(ap, f); vsnprintf(b, cap, f, ap); va_end(ap); }
static void app(char *b, size_t cap, const char *f, ...) { size_t n = strlen(b); va_list ap; if (n + 1 >= cap) return; va_start(ap, f); vsnprintf(b + n, cap - n, f, ap); va_end(ap); }
static void sha_of(const char *dir, const char *name, char out[65]) {
    char p[1400];
    uint64_t b;
    out[0] = 0;
    fmtb(p, sizeof p, "%s/%s", dir, name);
    if (bbf_sha256_file(p, out, &b) != BBF_OK) out[0] = 0;
}
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }

/* ---- BB-PRODUCT-INT06: optional Semantic installation and removal on the installed core (see the header) */
static int subtitle_resolves(bbf_pkgmgr *pm, char *ver, size_t vcap, char *msg, size_t mcap) {
    bbf_trust_gate g; bbf_jobs_config jc; bbf_host_config hc; bbf_jobs *js = NULL; bbf_host *h = NULL; bbf_error e;
    const void *t = NULL; bbf_module_inst *mi = NULL;
    memset(&e, 0, sizeof e); ver[0] = 0; msg[0] = 0;
    memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 1;
    js = bbf_jobs_new(&jc, &e);
    if (js && bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK) {
        memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = js; hc.trust = &g; hc.locale = "en";
        h = bbf_host_new(&hc, &e);
    }
    if (h) { bbf_pkg_set_loaded_query(pm, is_loaded_cb, h); bbf_host_declare(h, "bb.subtitle", "bb.subtitle", NULL); t = bbf_host_require(h, BBF_CAP_SUBTITLE_V1, &mi, &e); }
    bbf_pkg_active(pm, "bb.subtitle", ver, vcap, NULL, 0);
    fmtb(msg, mcap, "%s", t ? "resolved through the native host (signed package, test-trust gate)" : e.message);
    if (h) { bbf_pkg_set_loaded_query(pm, NULL, NULL); bbf_host_free(h); }
    if (js) bbf_jobs_free(js);
    return t != NULL;
}
static void sem_scenario(bbf_pkgmgr *pm, const char *pkg_root, const char *dir, const char *engine_msha) {
    bbsem_install_pins p; bbsem_install_plan pl; char err[700] = "", v[64] = "", m[600]; int rc, ok;
    memset(&p, 0, sizeof p);
    p.runtime_id = "runtime.semantic-ort"; p.runtime_version = "1.32.0-bb.2"; p.runtime_manifest_sha256 = "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d";
    p.model_id = "bb.semantic.test-fixture"; p.model_version = "0.0.1"; p.model_onnx_name = "fake_int8.onnx";
    p.model_onnx_sha256 = "61ea2f7c6b7060e3d71965b68c5f24f6bb38993eb1e7e3e36f6bad5139594dab"; p.model_vocab_sha256 = "d793fedeade4adb8e2f77f9eb7f353abc4c6da9603f039cd1e572e47e3b0f90c";
    p.engine_id = "bb.subtitle"; p.engine_version = "1.2.0-eng.1"; p.engine_manifest_sha256 = engine_msha;
    p.runtime_key_id = "test-j-semantic-runtime"; p.runtime_key_pub = "7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2";
    p.model_key_id = "test-j-semantic-model"; p.model_key_pub = "ffd2c15259d9fd734b98f9994d4b298034c28b2edd67eb71dce40497ba37039b";
    bbf_pkg_active(pm, "bb.subtitle", v, sizeof v, NULL, 0);
    t_case("U10.precondition_rules_engine_1.1.0_active", !strcmp(v, "1.1.0") && bbsem_install_status(pm, &p, NULL, 0) == 0, "bb.subtitle %s; Semantic not installed (core-only installer, optional set acquired separately)", v);
    rc = bbsem_install_plan_from(dir, &p, &pl, err, sizeof err);
    t_case("U10.plan_exact_identities_and_sizes", rc == BBF_OK && !strcmp(pl.engine_manifest_sha256, engine_msha) && pl.engine_download > 0,
           "%s engine %.12s runtime %.12s; download %lld B, installed %lld B, required %lld B %s", bbf_status_name(rc), pl.engine_manifest_sha256,
           pl.runtime_manifest_sha256, (long long)pl.download_bytes, (long long)pl.installed_bytes, (long long)pl.required_bytes, err);
    if (rc != BBF_OK) return;
    rc = bbsem_install_run(pm, pkg_root, dir, &p, &pl, NULL, err, sizeof err);
    v[0] = 0; bbf_pkg_active(pm, "bb.subtitle", v, sizeof v, NULL, 0);
    t_case("U10.user_initiated_install", rc == BBF_OK && bbsem_install_status(pm, &p, NULL, 0) == 1 && !strcmp(v, "1.2.0-eng.1"),
           "%s; bb.subtitle %s active, runtime + fixture model active %s", bbf_status_name(rc), v, err);
    ok = subtitle_resolves(pm, v, sizeof v, m, sizeof m);
    t_case("U10.fp32_engine_resolves_subtitle@1", ok && !strcmp(v, "1.2.0-eng.1"), "bb.subtitle %s %s", v, m);
    rc = bbsem_install_remove(pm, NULL, &p, err, sizeof err);
    v[0] = 0; bbf_pkg_active(pm, "bb.subtitle", v, sizeof v, NULL, 0);
    t_case("U10.user_removal_restores_1.1.0", (rc == BBF_OK || (rc == BBF_E_BUSY && (strstr(err, "restart") || strstr(err, "next starts")))) && !strcmp(v, "1.1.0") &&
           bbsem_install_status(pm, &p, NULL, 0) == 0, "%s; bb.subtitle %s active %s", bbf_status_name(rc), v, err);
    ok = subtitle_resolves(pm, v, sizeof v, m, sizeof m);
    t_case("U10.rules_engine_resolves_after_removal", ok && !strcmp(v, "1.1.0"), "bb.subtitle %s %s", v, m);
}

int main(int argc, char **argv) {
    const char *mode, *data_root, *kit;
    bbf_paths paths;
    bbf_pkg_config c;
    bbf_store_config sc;
    bbf_pkgmgr *pm = NULL;
    bbf_error e;
    int i, install, sem;
    sem = argc == 6 && !strcmp(argv[1], "sem");
    if (!sem && (argc != 4 || (strcmp(argv[1], "install") && strcmp(argv[1], "check")))) {
        fprintf(stderr, "usage: test_rel_unified_pkg install|check DATA_ROOT ENG_DIR | sem DATA_ROOT ENG_DIR SEM_DIR ENGINE_MANIFEST_SHA256\n");
        return 2;
    }
    mode = argv[1]; data_root = argv[2]; kit = argv[3];
    install = !strcmp(mode, "install");
    memset(&e, 0, sizeof e);
    bbf_platform_init(NULL);

    /* the installed core's own layout (the same resolution bbf_app uses) */
    if (bbf_paths_resolve(&paths, data_root, &e) != BBF_OK) { t_case("U0.paths", 0, "%s", e.message); goto done; }
    if (install) {   /* reuse, not re-issue: every acquired byte must be the accepted identity */
        int ok = 1;
        char detail[700] = "", h[65], name[200], dir[1300];
        for (i = 0; i < NPKG; i++) {
            fmtb(dir, sizeof dir, "%s/%s", kit, k_accepted[i].sub);
            fmtb(name, sizeof name, "%s-%s.zip", k_accepted[i].id, k_accepted[i].ver);
            sha_of(dir, name, h);
            if (strcmp(h, k_accepted[i].zip)) { ok = 0; app(detail, sizeof detail, "%s zip %.12s; ", k_accepted[i].id, h); }
            fmtb(name, sizeof name, "%s-%s.manifest.json", k_accepted[i].id, k_accepted[i].ver);
            sha_of(dir, name, h);
            if (strcmp(h, k_accepted[i].manifest)) { ok = 0; app(detail, sizeof detail, "%s manifest %.12s; ", k_accepted[i].id, h); }
        }
        sha_of(kit, "director/bb.director-0.8.2.manifest.json.sig", h);
        if (strcmp(h, DIRECTOR_SIG_SHA)) { ok = 0; app(detail, sizeof detail, "director sig %.12s", h); }
        t_case("U4.acquired_packages_are_the_accepted_identities", ok, "%s", ok ? "9 packages byte-identical (archive + manifest; Director signature)" : detail);
    }
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c;
    c.packages_root = bbf_root(&paths, BBF_ROOT_PACKAGES); c.temp_root = bbf_root(&paths, BBF_ROOT_TEMP);
    c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    bbf_mkdirs(c.packages_root); bbf_mkdirs(c.temp_root);
    bbf_mkdirs(bbf_root(&paths, BBF_ROOT_USER)); bbf_mkdirs(bbf_root(&paths, BBF_ROOT_BACKUPS));
    if (!(pm = bbf_pkg_open(&c, &e))) { t_case("U4.package_manager_opens", 0, "%s", e.message); goto done; }
    memset(&sc, 0, sizeof sc);
    sc.abi = 1; sc.size = (uint32_t)sizeof sc;
    sc.user_root = bbf_root(&paths, BBF_ROOT_USER); sc.backups_root = bbf_root(&paths, BBF_ROOT_BACKUPS); sc.temp_root = c.temp_root;
    if (bbf_pkg_bind_storage(pm, &sc, &e) != BBF_OK) { t_case("U4.package_manager_opens", 0, "bind storage: %s", e.message); goto done; }
    /* TEST keys are not persisted by a test-trust package manager: added in every run (as the product's engineering
     * actions do: bb_director.c, bb_media_run.c bb_ma_engineering_trust, bb_subtitle.c) */
    {
        int ok = 1;
        char detail[400] = "";
        for (i = 0; i < NPKG; i++) {
            int rc = bbf_pkg_trust_add(pm, k_accepted[i].key, k_accepted[i].pub, k_accepted[i].allow, &e);
            if (rc != BBF_OK && rc != BBF_E_CONFLICT) { ok = 0; app(detail, sizeof detail, "%s: %s; ", k_accepted[i].key, e.message); }
        }
        t_case("U4.test_trust_keys_accepted", ok, "%s", ok ? "test-director-ci, test-g-media-native, test-h-asr-native, test-bb-subtitle-ci" : detail);
    }
    for (i = 0; i < NPKG; i++) {
        char id[96], v[64] = "";
        int rc = BBF_OK, act;
        fmtb(id, sizeof id, "U4.install.%s", k_accepted[i].id);
        if (install) {
            memset(&e, 0, sizeof e);
            char dir[1300];
            fmtb(dir, sizeof dir, "%s/%s", kit, k_accepted[i].sub);
            rc = bbf_pkg_import(pm, dir, k_accepted[i].id, k_accepted[i].ver, NULL, &e);
            t_case(id, rc == BBF_OK, "%s %s %s", k_accepted[i].ver, bbf_status_name(rc), rc ? e.message : "");
        }
        act = bbf_pkg_active(pm, k_accepted[i].id, v, sizeof v, NULL, 0) == 1 && !strcmp(v, k_accepted[i].ver);
        fmtb(id, sizeof id, "U5.active_and_verified.%s", k_accepted[i].id);
        memset(&e, 0, sizeof e);
        rc = act ? bbf_pkg_verify(pm, k_accepted[i].id, &e) : BBF_E_NOT_FOUND;
        t_case(id, act && rc == BBF_OK, "active=%s verify=%s %s", v[0] ? v : "-", bbf_status_name(rc), rc ? e.message : "");
    }
    {   /* U6: module availability through the real native host and the product's trust gate */
        bbf_trust_gate g;
        bbf_jobs_config jc;
        bbf_host_config hc;
        bbf_jobs *js = NULL;
        bbf_host *h = NULL;
        size_t k;
        memset(&e, 0, sizeof e);
        memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 1;
        js = bbf_jobs_new(&jc, &e);
        if (js && bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK) {
            memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = js; hc.trust = &g; hc.locale = "en";
            h = bbf_host_new(&hc, &e);
            if (h) bbf_pkg_set_loaded_query(pm, is_loaded_cb, h);
        }
        for (k = 0; k < sizeof k_caps / sizeof k_caps[0]; k++) {
            bbf_module_inst *mi = NULL;
            const void *t = NULL;
            char id[96];
            memset(&e, 0, sizeof e);
            if (h) { bbf_host_declare(h, k_caps[k].module, k_caps[k].module, NULL); t = bbf_host_require(h, k_caps[k].cap, &mi, &e); }
            fmtb(id, sizeof id, "U6.module_available.%s", k_caps[k].cap);
            t_case(id, t != NULL, "%s %s", k_caps[k].module, t ? "resolved through the native host (signed package, test-trust gate)" : e.message);
        }
        if (h) { bbf_pkg_set_loaded_query(pm, NULL, NULL); bbf_host_free(h); }
        if (js) bbf_jobs_free(js);
    }
    if (sem) sem_scenario(pm, c.packages_root, argv[4], argv[5]);
    {
        char *j = bbf_pkg_list_json(pm, &e);
        if (j) { printf("PACKAGES %s\n", j); bbf_free(j); }
    }
done:
    if (pm) bbf_pkg_close(pm);
    printf("SUMMARY test_rel_unified_pkg mode=%s pass=%d fail=%d\n", mode, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
