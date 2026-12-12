/* Blueberry setup — one verifier for setup-installed and in-app-updated versions (PH09-REL-I02, QA blocker B1).
 * Owner: PH09 release engineering.
 *
 * PH09-REL-I01 re-verified a version only against <prefix>/manifests/<v>.json, which only setup writes. A version the
 * in-app update manager (bbf_update) staged carries its verified, signed manifest INSIDE versions/<v>/
 * (update-manifest.json + update-manifest.json.sig) and has no setup record, so "status" reported it unverified and
 * "recover" treated a valid, confirmed in-app update as damaged and rolled it back. Both installers now go through
 * st_version_verify, which recognises each origin's metadata and applies the same integrity rule: every inventory file
 * present with its size and SHA-256, no other file except the origin's own metadata, no link or reparse point.
 *
 * Authenticity is not re-decided here: setup carries no trust store (production roots are empty, PH02-DEC-009); the
 * update manager verified the signature against its trust store before staging and re-verifies it on every use
 * (recover_last_known_good). Setup checks that the signature document is present and well formed, and that the signed
 * manifest names this version and platform, so a version is never classified damaged merely because its metadata came
 * from bbf_update, and a version with missing or malformed metadata is never called intact. */
#include "setup.h"
#if defined(__GNUC__) && !defined(__clang__)
/* diagnostic texts (why/detail buffers) are deliberately bounded: a truncated message is acceptable, an overflow is
 * impossible (snprintf). GCC's constant-propagated -Wformat-truncation estimates are not defects here. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif
#include "bbf_json.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>

#define UPD_MANIFEST "update-manifest.json"
#define UPD_SIG "update-manifest.json.sig"
#define MAX_SIG_BYTES (64u * 1024u)

static void pj(char *out, size_t cap, const char *a, const char *b) { if (bbf_path_join(out, cap, a, b) != BBF_OK) out[0] = 0; }

static int hex128(const char *s) {
    size_t i;
    if (!s || strlen(s) != 128) return 0;
    for (i = 0; i < 128; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}
static int envelope_ok(const bj_val *e) {
    const char *alg = bj_str(bj_get(e, "alg")), *kid = bj_str(bj_get(e, "key_id")), *sig = bj_str(bj_get(e, "sig"));
    return bj_is(e, BJ_OBJ) && alg && !strcmp(alg, "ed25519") && kid && kid[0] && hex128(sig);
}
/* the signature document bbf_update persisted: one envelope or a list of envelopes (pkg_trust_verify3 forms) */
static int sig_document_ok(const char *d, size_t n, char *why, size_t cap) {
    bj_doc *doc;
    const bj_val *r, *x;
    int ok = 0, count = 0;
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (n == 0 || n > MAX_SIG_BYTES || memchr(d, 0, n)) { bbf_strlcpy(why, "signature document empty, too large or binary", cap); return 0; }
    doc = bj_parse(d, n, 8, &e);
    if (!doc) { bbf_strlcpy(why, "signature document is not strict JSON", cap); return 0; }
    r = bj_root(doc);
    if (bj_is(r, BJ_OBJ)) ok = envelope_ok(r);
    else if (bj_is(r, BJ_ARR)) {
        ok = 1;
        for (x = r->child; x; x = x->next) { count++; if (!envelope_ok(x)) ok = 0; }
        if (!count) ok = 0;
    }
    bj_free(doc);
    if (!ok) bbf_strlcpy(why, "malformed signature envelope", cap);
    return ok;
}

