/* Trust store and signature policy. Owner: D-PACKAGES.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c bbf_pkg_trust_add/allow_has/verify_sig @ e078bf7
 * (key id + public key + allowed classes, {"key_id","alg","sig"} envelope). Phase 02 changes (F-04):
 *   - production roots are compiled in and EMPTY (PH02-DEC-009) -> every signature check fails closed;
 *   - bbf_pkg_trust_add refuses runtime trust-root insertion in production builds (BBF_E_FORBIDDEN);
 *   - fixture keys exist only in the BBF_PKG_TEST_TRUST library linked by tests/packages, must be named "test-*",
 *     and a "test-*" key is refused by the production verifier even if it were ever inserted;
 *   - PR #9's development "dev-trust.json beside the exe" loading is removed (it allowed runtime root insertion);
 *   - domain separation per document type, validity windows (rotation), revocation list (only accumulates),
 *     multiple signatures per document so a rotation can overlap old and new keys.
 * No custom cryptography: Ed25519 verification is A's bbf_ed25519_verify (Monocypher 4.0.2). */
#include "pkg_internal.h"
#include <string.h>

/* PRODUCTION TRUST ROOTS — intentionally empty until the owner decides the signing authority (PH02-DEC-009).
 * Adding a root is a reviewed source change with key custody evidence; never a runtime operation. */
static const pkg_key k_production_roots[1] = { { "", "", 0, 0, 0, 0, 0 } };
static const int k_production_root_count = 0;

int pkg_trust_is_test_build(void) {
#ifdef BBF_PKG_TEST_TRUST
    return 1;
#else
    return 0;
#endif
}

void pkg_trust_init_production(pkg_trust *t) {
    int i;
    memset(t, 0, sizeof *t);
    for (i = 0; i < k_production_root_count && i < PKG_MAX_KEYS; i++) {
        const char *id = k_production_roots[i].id;
        if ((id[0] == 't' && id[1] == 'e' && id[2] == 's' && id[3] == 't' && id[4] == '-') || k_production_roots[i].test) continue;  /* never a fixture key */
        t->keys[t->nkeys++] = k_production_roots[i];
    }
}

unsigned pkg_allow_bit_for_class(int cls) {
    switch (cls) {
    case BBF_PKG_DATA: return PKG_ALLOW_DATA;
    case BBF_PKG_MODEL: return PKG_ALLOW_MODEL;
    case BBF_PKG_ASSET: return PKG_ALLOW_ASSET;
    case BBF_PKG_NATIVE: return PKG_ALLOW_NATIVE;
    case BBF_PKG_PLACEHOLDER: return PKG_ALLOW_PLACEHOLDER;
    default: return 0;
    }
}

int pkg_allow_parse(const char *allow, unsigned *bits) {
    static const struct { const char *n; unsigned b; } names[] = {
        { "data", PKG_ALLOW_DATA }, { "model", PKG_ALLOW_MODEL }, { "asset", PKG_ALLOW_ASSET },
        { "native", PKG_ALLOW_NATIVE }, { "placeholder", PKG_ALLOW_PLACEHOLDER }, { "catalog", PKG_ALLOW_CATALOG },
        { "update", PKG_ALLOW_UPDATE } };
    const char *p = allow;
    *bits = 0;
    if (!allow || !*allow) return BBF_E_ARG;
    while (*p) {
        size_t n = strcspn(p, ","), i;
        int ok = 0;
        for (i = 0; i < sizeof names / sizeof names[0]; i++)
            if (strlen(names[i].n) == n && !strncmp(p, names[i].n, n)) { *bits |= names[i].b; ok = 1; }
        if (!ok) return BBF_E_ARG;
        p += n;
        if (*p == ',') { p++; if (!*p) return BBF_E_ARG; }
    }
    return BBF_OK;
}

int pkg_trust_revoke(pkg_trust *t, const char *key_id) {
    int i;
    if (!key_id || !*key_id || strlen(key_id) >= 64) return BBF_E_ARG;
    for (i = 0; i < t->nrevoked; i++) if (!strcmp(t->revoked[i], key_id)) return BBF_OK;
    if (t->nrevoked >= PKG_MAX_KEYS) return BBF_E_BUSY;
    bbf_strlcpy(t->revoked[t->nrevoked++], key_id, 64);
    for (i = 0; i < t->nkeys; i++) if (!strcmp(t->keys[i].id, key_id)) t->keys[i].revoked = 1;
    return BBF_OK;
}

static int is_revoked(const pkg_trust *t, const pkg_key *k) {
    int i;
    if (k->revoked) return 1;
    for (i = 0; i < t->nrevoked; i++) if (!strcmp(t->revoked[i], k->id)) return 1;
    return 0;
}

