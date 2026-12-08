/* Deterministic mutation fuzzing (fixed seed, bounded iterations) of the manifest parser, signature envelope parser
 * and safe extractor: no crash/UB (run under ASan/UBSan locally), mutated signed documents never verify, mutated
 * archives either fail or extract strictly inside the destination. Owner: D-PACKAGES. */
#include "pkg_fixture.h"
#include "bbf_check.h"
#include <stdlib.h>
#include <string.h>

static uint32_t g_seed = 0x6b6c7565u;
static uint32_t rnd(void) { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5; return g_seed; }

static void mutate(uint8_t *d, size_t n) {
    int k, edits = 1 + (int)(rnd() % 4);
    for (k = 0; k < edits; k++) {
        size_t i = rnd() % n;
        switch (rnd() % 4) {
        case 0: d[i] ^= (uint8_t)(1u << (rnd() % 8)); break;
        case 1: d[i] = (uint8_t)rnd(); break;
        case 2: d[i] = (uint8_t)"{}[]\",:0\\/."[rnd() % 11]; break;
        default: d[i] = 0xff; break;
        }
    }
}

int main(void) {
    bbf_error e;
    char root[600], repo[700], mp[900], zp[900], sha[65];
    char *man, *sig;
    size_t mn, zn;
    uint8_t *zip;
    fx_key k;
    pkg_trust t;
    int i, verified = 0, parsed_ok = 0, extracted = 0, crashed_escape = 0;
    fx_entry f[] = { { "data/a.txt", "alpha alpha alpha\n", 18 }, { "data/sub/b.txt", "beta\n", 5 }, { "c.bin", "\x01\x02\x03", 3 } };
    bbf_platform_init(&e);
    fx_root(root, sizeof root, "fuzz");
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_mkdirs(repo);
    fx_key_make(&k, "test-fuzz", 41);
    CHECK(fx_package(repo, &k, "bb.fz", "1.0.0", "font", "\"dependencies\":[{\"id\":\"bb.x\",\"version\":\"^1.0.0\"}],", f, 3, sha) == BBF_OK);
    snprintf(mp, sizeof mp, "%s/bb.fz-1.0.0.manifest.json", repo);
    snprintf(zp, sizeof zp, "%s/bb.fz-1.0.0.zip", repo);
    man = fx_read(mp, &mn);
    zip = (uint8_t *)fx_read(zp, &zn);
    sig = fx_sign(&k, PKG_DOMAIN_MANIFEST, man, mn);
    memset(&t, 0, sizeof t);
    bbf_strlcpy(t.keys[0].id, k.id, sizeof t.keys[0].id);
    bbf_strlcpy(t.keys[0].pub, k.pub, sizeof t.keys[0].pub);
    t.keys[0].allow = PKG_ALLOW_DATA; t.keys[0].test = 1; t.nkeys = 1;
    CHECK(pkg_trust_verify(&t, PKG_DOMAIN_MANIFEST, man, mn, sig, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_OK);   /* control */
    for (i = 0; i < 3000; i++) {
        char *m2 = (char *)malloc(mn + 1);
        pkg_manifest pm;
        memcpy(m2, man, mn);
        m2[mn] = 0;
        mutate((uint8_t *)m2, mn);
        if (memcmp(m2, man, mn) && pkg_trust_verify(&t, PKG_DOMAIN_MANIFEST, m2, mn, sig, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_OK) verified++;
        if (pkg_manifest_parse(m2, mn, &pm, &e) == BBF_OK) {
            parsed_ok++;
            /* anything that parses still satisfies the schema invariants */
            CHECK(pkg_id_valid(pm.id) && bbf_version_package_valid(pm.version) && pm.cls != BBF_PKG_UNKNOWN);
            pkg_manifest_free(&pm);
        }
        free(m2);
    }
    CHECK(verified == 0);
    for (i = 0; i < 3000; i++) {   /* mutated signature envelopes */
        size_t sn = strlen(sig);
        char *s2 = (char *)malloc(sn + 1);
        memcpy(s2, sig, sn + 1);
        mutate((uint8_t *)s2, sn);
        s2[sn] = 0;
        if (strcmp(s2, sig) && pkg_trust_verify(&t, PKG_DOMAIN_MANIFEST, man, mn, s2, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_OK) verified++;
        free(s2);
    }
    CHECK(verified == 0);
    for (i = 0; i < 400; i++) {   /* mutated archives */
        uint8_t *z2 = (uint8_t *)malloc(zn);
        char mz[900], dst[900], esc[900];
        bbf_extract_limits lim;
        int rc;
        memcpy(z2, zip, zn);
        mutate(z2, zn);
        snprintf(mz, sizeof mz, "%s/m.zip", root);
        snprintf(dst, sizeof dst, "%s/out%d", root, i);
        fx_write(mz, z2, zn);
        lim.max_total_bytes = 4096; lim.max_file_bytes = 1024; lim.max_files = 16; lim.max_ratio = 100;
        rc = bbf_extract_zip_safe(mz, dst, &lim, 0, &e);
        if (rc == BBF_OK) extracted++;
        else CHECK(!bbf_exists(dst));                           /* failure never leaves a partial tree */
        snprintf(esc, sizeof esc, "%s/data", root);
        if (bbf_exists(esc)) crashed_escape++;
        bbf_rmtree(dst);
        free(z2);
    }
    CHECK(crashed_escape == 0);
    printf("fuzz: manifests parsed-after-mutation=%d (all schema-valid), archives extracted-after-mutation=%d, forged verifications=%d\n",
           parsed_ok, extracted, verified);
    bbf_free(man);
    bbf_free(zip);
    bbf_free(sig);
    bbf_rmtree(root);
    return CHECK_DONE("test_pkg_fuzz");
}
