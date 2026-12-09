/* E-QA signing and package-building helpers for PKG-10/PKG-11 (test-side only; Monocypher + miniz).
 * Owner: E-QA. Keys come from fixed seeds generated at test time; no key material is stored in Git. */
#ifndef QA_PKG_SIGN_H
#define QA_PKG_SIGN_H
#include "qa.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_crypto.h"
#include "miniz.h"
#include "monocypher-ed25519.h"
/* Checked, bounded formatting for fixture paths and documents (QA fix 2026-12-08, run 48080094566 release:
 * -Werror=format-truncation at :48 and :73). Returns 1 only when the whole string fits; on truncation or an encoding
 * error the buffer is emptied and 0 is returned. Never silently truncates. */
static QA_UNUSED QA_FMT(3, 4) int qa_fmt_checked(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    int r;
    if (!out || !cap) return 0;
    va_start(ap, fmt);
    r = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    if (r < 0 || (size_t)r >= cap) { out[0] = 0; return 0; }
    return 1;
}
typedef struct qk { char id[64]; char pub[65]; uint8_t sk[64]; } qk;
static QA_UNUSED void key_make(qk *k, const char *id, uint8_t seed_byte) {
    uint8_t seed[32], pub[32];
    memset(seed, seed_byte, sizeof seed);
    crypto_ed25519_key_pair(k->sk, pub, seed);
    bbf_hex_encode(pub, 32, k->pub);
    k->pub[64] = 0;
    snprintf(k->id, sizeof k->id, "%s", id);
}
static QA_UNUSED void sign_env(const qk *k, const char *domain, const char *data, size_t n, char *out, size_t cap) {
    size_t dn = strlen(domain);
    uint8_t *m = (uint8_t *)malloc(dn + 1 + n), sig[64];
    char h[129];
    if (cap) out[0] = 0;
    if (!m) return;
    memcpy(m, domain, dn); m[dn] = '\n'; memcpy(m + dn + 1, data, n);
    crypto_ed25519_sign(sig, k->sk, m, dn + 1 + n);
    free(m);
    bbf_hex_encode(sig, 64, h); h[128] = 0;
    if (!qa_fmt_checked(out, cap, "{\"alg\":\"ed25519\",\"key_id\":\"%s\",\"sig\":\"%s\"}", k->id, h) && cap) out[0] = 0;
}
static QA_UNUSED int wbytes(const char *p, const void *d, size_t n) {
    FILE *f = qa_fopen(p, "wb");
    if (!f) return 0;
    if (n && fwrite(d, 1, n, f) != n) { fclose(f); return 0; }
    return fclose(f) == 0;
}

typedef struct qfile { const char *name; const char *data; } qfile;
/* A fixture that cannot be built is a FAIL of the suite, never a silent skip: a negative case (tamper, unknown
 * signer, ...) must not pass merely because the package files were never written. */
static QA_UNUSED int pkg_fixture_fail(const char *id, const char *ver, const char *what) {
    qa_fail("QA-FIXTURE", "build_pkg %s-%s: %s", id ? id : "?", ver ? ver : "?", what);
    return 0;
}
/* writes <dir>/<id>-<ver>.zip, .manifest.json, .manifest.json.sig. mutate: 0 none, 1 flip a manifest byte after
 * signing, 2 flip an archive byte after hashing, 3 sign with the catalogue domain (cross-document replay), 4 no .sig.
 * Returns 1 on success; on any failure records QA-FIXTURE FAIL and returns 0. */