static int hexlen_ok(const char *s, size_t n) {
    size_t i;
    if (!s || strlen(s) != n) return 0;
    for (i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

/* one envelope: {"alg":"ed25519","key_id":"...","sig":"<128 hex>"} */
static int verify_one(const pkg_trust *t, const cJSON *env, const uint8_t *msg, size_t mn, unsigned need,
                      char *signer, size_t scap, int *saw_trusted, int *cls, bbf_error *err) {
    const cJSON *alg = cJSON_GetObjectItemCaseSensitive(env, "alg"), *kid = cJSON_GetObjectItemCaseSensitive(env, "key_id"),
                *sig = cJSON_GetObjectItemCaseSensitive(env, "sig");
    int i, rc;
    int64_t now = bbf_unix_ms();
    *cls = PKG_V_INVALID;
    if (!cJSON_IsObject(env) || !cJSON_IsString(alg) || strcmp(alg->valuestring, "ed25519") || !cJSON_IsString(kid) ||
        !cJSON_IsString(sig) || !hexlen_ok(sig->valuestring, 128))
        return bbf_err(err, BBF_E_FORMAT, "trust", "malformed signature envelope (need alg=ed25519, key_id, 128-hex sig)");
    if (!pkg_trust_is_test_build() && !strncmp(kid->valuestring, "test-", 5))
        return bbf_err(err, BBF_E_UNTRUSTED, "trust", "signed by fixture key \"%s\": test keys are never trusted by production (F-04)", kid->valuestring);
    for (i = 0; i < t->nkeys; i++) {
        const pkg_key *k = &t->keys[i];
        if (strcmp(k->id, kid->valuestring)) continue;
        if (k->test && !pkg_trust_is_test_build())
            return bbf_err(err, BBF_E_UNTRUSTED, "trust", "fixture key in a production build (F-04)");
        if (is_revoked(t, k)) return bbf_err(err, BBF_E_UNTRUSTED, "trust", "key \"%s\" is revoked", k->id);
        if ((k->not_before_ms && now < k->not_before_ms) || (k->not_after_ms && now > k->not_after_ms))
            { *cls = PKG_V_INDETERMINATE; return bbf_err(err, BBF_E_UNTRUSTED, "trust", "key \"%s\" is outside its validity window (rotation)", k->id); }
        if (!(k->allow & need))
            return bbf_err(err, BBF_E_UNTRUSTED, "trust", "key \"%s\" is not allowed to sign this class (separate native/data trust)", k->id);
        *saw_trusted = 1;
        rc = bbf_ed25519_verify(k->pub, msg, mn, sig->valuestring);
        if (rc == BBF_OK) { *cls = PKG_V_VERIFIED; if (signer) bbf_strlcpy(signer, k->id, scap); return BBF_OK; }
        if (rc == BBF_E_NOT_IMPLEMENTED) *cls = PKG_V_INDETERMINATE;
        if (rc == BBF_E_NOT_IMPLEMENTED) return bbf_err(err, rc, "trust", "Ed25519 not available in this build: nothing can be trusted");
        return bbf_err(err, BBF_E_VERIFY, "trust", "signature by \"%s\" does not verify (tampered or wrong document type)", k->id);
    }
    *cls = PKG_V_INDETERMINATE;   /* no key for this signer (or an empty / not yet initialised trust store) */
    return bbf_err(err, BBF_E_UNTRUSTED, "trust", "signer \"%s\" is not in the trust store%s", kid->valuestring,
                   t->nkeys == 0 ? " (production trust store is empty: fail-closed, PH02-DEC-009)" : "");
}

int pkg_trust_verify(const pkg_trust *t, const char *domain, const void *data, size_t n, const char *sig_json,
                     unsigned need, char *signer, size_t scap, bbf_error *err) {
    int o;
    return pkg_trust_verify3(t, domain, data, n, sig_json, need, signer, scap, &o, err);
}

/* CR3-02: VERIFIED if any envelope verifies; else INVALID if any envelope is proven bad by signature or format (a
 * trusted-but-invalid signature is tampering); else INDETERMINATE if any envelope could not be decided (missing key,
 * validity window, no crypto); else INVALID (every signer revoked / not permitted for the class). */
int pkg_trust_verify3(const pkg_trust *t, const char *domain, const void *data, size_t n, const char *sig_json,
                      unsigned need, char *signer, size_t scap, int *outcome, bbf_error *err) {
    int hard = 0, indet = 0, cls = PKG_V_INVALID;
    cJSON *s;
    const cJSON *list, *e;
    uint8_t *msg;
    size_t dn, mn;
    int rc = BBF_E_UNTRUSTED, saw = 0, count = 0;
    bbf_error last;
    if (signer && scap) signer[0] = 0;
    *outcome = PKG_V_INVALID;
    if (!t || !domain || !data || !sig_json || !need) return bbf_err(err, BBF_E_ARG, "trust", "bad arguments");
    if (strlen(sig_json) > PKG_MAX_SIG_BYTES) return bbf_err(err, BBF_E_FORMAT, "trust", "signature file too large");
    s = cJSON_Parse(sig_json);
    if (!cJSON_IsObject(s)) { cJSON_Delete(s); return bbf_err(err, BBF_E_FORMAT, "trust", "signature is not a JSON object"); }
    dn = strlen(domain);
    mn = dn + 1 + n;
    msg = (uint8_t *)bbf_alloc(mn);
    if (!msg) { cJSON_Delete(s); return bbf_err(err, BBF_E_INTERNAL, "trust", "out of memory"); }
    memcpy(msg, domain, dn);
    msg[dn] = '\n';
    memcpy(msg + dn + 1, data, n);
    bbf_err_clear(&last);
    last.code = BBF_E_UNTRUSTED;
    list = cJSON_GetObjectItemCaseSensitive(s, "signatures");
    if (list) {
        if (!cJSON_IsArray(list) || cJSON_GetArraySize(list) < 1 || cJSON_GetArraySize(list) > 4) {
            rc = bbf_err(err, BBF_E_FORMAT, "trust", "\"signatures\" must be an array of 1..4 envelopes");
            goto out;
        }
        cJSON_ArrayForEach(e, list) {
            count++;
            rc = verify_one(t, e, msg, mn, need, signer, scap, &saw, &cls, &last);
            if (rc == BBF_OK) { *outcome = PKG_V_VERIFIED; goto out; }
            if (cls == PKG_V_INDETERMINATE) indet = 1;
            else if (rc == BBF_E_VERIFY || rc == BBF_E_FORMAT) hard = 1;
            if (rc == BBF_E_FORMAT || rc == BBF_E_NOT_IMPLEMENTED) break;
        }
        /* a document with a trusted-but-invalid signature is tampered: report VERIFY over UNTRUSTED */
        if (err) *err = last;
        rc = last.code;
        (void)count;
        *outcome = hard ? PKG_V_INVALID : indet ? PKG_V_INDETERMINATE : PKG_V_INVALID;
    } else {
        rc = verify_one(t, s, msg, mn, need, signer, scap, &saw, &cls, err);
        *outcome = cls;
    }
out:
    bbf_free(msg);
    cJSON_Delete(s);
    return rc;
}

/* ------------------------------------------------------------------ public trust API */
int bbf_pkg_trust_add(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow, bbf_error *err) {
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
#ifdef BBF_PKG_TEST_TRUST
    return bbf_pkg__test_trust_add_ex(pm, key_id, pub_hex, allow, 0, 0, err);   /* retries INDETERMINATE versions */
#else
    (void)key_id; (void)pub_hex; (void)allow;
    return bbf_err(err, BBF_E_FORBIDDEN, "pkg", "runtime trust-root insertion is disabled in production builds (F-04); "
                   "roots are compiled in and empty until the signing authority is decided (PH02-DEC-009)");
#endif
}

int bbf_pkg_trust_count(bbf_pkgmgr *pm) {
    if (!pkg_handle_live(pm)) return BBF_E_ARG;
    return pm->trust.nkeys;
}

#ifdef BBF_PKG_TEST_TRUST
int bbf_pkg__test_trust_add_ex(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow,
                               int64_t not_before_ms, int64_t not_after_ms, bbf_error *err) {
    pkg_key *k;
    unsigned bits;
    int i;
    if (!pkg_handle_live(pm) || !key_id || !pub_hex) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if (strncmp(key_id, "test-", 5) || strlen(key_id) >= 64) return bbf_err(err, BBF_E_ARG, "pkg", "fixture key ids must start with \"test-\"");
    if (!hexlen_ok(pub_hex, 64)) return bbf_err(err, BBF_E_ARG, "pkg", "public key must be 64 lowercase hex");
    if (pkg_allow_parse(allow, &bits) != BBF_OK) return bbf_err(err, BBF_E_ARG, "pkg", "bad allow list \"%s\"", allow ? allow : "");
    for (i = 0; i < pm->trust.nkeys; i++) if (!strcmp(pm->trust.keys[i].id, key_id)) return bbf_err(err, BBF_E_CONFLICT, "pkg", "key id exists");
    if (pm->trust.nkeys >= PKG_MAX_KEYS) return bbf_err(err, BBF_E_BUSY, "pkg", "trust store full");
    k = &pm->trust.keys[pm->trust.nkeys++];
    memset(k, 0, sizeof *k);
    bbf_strlcpy(k->id, key_id, sizeof k->id);
    bbf_strlcpy(k->pub, pub_hex, sizeof k->pub);
    k->allow = bits;
    k->test = 1;
    k->not_before_ms = not_before_ms;
    k->not_after_ms = not_after_ms;
    for (i = 0; i < pm->trust.nrevoked; i++) if (!strcmp(pm->trust.revoked[i], key_id)) k->revoked = 1;
    pkg_trust_changed(pm);   /* CR3-02: a successful trust insertion retries every INDETERMINATE version */
    return BBF_OK;
}
int bbf_pkg__test_revoke(bbf_pkgmgr *pm, const char *key_id) { return pm ? pkg_trust_revoke(&pm->trust, key_id) : BBF_E_ARG; }
void bbf_pkg__test_set_free_bytes(bbf_pkgmgr *pm, int64_t free_bytes) { if (pm) pm->test_free_bytes = free_bytes; }
const pkg_trust *bbf_pkg__trust(bbf_pkgmgr *pm) { return pm ? &pm->trust : NULL; }
#endif