int st_version_verify(const char *prefix, const char *ver, st_vinfo *vi) {
    char rec[ST_PATH], mdir[ST_PATH], vers[ST_PATH], vd[ST_PATH], um[ST_PATH], us[ST_PATH], f[128];
    st_manifest m;
    bbf_error e;
    char *d = NULL, *sd = NULL;
    size_t n = 0, sn = 0;
    int rc;
    memset(vi, 0, sizeof *vi);
    memset(&e, 0, sizeof e);
    pj(mdir, sizeof mdir, prefix, "manifests");
    snprintf(f, sizeof f, "%s.json", ver);
    pj(rec, sizeof rec, mdir, f);
    pj(vers, sizeof vers, prefix, "versions");
    pj(vd, sizeof vd, vers, ver);
    pj(um, sizeof um, vd, UPD_MANIFEST);
    pj(us, sizeof us, vd, UPD_SIG);
    if (!rec[0] || !vd[0] || !um[0] || !us[0]) { vi->state = ST_V_DAMAGED; bbf_strlcpy(vi->why, "path too long", sizeof vi->why); return vi->state; }
    if (!bbf_version_package_valid(ver)) { vi->state = ST_V_DAMAGED; bbf_strlcpy(vi->why, "not a version directory", sizeof vi->why); return vi->state; }

    /* R5: when the directory carries the in-app updater's metadata, that metadata decides first. A setup record of the
     * same version can be stale (setup interrupted after recording, then an in-app update of that version); it never
     * makes a verified in-app installation "damaged". */
    if (bbf_exists(um) || bbf_exists(us)) {
        /* origin update: the manifest bbf_update verified (signature, then inventory) before staging */
        static const char *const extra[] = { UPD_MANIFEST, UPD_SIG, NULL };
        int urc = BBF_E_VERIFY;
        char uwhy[320] = "";
        if (bbf_path_is_link(um) == 1 || bbf_path_is_link(us) == 1) bbf_strlcpy(uwhy, "update metadata is a link", sizeof uwhy);
        else if (bbf_read_file(um, &d, &n) != BBF_OK) bbf_strlcpy(uwhy, "update manifest missing or unreadable", sizeof uwhy);
        else if (bbf_read_file(us, &sd, &sn) != BBF_OK) bbf_strlcpy(uwhy, "update signature document missing", sizeof uwhy);
        else if (!sig_document_ok(sd, sn, uwhy, sizeof uwhy)) {}
        else if (st_manifest_parse(d, n, &m, &e) != BBF_OK) snprintf(uwhy, sizeof uwhy, "update manifest malformed: %s", e.message);
        else {
            bbf_strlcpy(vi->channel, m.channel, sizeof vi->channel);
            bbf_strlcpy(vi->trust, m.trust, sizeof vi->trust);
            vi->lock_aware = m.lock_aware;
            if (!bbf_version_identical(m.version, ver)) urc = bbf_err(&e, BBF_E_VERIFY, "setup", "update manifest names %s", m.version);
            else if (strcmp(m.platform, bbf_platform_tag())) urc = bbf_err(&e, BBF_E_VERIFY, "setup", "update manifest is for %s", m.platform);
            else urc = st_verify_tree_ex(vd, &m, extra, &e);
            if (urc != BBF_OK) bbf_strlcpy(uwhy, e.message, sizeof uwhy);
            st_manifest_free(&m);
        }
        bbf_free(d); bbf_free(sd); d = sd = NULL;
        bbf_strlcpy(vi->origin, "update", sizeof vi->origin);
        if (urc == BBF_OK) { vi->state = ST_V_INTACT; vi->stale_record = bbf_exists(rec); return vi->state; }
        if (!bbf_exists(rec)) { vi->state = ST_V_DAMAGED; bbf_strlcpy(vi->why, uwhy, sizeof vi->why); return vi->state; }
        /* invalid in-app metadata next to a setup record: the record's exact inventory refuses those files, so the
         * directory is damaged either way */
        snprintf(vi->why, sizeof vi->why, "in-app metadata invalid (%s)", uwhy);
        vi->state = ST_V_DAMAGED;
        return vi->state;
    }
    if (bbf_exists(rec)) {
        /* origin setup: the exact bundle manifest bytes setup verified; the directory holds exactly its inventory */
        bbf_strlcpy(vi->origin, "setup", sizeof vi->origin);
        if (st_manifest_load(rec, &m, &e) != BBF_OK) { vi->state = ST_V_DAMAGED; snprintf(vi->why, sizeof vi->why, "setup record unreadable: %s", e.message); return vi->state; }
        bbf_strlcpy(vi->channel, m.channel, sizeof vi->channel);
        bbf_strlcpy(vi->trust, m.trust, sizeof vi->trust);
        vi->lock_aware = m.lock_aware;
        if (!bbf_version_identical(m.version, ver)) rc = bbf_err(&e, BBF_E_VERIFY, "setup", "setup record names %s", m.version);
        else rc = st_verify_tree(vd, &m, &e);
        st_manifest_free(&m);
        if (rc != BBF_OK) { vi->state = ST_V_DAMAGED; bbf_strlcpy(vi->why, e.message, sizeof vi->why); return vi->state; }
        vi->state = ST_V_INTACT;
        return vi->state;
    }
    bbf_strlcpy(vi->origin, "unknown", sizeof vi->origin);
    vi->state = bbf_exists(vd) ? ST_V_NOMETA : ST_V_DAMAGED;
    bbf_strlcpy(vi->why, bbf_exists(vd) ? "no verification metadata (neither a setup record nor an update manifest)" : "version directory missing", sizeof vi->why);
    return vi->state;
}
