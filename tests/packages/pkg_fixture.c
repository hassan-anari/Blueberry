/* D-PACKAGES test fixtures (see pkg_fixture.h). Signing uses Monocypher 4.0.2 crypto_ed25519_* (the same RFC 8032
 * variant A verifies with); signing exists only here, never in a production target. */
#include "pkg_fixture.h"
#include "miniz.h"
#include "monocypher-ed25519.h"
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <process.h>
#define fx_getpid _getpid
#else
#include <unistd.h>
#define fx_getpid getpid
#endif

void fx_key_make(fx_key *k, const char *id, uint8_t seed_byte) {
    uint8_t seed[32], pub[32];
    memset(seed, seed_byte, sizeof seed);
    crypto_ed25519_key_pair(k->secret, pub, seed);
    bbf_hex_encode(pub, 32, k->pub);
    k->pub[64] = 0;
    bbf_strlcpy(k->id, id, sizeof k->id);
}

static void sig_hex(const fx_key *k, const char *domain, const void *data, size_t n, char out[129]) {
    size_t dn = strlen(domain);
    uint8_t *m = (uint8_t *)malloc(dn + 1 + n), sig[64];
    memcpy(m, domain, dn);
    m[dn] = '\n';
    memcpy(m + dn + 1, data, n);
    crypto_ed25519_sign(sig, k->secret, m, dn + 1 + n);
    free(m);
    bbf_hex_encode(sig, 64, out);
    out[128] = 0;
}

char *fx_sign(const fx_key *k, const char *domain, const void *data, size_t n) {
    char h[129], *out = (char *)bbf_alloc(400);
    sig_hex(k, domain, data, n, h);
    snprintf(out, 400, "{\"alg\":\"ed25519\",\"key_id\":\"%s\",\"sig\":\"%s\"}", k->id, h);
    return out;
}

char *fx_sign2(const fx_key *a, const fx_key *b, const char *domain, const void *data, size_t n) {
    char ha[129], hb[129], *out = (char *)bbf_alloc(800);
    sig_hex(a, domain, data, n, ha);
    sig_hex(b, domain, data, n, hb);
    snprintf(out, 800, "{\"signatures\":[{\"alg\":\"ed25519\",\"key_id\":\"%s\",\"sig\":\"%s\"},{\"alg\":\"ed25519\",\"key_id\":\"%s\",\"sig\":\"%s\"}]}",
             a->id, ha, b->id, hb);
    return out;
}

int fx_write(const char *path, const void *d, size_t n) { return bbf_write_file_atomic(path, n ? d : "", n); }
int fx_write_str(const char *path, const char *s) { return fx_write(path, s, strlen(s)); }
char *fx_read(const char *path, size_t *n) {
    char *d = NULL;
    size_t l = 0;
    if (bbf_read_file(path, &d, &l) != BBF_OK) return NULL;
    if (n) *n = l;
    return d;
}

int fx_zip(const char *path, const fx_entry *e, int n) {
    mz_zip_archive z;
    void *buf = NULL;
    size_t len = 0;
    int i, rc;
    memset(&z, 0, sizeof z);
    if (!mz_zip_writer_init_heap(&z, 0, 4096)) return BBF_E_INTERNAL;
    for (i = 0; i < n; i++)
        if (!mz_zip_writer_add_mem(&z, e[i].name, e[i].data, e[i].len, MZ_BEST_COMPRESSION)) { mz_zip_writer_end(&z); return BBF_E_INTERNAL; }
    if (!mz_zip_writer_finalize_heap_archive(&z, &buf, &len)) { mz_zip_writer_end(&z); return BBF_E_INTERNAL; }
    rc = fx_write(path, buf, len);
    mz_free(buf);
    mz_zip_writer_end(&z);
    return rc;
}

void fx_root(char *out, size_t cap, const char *tag) {
    static int n;
    const char *t = getenv("TEMP");
    if (!t || !*t) t = getenv("TMPDIR");
    if (!t || !*t) t = "/tmp";
    snprintf(out, cap, "%s/bbpkg-%s-%d-%d", t, tag, (int)fx_getpid(), ++n);
    bbf_rmtree(out);
    bbf_mkdirs(out);
}

