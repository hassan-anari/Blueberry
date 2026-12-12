/* PRODUCTION library checks (links bb_packages through bbf_app, exactly like the shipped `blueberry`).
 * F-04: no runtime trust-root insertion, empty compiled-in roots, fixture keys refused even when present in a store.
 * Owner: D-PACKAGES. */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include "pkg_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    bbf_error e;
    bbf_pkg_config c;
    bbf_pkgmgr *pm;
    char root[512], pk[600], tmp[600];
    bbf_platform_init(&e);
    snprintf(root, sizeof root, "%s/bbpkg-prod-%lld", "/tmp", (long long)bbf_unix_ms());
#if defined(_WIN32)
    { const char *t = getenv("TEMP"); snprintf(root, sizeof root, "%s\\bbpkg-prod-%lld", t ? t : ".", (long long)bbf_unix_ms()); }
#endif
    snprintf(pk, sizeof pk, "%s/packages", root);
    snprintf(tmp, sizeof tmp, "%s/temp", root);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    CHECK(pkg_trust_is_test_build() == 0);                       /* this binary links the production library */
    pm = bbf_pkg_open(&c, &e);
    CHECK(pm != NULL);
    if (!pm) return CHECK_DONE("test_pkg_production");
    CHECK(bbf_pkg_trust_count(pm) == 0);                         /* PH02-DEC-009: empty, fail-closed */
    CHECK(bbf_pkg_trust_add(pm, "test-k", "0000000000000000000000000000000000000000000000000000000000000000", "data", &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_pkg_trust_add(pm, "release-k", "0000000000000000000000000000000000000000000000000000000000000000", "native", &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_pkg_trust_count(pm) == 0);
    {   /* even a store that somehow contains a fixture key refuses it in production */
        pkg_trust t;
        const char *sig = "{\"alg\":\"ed25519\",\"key_id\":\"test-x\",\"sig\":\"00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\"}";
        memset(&t, 0, sizeof t);
        bbf_strlcpy(t.keys[0].id, "test-x", sizeof t.keys[0].id);
        bbf_strlcpy(t.keys[0].pub, "0000000000000000000000000000000000000000000000000000000000000000", sizeof t.keys[0].pub);
        t.keys[0].allow = PKG_ALLOW_DATA; t.keys[0].test = 1; t.nkeys = 1;
        CHECK(pkg_trust_verify(&t, PKG_DOMAIN_MANIFEST, "x", 1, sig, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_UNTRUSTED);
        bbf_strlcpy(t.keys[0].id, "rel-x", sizeof t.keys[0].id);    /* non-"test-" name but flagged as fixture */
        CHECK(pkg_trust_verify(&t, PKG_DOMAIN_MANIFEST, "x", 1, "{\"alg\":\"ed25519\",\"key_id\":\"rel-x\",\"sig\":\"00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\"}", PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_UNTRUSTED);
    }
    {   /* every signed operation fails closed with an empty trust store */
        char d[700];
        CHECK(bbf_pkg_install(pm, "a.b", "*", NULL, &e) == BBF_E_STATE);
        snprintf(d, sizeof d, "%s/imp", root);
        bbf_mkdirs(d);
        { char f[800]; snprintf(f, sizeof f, "%s/manifest.json", d); bbf_write_file_atomic(f, "{}", 2); snprintf(f, sizeof f, "%s/manifest.json.sig", d); bbf_write_file_atomic(f, "{}", 2); }
        CHECK(bbf_pkg_import(pm, d, "a.b", "1.0.0", NULL, &e) != BBF_OK);
        CHECK(bbf_pkg_catalog_load_cached(pm, &e) == BBF_E_NOT_FOUND);
    }
    {   /* list reports the production trust mode for SET-05 / diagnostics */
        char *j = bbf_pkg_list_json(pm, &e);
        CHECK(j && strstr(j, "\"trust_mode\":\"production\"") && strstr(j, "\"trusted_keys\":0"));
        bbf_free(j);
    }
    CHECK(strstr(bbf_pkg_recovery_report(pm), "TEST TRUST") == NULL);
    bbf_pkg_close(pm);
    bbf_rmtree(root);
    /* N-12: the production library knows only the contract capabilities; the test module's vocabulary is test-only */
    CHECK(pkg_cap_min_size("echo@1") == 0 && pkg_cap_min_size("bb.test.work@1") == 0);
    CHECK(pkg_cap_min_size("asr@1") == 8u + 4u * (uint32_t)sizeof(void (*)(void)) && pkg_cap_approved_count() == 6);   /* 1.6.0 candidate: five + director_view@1 */
    {   /* N-13: the diagnosis is available in production and read-only */
        char *d = bbf_pkg__diagnose_json(pk, NULL, &e);
        CHECK(d && strstr(d, "\"classification\""));
        bbf_free(d);
    }
    return CHECK_DONE("test_pkg_production");
}
