/* Blueberry setup — update-manifest.v1 parsing and exact payload verification (PH09-REL-I01).
 * The rules mirror D-PACKAGES' update-manifest verifier (src/update/bbf_update.c parse_update_manifest, contract
 * v1.2.0): schema 1, product blueberry-core, canonical package SemVer, platform, stable channel, entry =
 * BBF_ACTIVATION_ENTRY, registry_format 1..3, payload {name, sha256, bytes, unpacked_bytes}, core_api >= 1, a files
 * inventory with safe '/'-separated paths whose sizes sum to unpacked_bytes and that contains the entry. The same JSON
 * document is consumed by the in-app updater, so a bundle the installer accepts is shaped for bbf_update too.
 * Authenticity is NOT established here: production trust roots are empty (trust-policy.md, PH02-DEC-009), engineering
 * bundles are unsigned, and the signature is a release gate (G11/G13). Integrity (SHA-256 + exact inventory) is. */
#include "setup.h"
#include "bbf_json.h"
#include "bbf/bbf_activation.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static int sha_hex_ok(const char *s) {
    int i;
    if (!s || strlen(s) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

static int ieq(const char *a, const char *b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
    return 1;
}

/* one path segment: non-empty, not . or .., printable ASCII without Windows-reserved characters, no trailing dot or
 * space, not a DOS device name (CON, PRN, AUX, NUL, COM1-9, LPT1-9, with or without extension) */
static int seg_ok(const char *s, size_t n) {
    static const char *dev[] = { "con", "prn", "aux", "nul", NULL };
    size_t i, stem;
    int k;
    if (n == 0 || n > 200) return 0;
    if ((n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.')) return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c >= 0x7f || strchr("<>:\"\\|?*", c)) return 0;
    }
    if (s[n - 1] == '.' || s[n - 1] == ' ') return 0;
    for (stem = 0; stem < n && s[stem] != '.'; stem++) {}
    for (k = 0; dev[k]; k++) if (stem == 3 && ieq(s, dev[k], 3)) return 0;
    if (stem == 4 && (ieq(s, "com", 3) || ieq(s, "lpt", 3)) && s[3] >= '1' && s[3] <= '9') return 0;
    return 1;
}

int st_rel_path_safe(const char *rel) {
    const char *p = rel, *q;
    if (!rel || !*rel || strlen(rel) > 240 || rel[0] == '/') return 0;
    for (;;) {
        q = strchr(p, '/');
        if (!seg_ok(p, q ? (size_t)(q - p) : strlen(p))) return 0;
        if (!q) return 1;
        p = q + 1;
    }
}

void st_manifest_free(st_manifest *m) {
    int i;
    if (!m) return;
    for (i = 0; i < m->nfiles; i++) bbf_free(m->files[i].path);
    bbf_free(m->files);
    m->files = NULL;
    m->nfiles = 0;
}

static const char *sget(const bj_val *o, const char *k) { const char *s = bj_str(bj_get(o, k)); return s ? s : ""; }

int st_manifest_parse(const char *buf, size_t n, st_manifest *m, bbf_error *err) {
    bj_doc *d;
    const bj_val *r, *v, *p, *f, *x;
    int64_t i64;
    uint64_t sum = 0;
    int rc = BBF_OK, found = 0, count = 0, a, b;
    memset(m, 0, sizeof *m);
    if (!buf || n == 0 || n > 4u * 1024u * 1024u) return bbf_err(err, BBF_E_FORMAT, "setup", "release manifest missing or too large");
    d = bj_parse(buf, n, 16, err);
    if (!d) return bbf_err(err, BBF_E_FORMAT, "setup", "release manifest is not strict JSON");
    r = bj_root(d);
#define BAD(...) do { rc = bbf_err(err, BBF_E_FORMAT, "setup", __VA_ARGS__); goto out; } while (0)
    if (!bj_is(r, BJ_OBJ)) BAD("release manifest is not an object");
    if (!bj_int(bj_get(r, "schema"), &i64) || i64 != 1 || strcmp(sget(r, "product"), "blueberry-core"))
        BAD("not a schema-1 blueberry-core update manifest");
    if (!bbf_version_package_valid(sget(r, "version"))) BAD("version is not canonical package SemVer");
    bbf_strlcpy(m->version, sget(r, "version"), sizeof m->version);
    if (!sget(r, "platform")[0] || strlen(sget(r, "platform")) >= sizeof m->platform) BAD("platform missing");
    bbf_strlcpy(m->platform, sget(r, "platform"), sizeof m->platform);
    /* PH09-REL-I02 (N6): the channel is recorded, never assumed. Which channel a caller accepts is trust policy
     * (setup_main.c st_channel_policy): an engineering setup accepts only "engineering" bundles; "stable" requires a
     * production signature that no Phase 09 build can verify. Any other value is malformed. */
    if (strcmp(sget(r, "channel"), "stable") && strcmp(sget(r, "channel"), "engineering")) BAD("channel must be engineering or stable");
    bbf_strlcpy(m->channel, sget(r, "channel"), sizeof m->channel);
    /* PH09-REL-INT01 (R4): trust is optional (pre-I02 manifests carry none) but never free text */
    v = bj_get(r, "trust");
    if (v && (!bj_str(v) || (strcmp(bj_str(v), "engineering-unsigned") && strcmp(bj_str(v), "engineering-test-trust")))) BAD("trust must be engineering-unsigned or engineering-test-trust");
    bbf_strlcpy(m->trust, v ? bj_str(v) : "", sizeof m->trust);
    /* PH09-REL-INT01 (R1/R2): builds that take install.lock declare it; a manifest without it is a legacy build */
    v = bj_get(r, "coordination");
    if (v && (!bj_str(v) || strcmp(bj_str(v), ST_COORDINATION))) BAD("coordination must be %s", ST_COORDINATION);
    m->lock_aware = v != NULL;
    if (strcmp(sget(r, "entry"), BBF_ACTIVATION_ENTRY)) BAD("entry must be %s for this platform's launcher", BBF_ACTIVATION_ENTRY);
    bbf_strlcpy(m->entry, BBF_ACTIVATION_ENTRY, sizeof m->entry);
    v = bj_get(r, "registry_format");
    if (!v) m->registry_format = 1;
    else if (!bj_int(v, &i64) || i64 < 1 || i64 > 3) BAD("registry_format must be 1, 2 or 3");
    else m->registry_format = (int)i64;
    if (!bj_int(bj_get(r, "core_api"), &i64) || i64 < 1 || i64 > 65535) BAD("core_api required");
    m->core_api = (uint32_t)i64;
    p = bj_get(r, "payload");
    if (!bj_is(p, BJ_OBJ) || !sget(p, "name")[0] || !sha_hex_ok(sget(p, "sha256")) || !bj_int(bj_get(p, "bytes"), &i64) || i64 < 0)
        BAD("payload {name, sha256, bytes, unpacked_bytes} required");
    m->payload_bytes = (uint64_t)i64;
    if (!bj_int(bj_get(p, "unpacked_bytes"), &i64) || i64 < 0) BAD("payload {name, sha256, bytes, unpacked_bytes} required");
    m->unpacked = (uint64_t)i64;
    if (!st_rel_path_safe(sget(p, "name")) || strchr(sget(p, "name"), '/')) BAD("payload name unsafe");
    bbf_strlcpy(m->payload_name, sget(p, "name"), sizeof m->payload_name);
    bbf_strlcpy(m->payload_sha, sget(p, "sha256"), sizeof m->payload_sha);
    /* optional identity (PH09): never trusted for policy, reported only */
    if (strlen(sget(r, "build_id")) < sizeof m->build_id) bbf_strlcpy(m->build_id, sget(r, "build_id"), sizeof m->build_id);
    if (strlen(sget(r, "source_sha")) < sizeof m->source_sha) bbf_strlcpy(m->source_sha, sget(r, "source_sha"), sizeof m->source_sha);
    f = bj_get(r, "files");
    if (!bj_is(f, BJ_ARR)) BAD("files inventory required");
    for (x = f->child; x; x = x->next) count++;
    if (count < 1 || count > ST_MAX_FILES) BAD("files inventory required (1..%d entries)", ST_MAX_FILES);
    m->files = (st_file *)bbf_alloc(sizeof(st_file) * (size_t)count);
    if (!m->files) { rc = bbf_err(err, BBF_E_INTERNAL, "setup", "out of memory"); goto out; }
    memset(m->files, 0, sizeof(st_file) * (size_t)count);
    for (x = f->child; x; x = x->next) {
        st_file *sf = &m->files[m->nfiles];
        const char *path = sget(x, "path"), *sha = sget(x, "sha256");
        if (!bj_is(x, BJ_OBJ) || !st_rel_path_safe(path) || !sha_hex_ok(sha) || !bj_int(bj_get(x, "bytes"), &i64) || i64 < 0)
            BAD("bad inventory entry #%d", m->nfiles);
        sf->path = bbf_strdup(path);
        bbf_strlcpy(sf->sha, sha, sizeof sf->sha);
        sf->bytes = (uint64_t)i64;
        sum += sf->bytes;
        if (!strcmp(path, m->entry)) found = 1;
        m->nfiles++;
    }
    for (a = 0; a < m->nfiles; a++)      /* case-insensitive duplicates collide on NTFS */
        for (b = a + 1; b < m->nfiles; b++)
            if (strlen(m->files[a].path) == strlen(m->files[b].path) && ieq(m->files[a].path, m->files[b].path, strlen(m->files[a].path)))
                BAD("duplicate inventory path %s", m->files[b].path);
    if (sum != m->unpacked || !found) BAD("inventory sizes/entry inconsistent");
#undef BAD
out:
    bj_free(d);
    if (rc != BBF_OK) st_manifest_free(m);
    return rc;
}

int st_manifest_load_bytes(const char *path, st_manifest *m, char **bytes, size_t *nb, bbf_error *err) {
    char *d = NULL;
    size_t n = 0;
    int rc;
    memset(m, 0, sizeof *m);
    *bytes = NULL;
    *nb = 0;
    if (bbf_read_file(path, &d, &n) != BBF_OK) return bbf_err(err, BBF_E_NOT_FOUND, "setup", "cannot read %s", path);
    rc = st_manifest_parse(d, n, m, err);
    if (rc != BBF_OK) { bbf_free(d); return rc; }
    *bytes = d;
    *nb = n;
    return BBF_OK;
}

int st_inventory_equal(const st_manifest *a, const st_manifest *b) {
    int i, j;
    if (a->nfiles != b->nfiles || a->unpacked != b->unpacked) return 0;
    for (i = 0; i < a->nfiles; i++) {
        for (j = 0; j < b->nfiles; j++) if (!strcmp(a->files[i].path, b->files[j].path)) break;
        if (j == b->nfiles || a->files[i].bytes != b->files[j].bytes || strcmp(a->files[i].sha, b->files[j].sha)) return 0;
    }
    return 1;
}

int st_manifest_load(const char *path, st_manifest *m, bbf_error *err) {
    char *d = NULL;
    size_t n = 0;
    int rc;
    memset(m, 0, sizeof *m);
    if (bbf_read_file(path, &d, &n) != BBF_OK) return bbf_err(err, BBF_E_NOT_FOUND, "setup", "cannot read %s", path);
    rc = st_manifest_parse(d, n, m, err);
    bbf_free(d);
    return rc;
}

/* ------------------------------------------------------------------ exact inventory verification */
typedef struct vctx { const char *root; const st_manifest *m; unsigned char *seen; const char *const *extra; } vctx;

static int find_file(const st_manifest *m, const char *rel) {
    int i;
    for (i = 0; i < m->nfiles; i++) if (!strcmp(m->files[i].path, rel)) return i;
    return -1;
}

static int verify_one(void *user, const char *rel, int is_dir, bbf_error *err) {
    vctx *c = (vctx *)user;
    char full[ST_PATH], sha[65];
    uint64_t bytes = 0;
    int i;
    if (is_dir) return BBF_OK;
    i = find_file(c->m, rel);
    if (i < 0 && c->extra) {
        int k;
        for (k = 0; c->extra[k]; k++) if (!strcmp(c->extra[k], rel)) return BBF_OK;   /* exact top-level name only */
    }
    if (i < 0) return bbf_err(err, BBF_E_VERIFY, "setup", "unexpected file not in the manifest: %s", rel);
    if (bbf_path_join(full, sizeof full, c->root, rel) != BBF_OK) return bbf_err(err, BBF_E_ARG, "setup", "path too long");
    if (bbf_sha256_file(full, sha, &bytes) != BBF_OK) return bbf_err(err, BBF_E_IO, "setup", "cannot read %s", rel);
    if (bytes != c->m->files[i].bytes) return bbf_err(err, BBF_E_VERIFY, "setup", "size mismatch: %s (%llu, manifest %llu)", rel,
                                                     (unsigned long long)bytes, (unsigned long long)c->m->files[i].bytes);
    if (strcmp(sha, c->m->files[i].sha)) return bbf_err(err, BBF_E_VERIFY, "setup", "SHA-256 mismatch: %s", rel);
    c->seen[i] = 1;
    return BBF_OK;
}

int st_verify_tree(const char *dir, const st_manifest *m, bbf_error *err) { return st_verify_tree_ex(dir, m, NULL, err); }

int st_verify_tree_ex(const char *dir, const st_manifest *m, const char *const *extra, bbf_error *err) {
    vctx c;
    int rc, i;
    if (!bbf_exists(dir)) return bbf_err(err, BBF_E_NOT_FOUND, "setup", "payload directory missing: %s", dir);
    c.root = dir;
    c.m = m;
    c.extra = extra;
    c.seen = (unsigned char *)bbf_alloc((size_t)m->nfiles + 1);
    if (!c.seen) return bbf_err(err, BBF_E_INTERNAL, "setup", "out of memory");
    memset(c.seen, 0, (size_t)m->nfiles + 1);
    rc = st_walk(dir, verify_one, &c, err);
    for (i = 0; rc == BBF_OK && i < m->nfiles; i++)
        if (!c.seen[i]) rc = bbf_err(err, BBF_E_VERIFY, "setup", "missing file listed in the manifest: %s", m->files[i].path);
    bbf_free(c.seen);
    return rc;
}
