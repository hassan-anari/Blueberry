/* Signature policy: domain separation, tamper, untrusted signer, class separation (native vs data), revocation,
 * validity windows (rotation), multi-signature overlap, malformed envelopes. Test-trust library. Owner: D-PACKAGES. */
#include "pkg_fixture.h"
#include "bbf_check.h"
#include <string.h>

int main(void) {
    bbf_error e;
    char root[700];
    bbf_pkgmgr *pm;
    fx_key data_k, native_k, cat_k, old_k, rogue;
    const char *doc = "{\"hello\":\"world\"}";
    size_t n = strlen(doc);
    char *s;
    const pkg_trust *t;
    bbf_platform_init(&e);
    fx_root(root, sizeof root, "trust");
    pm = fx_open(root, &e);
    CHECK(pm != NULL);
    if (!pm) return CHECK_DONE("test_pkg_trust");
    CHECK(pkg_trust_is_test_build() == 1);
    CHECK(strstr(bbf_pkg_recovery_report(pm), "TEST TRUST") != NULL);
    CHECK(bbf_pkg_trust_count(pm) == 0);                      /* even the test library starts with no roots */
    fx_key_make(&data_k, "test-data", 1);
    fx_key_make(&native_k, "test-native", 2);
    fx_key_make(&cat_k, "test-catalog", 3);
    fx_key_make(&old_k, "test-old", 4);
    fx_key_make(&rogue, "test-rogue", 5);
    CHECK(bbf_pkg_trust_add(pm, "release-1", data_k.pub, "data", &e) == BBF_E_ARG);   /* fixture ids must be test-* */
    CHECK(bbf_pkg_trust_add(pm, data_k.id, "ZZ", "data", &e) == BBF_E_ARG);
    CHECK(bbf_pkg_trust_add(pm, data_k.id, data_k.pub, "everything", &e) == BBF_E_ARG);
    CHECK(bbf_pkg_trust_add(pm, data_k.id, data_k.pub, "data,model,asset", &e) == BBF_OK);
    CHECK(bbf_pkg_trust_add(pm, data_k.id, data_k.pub, "data", &e) == BBF_E_CONFLICT);
    CHECK(bbf_pkg_trust_add(pm, native_k.id, native_k.pub, "native", &e) == BBF_OK);
    CHECK(bbf_pkg_trust_add(pm, cat_k.id, cat_k.pub, "catalog", &e) == BBF_OK);
    CHECK(bbf_pkg__test_trust_add_ex(pm, old_k.id, old_k.pub, "data", 1, bbf_unix_ms() - 1000, &e) == BBF_OK);  /* expired */
    CHECK(bbf_pkg_trust_count(pm) == 4);
    t = bbf_pkg__trust(pm);

    s = fx_sign(&data_k, PKG_DOMAIN_MANIFEST, doc, n);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_OK);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_MODEL, NULL, 0, &e) == BBF_OK);
    /* separate trust classes: a data key can never authorise native code, the catalogue or an update */
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_NATIVE, NULL, 0, &e) == BBF_E_UNTRUSTED);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_CATALOG, NULL, 0, &e) == BBF_E_UNTRUSTED);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_UPDATE, NULL, 0, &e) == BBF_E_UNTRUSTED);
    /* domain separation: a manifest signature is not a catalogue signature */
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_CATALOG, doc, n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_VERIFY);
    /* tamper: one byte */
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, "{\"hello\":\"worle\"}", n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_VERIFY);
    bbf_free(s);
    {
        char sg[64];
        s = fx_sign(&native_k, PKG_DOMAIN_MANIFEST, doc, n);
        CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_NATIVE, sg, sizeof sg, &e) == BBF_OK && !strcmp(sg, "test-native"));
        CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_UNTRUSTED);   /* native key cannot sign data */
        bbf_free(s);
    }
    /* untrusted signer */
    s = fx_sign(&rogue, PKG_DOMAIN_MANIFEST, doc, n);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_UNTRUSTED);
    bbf_free(s);
    /* key id spoof: rogue signature under a trusted key id */
    {
        fx_key spoof = rogue;
        bbf_strlcpy(spoof.id, "test-data", sizeof spoof.id);
        s = fx_sign(&spoof, PKG_DOMAIN_MANIFEST, doc, n);
        CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_VERIFY);
        bbf_free(s);
    }
    /* rotation: expired key refused; overlap signature (old + new) accepted through the valid key */
    s = fx_sign(&old_k, PKG_DOMAIN_MANIFEST, doc, n);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_UNTRUSTED);
    bbf_free(s);
    s = fx_sign2(&old_k, &data_k, PKG_DOMAIN_MANIFEST, doc, n);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_OK);
    bbf_free(s);
    /* revocation is permanent */
    CHECK(bbf_pkg__test_revoke(pm, "test-data") == BBF_OK);
    s = fx_sign(&data_k, PKG_DOMAIN_MANIFEST, doc, n);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, s, PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_UNTRUSTED);
    bbf_free(s);
    /* malformed envelopes */
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, "not json", PKG_ALLOW_DATA, NULL, 0, &e) == BBF_E_FORMAT);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, "{\"alg\":\"rsa\",\"key_id\":\"test-native\",\"sig\":\"00\"}", PKG_ALLOW_NATIVE, NULL, 0, &e) == BBF_E_FORMAT);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, "{\"signatures\":[]}", PKG_ALLOW_NATIVE, NULL, 0, &e) == BBF_E_FORMAT);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, "{}", PKG_ALLOW_NATIVE, NULL, 0, &e) == BBF_E_FORMAT);
    CHECK(pkg_trust_verify(t, PKG_DOMAIN_MANIFEST, doc, n, NULL, PKG_ALLOW_NATIVE, NULL, 0, &e) == BBF_E_ARG);
    bbf_pkg_close(pm);
    bbf_rmtree(root);
    return CHECK_DONE("test_pkg_trust");
}