int fx_package(const char *dir, const fx_key *k, const char *id, const char *ver, const char *kind, const char *extra_json,
               const fx_entry *files, int nfiles, char msha[65]) {
    char zp[900], mp[900], sp[920], *man, *sig, zsha[65], fl[8192] = "", platforms[128];
    uint64_t zb = 0, total = 0;
    int i, rc, cls = bbf_pkg_class_of(kind);
    size_t ml;
    snprintf(zp, sizeof zp, "%s/%s-%s.zip", dir, id, ver);
    if (cls != BBF_PKG_PLACEHOLDER) {
        if ((rc = fx_zip(zp, files, nfiles)) != BBF_OK) return rc;
        bbf_sha256_file(zp, zsha, &zb);
        for (i = 0; i < nfiles; i++) {
            char h[65];
            size_t l = strlen(fl);
            bbf_sha256_hex(files[i].data, files[i].len, h);
            snprintf(fl + l, sizeof fl - l, "%s{\"path\":\"%s\",\"sha256\":\"%s\",\"bytes\":%u}", i ? "," : "", files[i].name, h, (unsigned)files[i].len);
            total += files[i].len;
        }
    }
    snprintf(platforms, sizeof platforms, cls == BBF_PKG_NATIVE ? "[\"%s\"]" : "[\"any\"]", bbf_platform_tag());
    man = (char *)bbf_alloc(16384);
    if (cls == BBF_PKG_PLACEHOLDER)
        snprintf(man, 16384, "{\"schema\":1,\"id\":\"%s\",\"version\":\"%s\",\"kind\":\"%s\",\"license\":\"CC0-1.0\",\"signing_class\":\"%s\","
                 "\"platforms\":%s,\"core_api\":{\"min\":1,\"max\":1},%s\"source\":\"fixture\",\"provenance\":{\"builder\":\"tests/packages\"}}",
                 id, ver, kind, bbf_pkg_class_name(cls), platforms, extra_json);
    else
        snprintf(man, 16384, "{\"schema\":1,\"id\":\"%s\",\"version\":\"%s\",\"kind\":\"%s\",\"license\":\"CC0-1.0\",\"signing_class\":\"%s\","
                 "\"platforms\":%s,\"core_api\":{\"min\":1,\"max\":1},%s\"archive\":{\"url\":\"%s-%s.zip\",\"sha256\":\"%s\",\"bytes\":%llu,"
                 "\"unpacked_bytes\":%llu},\"files\":[%s],\"source\":\"fixture\",\"provenance\":{\"builder\":\"tests/packages\"}}",
                 id, ver, kind, bbf_pkg_class_name(cls), platforms, extra_json, id, ver, zsha, (unsigned long long)zb,
                 (unsigned long long)total, fl);
    ml = strlen(man);
    snprintf(mp, sizeof mp, "%s/%s-%s.manifest.json", dir, id, ver);
    snprintf(sp, sizeof sp, "%s.sig", mp);
    if ((rc = fx_write(mp, man, ml)) != BBF_OK) { bbf_free(man); return rc; }
    sig = fx_sign(k, PKG_DOMAIN_MANIFEST, man, ml);
    rc = fx_write_str(sp, sig);
    if (msha) bbf_sha256_hex(man, ml, msha);
    bbf_free(sig);
    bbf_free(man);
    return rc;
}

int fx_catalog_entry(char *out, size_t cap, const char *dir, const char *id, const char *ver, const char *kind,
                     const char *deps_json, const char *platforms_json) {
    char mp[900], zp[900], msha[65], zsha[65] = "";
    char *m;
    size_t ml = 0;
    uint64_t zb = 0;
    pkg_manifest pm_;
    bbf_error e;
    snprintf(mp, sizeof mp, "%s/%s-%s.manifest.json", dir, id, ver);
    snprintf(zp, sizeof zp, "%s/%s-%s.zip", dir, id, ver);
    m = fx_read(mp, &ml);
    if (!m) return BBF_E_NOT_FOUND;
    bbf_sha256_hex(m, ml, msha);
    if (pkg_manifest_parse(m, ml, &pm_, &e) != BBF_OK) memset(&pm_, 0, sizeof pm_);
    if (bbf_exists(zp)) bbf_sha256_file(zp, zsha, &zb);
    snprintf(out, cap, "{\"id\":\"%s\",\"version\":\"%s\",\"kind\":\"%s\",\"manifest\":\"%s-%s.manifest.json\",\"manifest_sha256\":\"%s\","
             "\"platforms\":%s,\"dependencies\":%s,\"archive_bytes\":%llu,\"unpacked_bytes\":%llu%s%s%s}",
             id, ver, kind, id, ver, msha, platforms_json ? platforms_json : "[\"any\"]", deps_json ? deps_json : "[]",
             (unsigned long long)zb, (unsigned long long)pm_.unpacked_bytes, zsha[0] ? ",\"archive_sha256\":\"" : "", zsha, zsha[0] ? "\"" : "");
    pkg_manifest_free(&pm_);
    bbf_free(m);
    return BBF_OK;
}

int fx_catalog(const char *dir, const fx_key *k, int64_t serial, int64_t expires_ms, const char *entries_csv, const char *extra) {
    char p[900], sp[920], *c = (char *)bbf_alloc(65536), *sig;
    int rc;
    snprintf(c, 65536, "{\"schema\":1,\"serial\":%lld,\"expires_ms\":%lld,%s\"packages\":[%s]}", (long long)serial, (long long)expires_ms,
             extra ? extra : "", entries_csv);
    snprintf(p, sizeof p, "%s/catalog.json", dir);
    snprintf(sp, sizeof sp, "%s.sig", p);
    rc = fx_write_str(p, c);
    sig = fx_sign(k, PKG_DOMAIN_CATALOG, c, strlen(c));
    if (rc == BBF_OK) rc = fx_write_str(sp, sig);
    bbf_free(sig);
    bbf_free(c);
    return rc;
}

