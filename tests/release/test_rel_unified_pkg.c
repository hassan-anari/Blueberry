/* PH09-REL-INT01 (release engineering) — unified engineering installation: optional packages through the EXISTING
 * package manager on an INSTALLED test-trust core.
 *
 * Usage: test_rel_unified_pkg install|check DATA_ROOT KIT_DIR
 *   DATA_ROOT  the installed core's per-user data root (%LOCALAPPDATA%\Blueberry of the scenario profile)
 *   KIT_DIR    the accepted Director engineering kit (packages.json + signed packages), REUSED byte for byte from the
 *              designated producing run 48769611455 (never rebuilt, never re-issued)
 * install: verifies the kit against the accepted identities, adds the kit's TEST key (test-trust build only, exactly as
 *          the product's own engineering-kit action does), imports bb.director, bb.materials.core and
 *          bb.assets.interior through bbf_pkg_import into the installation's package root, verifies each and resolves
 *          director_view@1 through the real native host (module availability).
 * check:   no import: the same packages are still active and verified and the module still resolves (after in-app
 *          update, repair and rollback of the core).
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
#include "cJSON.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* accepted identities (distribution-inventory.v1.json; Issue #79 comment 7621563447; PACK_CANONICAL_SUMS) */
static const struct { const char *id, *ver, *zip, *manifest; } k_accepted[] = {
    { "bb.director", "0.8.2", "e2aec9903598e11a9b5a60f22cd11fb32e9c0b4bf63c73b4d54184d4fc4a9485", "53c2c2ddf5b15fec7ce1221537f952c61fe244904bcc84fd301e4af4ca9c30db" },
    { "bb.materials.core", "1.0.1", "8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f", "796add12ca0a6136a53bc60af8a36d5a20a8df3bc172151f3c135ba33b5ba0fa" },
    { "bb.assets.interior", "1.0.1", "37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c", "10c10a91168b69f717a17d77482f922af2b1b1112e116c1f791005ad4fb7640a" },
};
#define NPKG 3
#define DIRECTOR_SIG_SHA "60ae59979b3285fda9e2a3de25bf93865344402c0fc0307e3fab36d5763fe670"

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
static void sha_of(const char *dir, const char *name, char out[65]) {
    char p[1400];
    uint64_t b;
    out[0] = 0;
    snprintf(p, sizeof p, "%s/%s", dir, name);
    if (bbf_sha256_file(p, out, &b) != BBF_OK) out[0] = 0;
}
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }

int main(int argc, char **argv) {
    const char *mode, *data_root, *kit;
    bbf_paths paths;
    bbf_pkg_config c;
    bbf_store_config sc;
    bbf_pkgmgr *pm = NULL;
    bbf_error e;
    char *txt = NULL, key_id[128] = "", pub[160] = "";
    size_t n = 0;
    int i, install;
    if (argc != 4 || (strcmp(argv[1], "install") && strcmp(argv[1], "check"))) {
        fprintf(stderr, "usage: test_rel_unified_pkg install|check DATA_ROOT KIT_DIR\n");
        return 2;
    }
    mode = argv[1]; data_root = argv[2]; kit = argv[3];
    install = !strcmp(mode, "install");
    memset(&e, 0, sizeof e);
    bbf_platform_init(NULL);

    /* the installed core's own layout (the same resolution bbf_app uses) */
    if (bbf_paths_resolve(&paths, data_root, &e) != BBF_OK) { t_case("U0.paths", 0, "%s", e.message); goto done; }
    {
        char p[1400];
        snprintf(p, sizeof p, "%s/packages.json", kit);
        if (bbf_read_file(p, &txt, &n) == BBF_OK) {
            cJSON *d = cJSON_ParseWithLength(txt, n);
            const cJSON *a = cJSON_GetObjectItemCaseSensitive(d, "test_key_id"), *b = cJSON_GetObjectItemCaseSensitive(d, "test_public_key");
            if (cJSON_IsString(a) && cJSON_IsString(b)) { bbf_strlcpy(key_id, a->valuestring, sizeof key_id); bbf_strlcpy(pub, b->valuestring, sizeof pub); }
            cJSON_Delete(d);
        }
        bbf_free(txt);
    }
    if (install) {   /* reuse, not re-issue: every kit byte must be the accepted identity */
        int ok = 1;
        char detail[600] = "", h[65], name[200];
        for (i = 0; i < NPKG; i++) {
            snprintf(name, sizeof name, "%s-%s.zip", k_accepted[i].id, k_accepted[i].ver);
            sha_of(kit, name, h);
            if (strcmp(h, k_accepted[i].zip)) { ok = 0; snprintf(detail + strlen(detail), sizeof detail - strlen(detail), "%s zip %.12s; ", k_accepted[i].id, h); }
            snprintf(name, sizeof name, "%s-%s.manifest.json", k_accepted[i].id, k_accepted[i].ver);
            sha_of(kit, name, h);
            if (strcmp(h, k_accepted[i].manifest)) { ok = 0; snprintf(detail + strlen(detail), sizeof detail - strlen(detail), "%s manifest %.12s; ", k_accepted[i].id, h); }
        }
        sha_of(kit, "bb.director-0.8.2.manifest.json.sig", h);
        if (strcmp(h, DIRECTOR_SIG_SHA)) { ok = 0; snprintf(detail + strlen(detail), sizeof detail - strlen(detail), "director sig %.12s", h); }
        t_case("U4.kit_is_the_accepted_identity", ok && key_id[0] && !strncmp(key_id, "test-", 5), "%s key=%s", ok ? "director 0.8.2 + packs 1.0.1 byte-identical (zip, manifest, sig)" : detail, key_id);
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
    /* the kit's TEST key is not persisted by a test-trust package manager: added in every run (as bb_director.c does) */
    {
        int rc = bbf_pkg_trust_add(pm, key_id, pub, "native,asset", &e);
        t_case("U4.test_trust_key_accepted", rc == BBF_OK || rc == BBF_E_CONFLICT, "%s %s", key_id, rc == BBF_OK || rc == BBF_E_CONFLICT ? "" : e.message);
    }
    for (i = 0; i < NPKG; i++) {
        char id[96], v[64] = "";
        int rc = BBF_OK, act;
        snprintf(id, sizeof id, "U4.install.%s", k_accepted[i].id);
        if (install) {
            memset(&e, 0, sizeof e);
            rc = bbf_pkg_import(pm, kit, k_accepted[i].id, k_accepted[i].ver, NULL, &e);
            t_case(id, rc == BBF_OK, "%s %s %s", k_accepted[i].ver, bbf_status_name(rc), rc ? e.message : "");
        }
        act = bbf_pkg_active(pm, k_accepted[i].id, v, sizeof v, NULL, 0) == 1 && !strcmp(v, k_accepted[i].ver);
        snprintf(id, sizeof id, "U5.active_and_verified.%s", k_accepted[i].id);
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
        bbf_module_inst *mi = NULL;
        const void *t = NULL;
        memset(&e, 0, sizeof e);
        memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 1;
        js = bbf_jobs_new(&jc, &e);
        if (js && bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK) {
            memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = js; hc.trust = &g; hc.locale = "en";
            h = bbf_host_new(&hc, &e);
            if (h) {
                bbf_pkg_set_loaded_query(pm, is_loaded_cb, h);
                bbf_host_declare(h, "bb.director", "bb.director", NULL);
                memset(&e, 0, sizeof e);
                t = bbf_host_require(h, BBF_CAP_DIRECTOR_VIEW_V1, &mi, &e);
            }
        }
        t_case("U6.module_available.director_view@1", t != NULL, "%s", t ? "resolved through the native host (signed package, test-trust gate)" : e.message);
        if (h) { bbf_pkg_set_loaded_query(pm, NULL, NULL); bbf_host_free(h); }
        if (js) bbf_jobs_free(js);
    }
    {
        char *j = bbf_pkg_list_json(pm, &e);
        if (j) { printf("PACKAGES %s\n", j); bbf_free(j); }
    }
done:
    if (pm) bbf_pkg_close(pm);
    printf("SUMMARY test_rel_unified_pkg mode=%s pass=%d fail=%d\n", mode, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