static QA_UNUSED int build_pkg(const char *dir, const qk *k, const char *id, const char *ver, const char *kind,
                     const qfile *files, int nfiles, int mutate) {
    char zp[1100], mp[1100], sp[1120], zsha[65], fl[4096] = "", man[8192], sig[512];
    mz_zip_archive z;
    void *buf = NULL;
    size_t zl = 0, ml;
    uint64_t total = 0;
    int i, cls = bbf_pkg_class_of(kind);
    qa_mkdir(dir);
    if (!qa_fmt_checked(zp, sizeof zp, "%s/%s-%s.zip", dir, id, ver)) return pkg_fixture_fail(id, ver, "archive path too long");
    if (!qa_fmt_checked(mp, sizeof mp, "%s/%s-%s.manifest.json", dir, id, ver)) return pkg_fixture_fail(id, ver, "manifest path too long");
    if (!qa_fmt_checked(sp, sizeof sp, "%s.sig", mp)) return pkg_fixture_fail(id, ver, "signature path too long");
    memset(&z, 0, sizeof z);
    if (!mz_zip_writer_init_heap(&z, 0, 4096)) return pkg_fixture_fail(id, ver, "zip init");
    for (i = 0; i < nfiles; i++)
        if (!mz_zip_writer_add_mem(&z, files[i].name, files[i].data, strlen(files[i].data), MZ_BEST_COMPRESSION)) {
            mz_zip_writer_end(&z);
            return pkg_fixture_fail(id, ver, "zip add");
        }
    if (!mz_zip_writer_finalize_heap_archive(&z, &buf, &zl)) { mz_zip_writer_end(&z); return pkg_fixture_fail(id, ver, "zip finalize"); }
    bbf_sha256_hex(buf, zl, zsha);
    if (mutate == 2) ((unsigned char *)buf)[zl / 2] ^= 0x01;    /* archive no longer matches the signed hash */
    if (!wbytes(zp, buf, zl)) { mz_free(buf); mz_zip_writer_end(&z); return pkg_fixture_fail(id, ver, "archive write"); }
    mz_free(buf);
    mz_zip_writer_end(&z);
    if (mutate == 2) { /* keep the honest size in the manifest; only the bytes differ */ }
    for (i = 0; i < nfiles; i++) {
        char h[65]; size_t l = strlen(fl), n = strlen(files[i].data);
        bbf_sha256_hex(files[i].data, n, h);
        if (!qa_fmt_checked(fl + l, sizeof fl - l, "%s{\"path\":\"%s\",\"sha256\":\"%s\",\"bytes\":%u}", i ? "," : "", files[i].name, h, (unsigned)n))
            return pkg_fixture_fail(id, ver, "file list too long");
        total += n;
    }
    if (!qa_fmt_checked(man, sizeof man,
             "{\"schema\":1,\"id\":\"%s\",\"version\":\"%s\",\"kind\":\"%s\",\"license\":\"CC0-1.0\",\"signing_class\":\"%s\","
             "\"platforms\":[\"any\"],\"core_api\":{\"min\":1,\"max\":1},\"archive\":{\"url\":\"%s-%s.zip\",\"sha256\":\"%s\",\"bytes\":%u,"
             "\"unpacked_bytes\":%llu},\"files\":[%s],\"source\":\"e-qa\",\"provenance\":{\"builder\":\"tests/acceptance\"}}",
             id, ver, kind, bbf_pkg_class_name(cls), id, ver, zsha, (unsigned)zl, (unsigned long long)total, fl))
        return pkg_fixture_fail(id, ver, "manifest too long");
    ml = strlen(man);
    sign_env(k, mutate == 3 ? "blueberry.package-catalog.v1" : "blueberry.package-manifest.v1", man, ml, sig, sizeof sig);
    if (!sig[0]) return pkg_fixture_fail(id, ver, "signature envelope");
    if (mutate == 1) { char *p = strstr(man, "CC0-1.0"); if (p) p[0] = 'D'; }   /* licence text altered after signing */
    if (!wbytes(mp, man, ml)) return pkg_fixture_fail(id, ver, "manifest write");
    if (mutate != 4 && !wbytes(sp, sig, strlen(sig))) return pkg_fixture_fail(id, ver, "signature write");
    return 1;
}

#endif