/* ------------------------------------------------------------------ loopback transport */
static int map_url(fx_transport *ft, const char *url, char *path, size_t cap) {
    const char *pre = FX_URL "/";
    if (strncmp(url, pre, strlen(pre))) return BBF_E_NOT_FOUND;
    snprintf(path, cap, "%s/%s", ft->dir, url + strlen(pre));
    return BBF_OK;
}

static int fx_get_small(void *user, const char *url, size_t max, char **data, size_t *len, bbf_error *err) {
    fx_transport *ft = (fx_transport *)user;
    char p[1200];
    ft->requests++;
    if (ft->fail_mode == 1) return bbf_err(err, BBF_E_NETWORK, "net", "fixture: network unreachable");
    if (ft->fail_mode == 3) return bbf_err(err, BBF_E_BUSY, "net", "fixture: HTTP 403 rate limit exceeded");
    if (map_url(ft, url, p, sizeof p) != BBF_OK || !(*data = fx_read(p, len))) return bbf_err(err, BBF_E_NOT_FOUND, "net", "fixture: 404 %s", url);
    if (*len > max) { bbf_free(*data); *data = NULL; return bbf_err(err, BBF_E_FORMAT, "net", "fixture: response over limit"); }
    return BBF_OK;
}

static int fx_download(void *user, const char *url, const char *dst_part, int resume, volatile int *cancel,
                       void (*progress)(void *, uint64_t, uint64_t), void *pu, bbf_error *err) {
    fx_transport *ft = (fx_transport *)user;
    char p[1200], *d;
    size_t n = 0;
    (void)progress; (void)pu;
    ft->requests++;
    if (ft->fail_mode == 1) return bbf_err(err, BBF_E_NETWORK, "net", "fixture: network unreachable");
    if (ft->fail_mode == 3) return bbf_err(err, BBF_E_BUSY, "net", "fixture: rate limited");
    if (cancel && *cancel) return BBF_CANCELLED;
    if (map_url(ft, url, p, sizeof p) != BBF_OK || !(d = fx_read(p, &n))) return bbf_err(err, BBF_E_NOT_FOUND, "net", "fixture: 404 %s", url);
    ft->downloads++;
    if (ft->fail_mode == 2) {   /* interrupted: half the bytes reach the .part file */
        fx_write(dst_part, d, n / 2);
        ft->fail_mode = 0;
        bbf_free(d);
        return bbf_err(err, BBF_E_INTERRUPTED, "net", "fixture: connection reset");
    }
    if (resume) {   /* resume: append the rest after the existing prefix */
        size_t have = 0;
        char *old = fx_read(dst_part, &have);
        bbf_free(old);
        (void)have;
    }
    if (ft->corrupt_download && n) d[n / 2] ^= 0x5a;
    fx_write(dst_part, d, n);
    bbf_free(d);
    if (ft->cancel_after_download && ft->cancel_flag) *ft->cancel_flag = 1;
    return BBF_OK;
}

void fx_transport_init(fx_transport *ft, const char *dir) {
    memset(ft, 0, sizeof *ft);
    ft->t.abi = 1;
    ft->t.size = (uint32_t)sizeof ft->t;
    ft->t.name = "fixture-loopback";
    ft->t.download = fx_download;
    ft->t.get_small = fx_get_small;
    ft->t.user = ft;
    bbf_strlcpy(ft->dir, dir, sizeof ft->dir);
}

bbf_pkgmgr *fx_open(const char *root, bbf_error *e) {
    char pk[800], tmp[800];
    bbf_pkg_config c;
    snprintf(pk, sizeof pk, "%s/packages", root);
    snprintf(tmp, sizeof tmp, "%s/temp", root);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    {   /* composition order (CR-003 §6 step 3): bbf_pkg_open, then bbf_pkg_bind_storage (REQ D-09) */
        bbf_pkgmgr *pm = bbf_pkg_open(&c, e);
        if (pm && fx_bind(pm, root, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
        return pm;
    }
}

int fx_bind(bbf_pkgmgr *pm, const char *root, bbf_error *e) {
    char u[800], b[800], t[800];
    bbf_store_config sc;
    snprintf(u, sizeof u, "%s/user", root);
    snprintf(b, sizeof b, "%s/backups", root);
    snprintf(t, sizeof t, "%s/temp", root);
    bbf_mkdirs(u); bbf_mkdirs(b); bbf_mkdirs(t);
    memset(&sc, 0, sizeof sc);
    sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = t;
    return bbf_pkg_bind_storage(pm, &sc, e);
}

char *fx_engine_manifest(char *out, size_t cap, const char *id, const char *ver, const char *provides_json, const char *requires_json) {
    snprintf(out, cap, "{\"schema\":\"blueberry.engine_manifest.v1\",\"module_id\":\"%s\",\"version\":\"%s\",\"module_abi\":1,"
             "\"core_api\":{\"min\":1,\"max\":1},\"provides\":%s,\"requires\":%s,\"optional_packages\":[],"
             "\"threading\":{\"max_concurrent_jobs\":1,\"uses_gpu\":false},\"license\":\"MIT\"}", id, ver, provides_json, requires_json ? requires_json : "[]");
    return out;
}
