/* PRV-R03 — provisioning of existing accepted packages through the existing package manager. See bb_provision.h.
 * Owner: PRV-R03. Uses only the public package-manager contract (bbf_pkg.h) and cJSON; no registry access of its own. */
#include "bb_provision.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include <cJSON.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__) && !defined(__clang__)
/* diagnostic and path buffers are bounded on purpose (a truncated message is acceptable, an overflow impossible) */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif

/* ------------------------------------------------------------------ the accepted INT06 identities
 * Source of truth: packaging/distribution/provisioning-set.v1.json (+ package-inventory.v1.json / releases.v1.json and the
 * pins of tests/release/test_rel_unified_pkg.c). Keys: PUBLIC halves of the fixed-seed engineering TEST signers. */
#define K_DIR "test-director-ci", "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00", "native,asset"
#define K_MEDIA "test-g-media-native", "e906b0e016e678e3f67e47215bf0f1abf47f3dcd8b4f64c74c7642127f25c9c2", "native"
#define K_ASR "test-h-asr-native", "d87c98f88a745c3ac3a7a312bec420dac377fbce09be365a05263daec8e80563", "native"
#define K_SUB "test-bb-subtitle-ci", "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751", "native,data"
static const bb_prov_item k_items[] = {
    { "runtime.ffmpeg-min", "8.1.4-bb.4", "media", 1, "9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f",
      "6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50", 7916959, 19779797, K_MEDIA, "media/packages/runtime.ffmpeg-min", "" },
    { "module.media", "1.1.1", "media", 1, "589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18",
      "3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4", 48395, 136858, K_MEDIA, "media/packages/module.media", "runtime.ffmpeg-min" },
    { "font.base", "1.0.0", "subtitle", 0, "0993ecd5567fa1cab7ec78bba1690c9bad04d50473466776f3652acd547c9ff3",
      "6a8db242ca1a9163263ace6a044e36a44bef5c949b41e825391012696b2faa61", 2313891, 4156173, K_SUB, "subtitle/packages", "" },
    { "bb.tpl.core", "1.0.0", "subtitle", 0, "e3a06a25001244317918fef3344483004ac248ba2c92d48fdd878f2cf204fcc3",
      "e34e7d08c07fb177e8ade83a1ed1ca55b8c1879d64eb1016a4407e39c3995fc4", 19449, 44721, K_SUB, "subtitle/packages", "font.base" },
    { "bb.subtitle", "1.1.0", "subtitle", 0, "d30b47065721ad31a2bf21c74aa9eb5aea2961966918a2f2ecd566229440317b",
      "ac5dd6362a06e67d1817166875076365976fe56e05cfaaf6e01e03bb2fe710c9", 1212844, 2961547, K_SUB, "subtitle/packages", "font.base,bb.tpl.core" },
    { "module.asr", "1.1.0", "asr", 0, "6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e",
      "a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af", 849195, 1921986, K_ASR, "asr/module.asr", "" },
    { "bb.director", "0.8.2", "director", 0, "53c2c2ddf5b15fec7ce1221537f952c61fe244904bcc84fd301e4af4ca9c30db",
      "e2aec9903598e11a9b5a60f22cd11fb32e9c0b4bf63c73b4d54184d4fc4a9485", 350887, 769083, K_DIR, "director", "" },
    { "bb.materials.core", "1.0.1", "director", 0, "796add12ca0a6136a53bc60af8a36d5a20a8df3bc172151f3c135ba33b5ba0fa",
      "8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f", 1075071, 1099880, K_DIR, "director", "bb.director" },
    { "bb.assets.interior", "1.0.1", "director", 0, "10c10a91168b69f717a17d77482f922af2b1b1112e116c1f791005ad4fb7640a",
      "37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c", 1783487, 2617414, K_DIR, "director", "bb.director,bb.materials.core" },
};
static const bb_prov_set k_accepted = { "accepted-int06", k_items, (int)(sizeof k_items / sizeof k_items[0]) };
static const bb_prov_set *g_set;

const bb_prov_set *bb_prov_accepted(void) { return &k_accepted; }
void bb_prov__set_override(const bb_prov_set *s) { g_set = s; }
const bb_prov_set *bb_prov_current(void) { return g_set ? g_set : &k_accepted; }

/* ------------------------------------------------------------------ helpers */
#define PMAX 1200
static int fail(char *err, size_t cap, int rc, const char *fmt, ...) BBF_PRINTF(4, 5);
static int fail(char *err, size_t cap, int rc, const char *fmt, ...) {
    va_list ap;
    if (err && cap) { va_start(ap, fmt); vsnprintf(err, cap, fmt, ap); va_end(ap); }
    return rc;
}
static int idx_of(const bb_prov_set *s, const char *id) {
    int i;
    for (i = 0; i < s->n; i++) if (!strcmp(s->items[i].id, id)) return i;
    return -1;
}
/* calls fn for every id of a comma list (bounded tokens) */
static int each_token(const char *list, int (*fn)(void *u, const char *tok), void *u) {
    char tok[160];
    const char *p = list ? list : "";
    while (*p) {
        size_t n = strcspn(p, ",");
        if (n && n < sizeof tok) {
            int rc;
            memcpy(tok, p, n);
            tok[n] = 0;
            while (n && tok[n - 1] == ' ') tok[--n] = 0;
            { char *t = tok; while (*t == ' ') t++; if (*t && (rc = fn(u, t)) != BBF_OK) return rc; }
        } else if (n) return BBF_E_ARG;
        p += n;
        if (*p == ',') p++;
    }
    return BBF_OK;
}
typedef struct sel_ctx { const bb_prov_set *s; unsigned char *want; char bad[160]; } sel_ctx;
static int mark_closure(sel_ctx *c, int i, int depth);
static int dep_tok(void *u, const char *t) {
    sel_ctx *c = (sel_ctx *)u;
    int k = idx_of(c->s, t);
    if (k < 0) { snprintf(c->bad, sizeof c->bad, "dependency %s is not part of the accepted set", t); return BBF_E_DEPENDENCY; }
    return mark_closure(c, k, 1);
}
static int mark_closure(sel_ctx *c, int i, int depth) {
    if (depth > 16) return BBF_E_DEPENDENCY;
    if (c->want[i]) return BBF_OK;
    c->want[i] = 1;
    return each_token(c->s->items[i].deps, dep_tok, c);
}
static int sel_tok(void *u, const char *t) {
    sel_ctx *c = (sel_ctx *)u;
    int i, any = 0, rc;
    if (!strcmp(t, "essential") || !strcmp(t, "all")) {
        for (i = 0; i < c->s->n; i++)
            if ((!strcmp(t, "all") || c->s->items[i].essential) && (rc = mark_closure(c, i, 0)) != BBF_OK) return rc;
        return BBF_OK;
    }
    if (!strncmp(t, "group:", 6)) {
        for (i = 0; i < c->s->n; i++)
            if (!strcmp(c->s->items[i].group, t + 6)) { any = 1; if ((rc = mark_closure(c, i, 0)) != BBF_OK) return rc; }
        if (!any) { snprintf(c->bad, sizeof c->bad, "unknown group %s", t + 6); return BBF_E_ARG; }
        return BBF_OK;
    }
    if ((i = idx_of(c->s, t)) < 0) { snprintf(c->bad, sizeof c->bad, "%s is not an accepted package of this build", t); return BBF_E_NOT_FOUND; }
    return mark_closure(c, i, 0);
}
/* want[] = selection + closure; BBF_OK or a refusal with c->bad */
static int select_items(const bb_prov_set *s, const char *selection, unsigned char *want, char *err, size_t cap) {
    sel_ctx c;
    int rc;
    memset(&c, 0, sizeof c);
    c.s = s; c.want = want;
    memset(want, 0, (size_t)s->n);
    if (!selection || !*selection) return fail(err, cap, BBF_E_ARG, "empty selection");
    rc = each_token(selection, sel_tok, &c);
    if (rc != BBF_OK) return fail(err, cap, rc, "%s", c.bad[0] ? c.bad : "invalid selection");
    return BBF_OK;
}

int bb_prov_selection_bytes(const char *selection, int64_t *archive_bytes, int64_t *unpacked_bytes, int *count) {
    const bb_prov_set *s = bb_prov_current();
    unsigned char want[64];
    int i, rc, n = 0;
    int64_t a = 0, u = 0;
    if (s->n > 64) return BBF_E_INTERNAL;
    if ((rc = select_items(s, selection, want, NULL, 0)) != BBF_OK) return rc;
    for (i = 0; i < s->n; i++) if (want[i]) { a += s->items[i].archive_bytes; u += s->items[i].unpacked_bytes; n++; }
    if (archive_bytes) *archive_bytes = a;
    if (unpacked_bytes) *unpacked_bytes = u;
    if (count) *count = n;
    return BBF_OK;
}

static void pj(char *out, size_t cap, const char *a, const char *b) {
    if (bbf_path_join(out, cap, a, b) != BBF_OK) out[0] = 0;
}
static int is_file(const char *p) { return p && p[0] && bbf_exists(p); }
/* 1 when tok is one element of the comma list */
static int has_token(const char *list, const char *tok) {
    size_t n = strlen(tok);
    const char *p = list;
    while (p && *p) {
        size_t l = strcspn(p, ",");
        if (l == n && !strncmp(p, tok, n)) return 1;
        p += l;
        if (*p == ',') p++;
    }
    return 0;
}

/* the folder (out) holding <id>-<ver>.manifest.json among the supported layouts: flat, <layout>, engineering/<layout>,
 * <id>, packages/<id>, packages, <id>-<version> (download staging). Deterministic, no recursion, no link following beyond the OS's own path resolution. */
static int locate(const char *src, const bb_prov_item *it, char *out, size_t cap) {
    char cand[7][PMAX], name[300], p[PMAX], idv[300];
    int k;
    snprintf(name, sizeof name, "%s-%s.manifest.json", it->id, it->version);
    snprintf(cand[0], PMAX, "%s", src);
    pj(cand[1], PMAX, src, it->layout ? it->layout : "");
    { char e[PMAX]; pj(e, sizeof e, src, "engineering"); pj(cand[2], PMAX, e, it->layout ? it->layout : ""); }
    pj(cand[3], PMAX, src, it->id);
    { char e[PMAX]; pj(e, sizeof e, src, "packages"); pj(cand[4], PMAX, e, it->id); snprintf(cand[5], PMAX, "%s", e); }
    snprintf(idv, sizeof idv, "%s-%s", it->id, it->version);
    pj(cand[6], PMAX, src, idv);   /* the download staging layout (bb_prov_fetch) */
    for (k = 0; k < 7; k++) {
        if (!cand[k][0]) continue;
        pj(p, sizeof p, cand[k], name);
        if (is_file(p)) { snprintf(out, cap, "%s", cand[k]); return 1; }
    }
    out[0] = 0;
    return 0;
}

static const char *js(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

/* checks one located item against its pins; fills archive name. 0 ok, else a refusal text in why */
typedef struct chk { char dir[PMAX], archive[300], why[300]; int located, mismatch, unsigned_, archive_missing; } chk;
static int check_item(const bb_prov_set *s, const bb_prov_item *it, const char *src, int hash_archive, chk *c) {
    char p[PMAX], h[65], name[300];
    uint64_t n = 0;
    char *mb = NULL; size_t ml = 0;
    cJSON *m = NULL;
    int rc = 0;
    memset(c, 0, sizeof *c);
    if (!locate(src, it, c->dir, sizeof c->dir)) { snprintf(c->why, sizeof c->why, "not in the source folder"); return 1; }
    c->located = 1;
    snprintf(name, sizeof name, "%s-%s.manifest.json", it->id, it->version);
    pj(p, sizeof p, c->dir, name);
    if (bbf_sha256_file(p, h, &n) != BBF_OK) { snprintf(c->why, sizeof c->why, "manifest unreadable"); c->mismatch = 1; return 1; }
    if (strcmp(h, it->manifest_sha256)) {
        snprintf(c->why, sizeof c->why, "manifest is not the accepted identity (sha256 %.16s..., expected %.16s...): substitute refused", h, it->manifest_sha256);
        c->mismatch = 1;
        return 1;
    }
    {   char sp[PMAX + 8]; snprintf(sp, sizeof sp, "%s.sig", p);
        if (!is_file(sp)) { snprintf(c->why, sizeof c->why, "signature file %s.sig missing: unsigned import refused", name); c->unsigned_ = 1; return 1; } }
    if (bbf_read_file(p, &mb, &ml) != BBF_OK || !(m = cJSON_ParseWithLength(mb, ml))) {
        bbf_free(mb);
        snprintf(c->why, sizeof c->why, "manifest unreadable");
        c->mismatch = 1;
        return 1;
    }
    {   /* the signed manifest's own dependencies must be inside the pinned closure of this item */
        const cJSON *d;
        cJSON_ArrayForEach(d, cJSON_GetObjectItemCaseSensitive(m, "dependencies")) {
            const char *di = js(d, "id");
            int k = di ? idx_of(s, di) : -1;
            if (k < 0 || !has_token(it->deps, di)) { snprintf(c->why, sizeof c->why, "manifest dependency %s is outside the accepted closure", di ? di : "?"); rc = 1; c->mismatch = 1; break; }
        }
    }
    if (!rc) {
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(m, "archive");
        const char *url = js(a, "url"), *base;
        if (!url) { snprintf(c->why, sizeof c->why, "manifest names no archive"); rc = 1; c->mismatch = 1; }
        else {
            base = strrchr(url, '/');
            base = base ? base + 1 : url;
            if (!bbf_path_component_safe(base)) { snprintf(c->why, sizeof c->why, "archive name rejected"); rc = 1; c->mismatch = 1; }
            else snprintf(c->archive, sizeof c->archive, "%s", base);
        }
    }
    cJSON_Delete(m);
    bbf_free(mb);
    if (rc) return rc;
    pj(p, sizeof p, c->dir, c->archive);
    if (!is_file(p)) { snprintf(c->why, sizeof c->why, "archive %s missing", c->archive); c->archive_missing = 1; return 1; }
    if (hash_archive) {
        if (bbf_sha256_file(p, h, &n) != BBF_OK) { snprintf(c->why, sizeof c->why, "archive unreadable"); c->mismatch = 1; return 1; }
        if ((int64_t)n != it->archive_bytes || strcmp(h, it->archive_sha256)) {
            snprintf(c->why, sizeof c->why, "archive is not the accepted identity (%llu bytes, sha256 %.16s...): substitute refused", (unsigned long long)n, h);
            c->mismatch = 1;
            return 1;
        }
    }
    return 0;
}

/* registry state of one item: 2 exact version active, 1 another version active, 0 none, BBF_E_BUSY */
static int reg_state(bbf_pkgmgr *pm, const bb_prov_item *it, char *ver, size_t vcap) {
    bbf_error e;
    int a;
    memset(&e, 0, sizeof e);
    ver[0] = 0;
    a = bbf_pkg_active_ex(pm, it->id, ver, vcap, NULL, 0, &e);
    if (a == BBF_E_BUSY) return BBF_E_BUSY;
    if (a != 1) return 0;
    return bbf_version_identical(ver, it->version) ? 2 : 1;
}

/* ------------------------------------------------------------------ plan */
int bb_prov_plan(bbf_pkgmgr *pm, const char *source, const char *selection, const char *packages_root, char **plan_json,
                 char *err, size_t cap) {
    const bb_prov_set *s = bb_prov_current();
    unsigned char want[64];
    cJSON *pl, *steps;
    int i, rc, nimp = 0, ok = 1;
    int64_t arch = 0, unp = 0, req;
    uint64_t freeb = 0;
    char refusal[400] = "", *txt;
    bbf_error e;
    if (plan_json) *plan_json = NULL;
    if (!pm || !source || !*source || !plan_json) return fail(err, cap, BBF_E_ARG, "plan needs a package manager, a source folder and an output");
    if (s->n > 64) return fail(err, cap, BBF_E_INTERNAL, "set too large");
    memset(&e, 0, sizeof e);
    if ((rc = bbf_path_is_local(source, &e)) != BBF_OK) return fail(err, cap, rc, "source folder refused: %s", e.message);   /* F-09 */
    if ((rc = select_items(s, selection, want, err, cap)) != BBF_OK) return rc;
    pl = cJSON_CreateObject();
    cJSON_AddStringToObject(pl, "schema", BB_PROV_PLAN_SCHEMA);
    cJSON_AddStringToObject(pl, "set", s->name);
    cJSON_AddStringToObject(pl, "source", source);
    cJSON_AddStringToObject(pl, "selection", selection);
    steps = cJSON_AddArrayToObject(pl, "steps");
    for (i = 0; i < s->n; i++) {
        const bb_prov_item *it = &s->items[i];
        cJSON *st;
        char ver[64];
        chk c;
        int r;
        if (!want[i]) continue;
        st = cJSON_CreateObject();
        cJSON_AddStringToObject(st, "id", it->id);
        cJSON_AddStringToObject(st, "version", it->version);
        cJSON_AddStringToObject(st, "group", it->group);
        cJSON_AddBoolToObject(st, "essential", it->essential);
        cJSON_AddNumberToObject(st, "archive_bytes", (double)it->archive_bytes);
        cJSON_AddNumberToObject(st, "unpacked_bytes", (double)it->unpacked_bytes);
        cJSON_AddStringToObject(st, "manifest_sha256", it->manifest_sha256);
        r = reg_state(pm, it, ver, sizeof ver);
        if (r == BBF_E_BUSY) {
            cJSON_AddStringToObject(st, "action", "busy");
            ok = 0;
            if (!refusal[0]) snprintf(refusal, sizeof refusal, "the package manager is busy with another operation; try again");
        } else if (r == 2) {
            cJSON_AddStringToObject(st, "action", "installed");
        } else if (check_item(s, it, source, 1, &c)) {
            cJSON_AddStringToObject(st, "action", c.mismatch ? "refused_identity" : c.unsigned_ ? "refused_unsigned" : "missing");
            cJSON_AddStringToObject(st, "reason", c.why);
            if (r == 1) cJSON_AddStringToObject(st, "active_version", ver);
            ok = 0;
            if (!refusal[0]) snprintf(refusal, sizeof refusal, "%s %s: %s", it->id, it->version, c.why);
        } else {
            cJSON_AddStringToObject(st, "action", r == 1 ? "import_beside_other_version" : "import");
            if (r == 1) cJSON_AddStringToObject(st, "active_version", ver);
            cJSON_AddStringToObject(st, "dir", c.dir);
            cJSON_AddStringToObject(st, "archive", c.archive);
            nimp++;
            arch += it->archive_bytes;
            unp += it->unpacked_bytes;
        }
        cJSON_AddItemToArray(steps, st);
    }
    req = nimp ? arch + unp + BB_PROV_MARGIN_BYTES : 0;
    cJSON_AddNumberToObject(pl, "import_count", nimp);
    cJSON_AddNumberToObject(pl, "archive_bytes", (double)arch);
    cJSON_AddNumberToObject(pl, "installed_bytes", (double)unp);
    cJSON_AddNumberToObject(pl, "required_bytes", (double)req);
    if (packages_root && *packages_root && bbf_disk_free_bytes(packages_root, &freeb) == BBF_OK) {
        cJSON_AddNumberToObject(pl, "free_bytes", (double)freeb);
        if (ok && (int64_t)freeb < req) {
            ok = 0;
            snprintf(refusal, sizeof refusal, "not enough free space: %lld bytes needed, %llu available", (long long)req, (unsigned long long)freeb);
            cJSON_AddStringToObject(pl, "refusal_code", "disk_full");
        }
    } else {
        cJSON_AddNullToObject(pl, "free_bytes");
    }
    cJSON_AddBoolToObject(pl, "ok", ok);
    if (ok && !nimp) cJSON_AddStringToObject(pl, "note", "everything selected is already installed");
    if (ok) cJSON_AddNullToObject(pl, "refusal"); else cJSON_AddStringToObject(pl, "refusal", refusal);
    txt = cJSON_PrintUnformatted(pl);
    cJSON_Delete(pl);
    if (!txt) return fail(err, cap, BBF_E_INTERNAL, "out of memory");
    *plan_json = bbf_strdup(txt);
    cJSON_free(txt);
    if (!*plan_json) return fail(err, cap, BBF_E_INTERNAL, "out of memory");
    if (err && cap) err[0] = 0;
    return BBF_OK;
}

/* ------------------------------------------------------------------ run */
typedef struct sub_pr { const bbf_progress *outer; double base, span; } sub_pr;
static void sub_report(void *u, double f, const char *stage) {
    sub_pr *s = (sub_pr *)u;
    if (s->outer && s->outer->report) s->outer->report(s->outer->user, s->base + s->span * (f < 0 ? 0 : f > 1 ? 1 : f), stage ? stage : "prov.stage.import");
}
static int cancelled(const bbf_progress *pr) { return pr && pr->cancel && *pr->cancel; }

int bb_prov_run(bbf_pkgmgr *pm, const char *plan_json, const bbf_progress *pr, char **report_json, char *err, size_t cap) {
    const bb_prov_set *s = bb_prov_current();
    cJSON *pl = plan_json ? cJSON_Parse(plan_json) : NULL, *rep, *out, *st;
    const cJSON *steps;
    int added[64], nadded = 0, rc = BBF_OK, k, done = 0;
    int64_t total = 0, acc = 0;
    char msg[600] = "", *txt;
    if (report_json) *report_json = NULL;
    if (!pm || !cJSON_IsObject(pl) || !js(pl, "schema") || strcmp(js(pl, "schema"), BB_PROV_PLAN_SCHEMA)) {
        cJSON_Delete(pl);
        return fail(err, cap, BBF_E_ARG, "not a provisioning plan");
    }
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(pl, "ok"))) {
        rc = fail(err, cap, BBF_E_STATE, "the plan cannot run: %s", js(pl, "refusal") ? js(pl, "refusal") : "refused");
        cJSON_Delete(pl);
        return rc;
    }
    if (!js(pl, "set") || strcmp(js(pl, "set"), s->name)) { cJSON_Delete(pl); return fail(err, cap, BBF_E_CONFLICT, "the plan was made for another package set"); }
    steps = cJSON_GetObjectItemCaseSensitive(pl, "steps");
    rep = cJSON_CreateObject();
    cJSON_AddStringToObject(rep, "schema", BB_PROV_REPORT_SCHEMA);
    cJSON_AddStringToObject(rep, "set", s->name);
    out = cJSON_AddArrayToObject(rep, "steps");
    /* re-check every pin of every import step before the first import (a file changed since planning: nothing done) */
    cJSON_ArrayForEach(st, steps) {
        const char *act = js(st, "action"), *id = js(st, "id");
        int i = id ? idx_of(s, id) : -1;
        chk c;
        if (i < 0 || !act) { rc = fail(msg, sizeof msg, BBF_E_CONFLICT, "plan names an unknown package"); break; }
        if (strncmp(act, "import", 6)) continue;
        if (check_item(s, &s->items[i], js(pl, "source"), 1, &c) || !js(st, "dir") || strcmp(c.dir, js(st, "dir"))) {
            rc = fail(msg, sizeof msg, BBF_E_CONFLICT, "%s changed since the plan was made (%s): nothing imported", id, c.why[0] ? c.why : "moved");
            break;
        }
        total += s->items[i].archive_bytes + 1;
    }
    /* engineering TEST keys of the steps' signers (a production-trust manager refuses: reported, nothing imported) */
    if (rc == BBF_OK) {
        cJSON_ArrayForEach(st, steps) {
            const char *act = js(st, "action");
            int i = idx_of(s, js(st, "id"));
            bbf_error e;
            int t;
            if (strncmp(act, "import", 6)) continue;
            memset(&e, 0, sizeof e);
            t = bbf_pkg_trust_add(pm, s->items[i].key_id, s->items[i].key_pub, s->items[i].key_allow, &e);
            if (t != BBF_OK && t != BBF_E_CONFLICT) {
                rc = fail(msg, sizeof msg, t, "this build does not accept the engineering signer %s (%s): nothing imported%s", s->items[i].key_id,
                          e.message[0] ? e.message : bbf_status_name(t),
                          t == BBF_E_FORBIDDEN ? " (production trust; the accepted packages are engineering-signed and production signing is deferred)" : "");
                break;
            }
        }
    }
    if (rc == BBF_OK) {
        cJSON_ArrayForEach(st, steps) {
            const char *act = js(st, "action"), *id = js(st, "id");
            int i = idx_of(s, id), r;
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "id", id);
            cJSON_AddStringToObject(o, "version", s->items[i].version);
            cJSON_AddItemToArray(out, o);
            if (strncmp(act, "import", 6)) { cJSON_AddStringToObject(o, "outcome", "already_installed"); continue; }
            if (cancelled(pr)) { rc = BBF_CANCELLED; snprintf(msg, sizeof msg, "cancelled before %s", id); cJSON_AddStringToObject(o, "outcome", "not_started"); break; }
            {
                bbf_error e;
                bbf_progress sp;
                sub_pr spu;
                memset(&e, 0, sizeof e);
                spu.outer = pr;
                spu.base = total ? (double)acc / (double)total : 0;
                spu.span = total ? (double)(s->items[i].archive_bytes + 1) / (double)total : 0;
                sp.user = &spu; sp.report = sub_report; sp.cancel = pr ? pr->cancel : NULL;
                if (pr && pr->report) pr->report(pr->user, spu.base, "prov.stage.import");
                r = bbf_pkg_import(pm, js(st, "dir"), id, s->items[i].version, &sp, &e);
                if (r == BBF_OK) {
                    added[nadded++] = i;
                    done++;
                    cJSON_AddStringToObject(o, "outcome", "imported");
                } else {
                    rc = r == BBF_CANCELLED || cancelled(pr) ? BBF_CANCELLED : r;
                    snprintf(msg, sizeof msg, "%s %s: %s (%s)", id, s->items[i].version, rc == BBF_CANCELLED ? "cancelled" : "import refused",
                             e.message[0] ? e.message : bbf_status_name(r));
                    cJSON_AddStringToObject(o, "outcome", rc == BBF_CANCELLED ? "cancelled" : "failed");
                    cJSON_AddStringToObject(o, "status", bbf_status_name(r));
                    cJSON_AddStringToObject(o, "reason", e.message);
                    break;
                }
                acc += s->items[i].archive_bytes + 1;
            }
        }
    }
    if (rc != BBF_OK && nadded) {   /* no partial set: undo this run's additions, newest first (pre-existing versions untouched) */
        cJSON *rb = cJSON_AddArrayToObject(rep, "rolled_back");
        for (k = nadded - 1; k >= 0; k--) {
            bbf_error e;
            char impact[300] = "";
            const bb_prov_item *it = &s->items[added[k]];
            int r;
            memset(&e, 0, sizeof e);
            r = bbf_pkg_remove(pm, it->id, it->version, 0, impact, sizeof impact, &e);
            {   cJSON *x = cJSON_CreateObject();
                cJSON_AddStringToObject(x, "id", it->id);
                cJSON_AddStringToObject(x, "status", bbf_status_name(r));
                if (r != BBF_OK) cJSON_AddStringToObject(x, "reason", e.message);
                cJSON_AddItemToArray(rb, x); }
        }
    }
    if (rc == BBF_OK && pr && pr->report) pr->report(pr->user, 1.0, "prov.stage.done");
    cJSON_AddStringToObject(rep, "result", bbf_status_name(rc));
    cJSON_AddNumberToObject(rep, "imported", rc == BBF_OK ? done : 0);
    if (rc != BBF_OK) cJSON_AddStringToObject(rep, "reason", msg);
    if (report_json) {
        txt = cJSON_PrintUnformatted(rep);
        *report_json = txt ? bbf_strdup(txt) : NULL;
        if (txt) cJSON_free(txt);
    }
    cJSON_Delete(rep);
    cJSON_Delete(pl);
    if (rc != BBF_OK) return fail(err, cap, rc, "%s", msg);
    if (err && cap) err[0] = 0;
    return BBF_OK;
}

/* ------------------------------------------------------------------ status */
char *bb_prov_status_json(bbf_pkgmgr *pm, int deep, char *err, size_t cap) {
    const bb_prov_set *s = bb_prov_current();
    cJSON *o, *arr;
    int i, ess_ready = 1, busy = 0;
    char *txt, *res;
    if (!pm) { fail(err, cap, BBF_E_UNAVAILABLE, "no package manager"); return NULL; }
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "schema", BB_PROV_STATUS_SCHEMA);
    cJSON_AddStringToObject(o, "set", s->name);
    arr = cJSON_AddArrayToObject(o, "items");
    for (i = 0; i < s->n; i++) {
        const bb_prov_item *it = &s->items[i];
        char ver[64];
        const char *state;
        cJSON *x = cJSON_CreateObject();
        int r = reg_state(pm, it, ver, sizeof ver);
        if (r == BBF_E_BUSY) { state = "busy"; busy = 1; }
        else if (r == 2) {
            state = "ready";
            if (deep) {
                bbf_error e;
                memset(&e, 0, sizeof e);
                if (bbf_pkg_verify(pm, it->id, &e) != BBF_OK) { state = "damaged"; cJSON_AddStringToObject(x, "reason", e.message); }
            }
        } else if (r == 1) state = "other_version";
        else state = "missing";
        if (it->essential && strcmp(state, "ready")) ess_ready = 0;
        cJSON_AddStringToObject(x, "id", it->id);
        cJSON_AddStringToObject(x, "version", it->version);
        cJSON_AddStringToObject(x, "group", it->group);
        cJSON_AddBoolToObject(x, "essential", it->essential);
        cJSON_AddStringToObject(x, "state", state);
        if (ver[0]) cJSON_AddStringToObject(x, "active_version", ver);
        cJSON_AddNumberToObject(x, "archive_bytes", (double)it->archive_bytes);
        cJSON_AddNumberToObject(x, "unpacked_bytes", (double)it->unpacked_bytes);
        cJSON_AddItemToArray(arr, x);
    }
    cJSON_AddBoolToObject(o, "deep", deep != 0);
    cJSON_AddBoolToObject(o, "busy", busy);
    cJSON_AddBoolToObject(o, "essentials_ready", ess_ready && !busy);
    txt = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    res = txt ? bbf_strdup(txt) : NULL;
    if (txt) cJSON_free(txt);
    return res;
}

int bb_prov_essentials_ready(bbf_pkgmgr *pm) {
    const bb_prov_set *s = bb_prov_current();
    int i, any = 0;
    if (!pm) return 0;
    for (i = 0; i < s->n; i++) {
        char ver[64];
        int r;
        if (!s->items[i].essential) continue;
        any = 1;
        r = reg_state(pm, &s->items[i], ver, sizeof ver);
        if (r == BBF_E_BUSY) return BBF_E_BUSY;
        if (r != 2) return 0;
    }
    return any;
}

int bb_prov_trust_keys(bbf_pkgmgr *pm, char *err, size_t cap) {
    const bb_prov_set *s = bb_prov_current();
    int i;
    if (!pm) return fail(err, cap, BBF_E_ARG, "no package manager");
    for (i = 0; i < s->n; i++) {
        bbf_error e;
        int t;
        memset(&e, 0, sizeof e);
        t = bbf_pkg_trust_add(pm, s->items[i].key_id, s->items[i].key_pub, s->items[i].key_allow, &e);
        if (t != BBF_OK && t != BBF_E_CONFLICT)
            return fail(err, cap, t, "engineering signer %s refused: %s", s->items[i].key_id, e.message[0] ? e.message : bbf_status_name(t));
    }
    if (err && cap) err[0] = 0;
    return BBF_OK;
}

/* ------------------------------------------------------------------ public anonymous acquisition */
#include "bbf/bbf_net.h"

static int url_of(const char *base, const char *ref, char *out, size_t cap) {
    if (!ref || !*ref) return BBF_E_FORMAT;
    /* absolute: https, or the loopback fixture origin A's URL policy already confines to 127.0.0.1 */
    if (!strncmp(ref, "https://", 8) || !strncmp(ref, "http://127.0.0.1:", 17) || !strncmp(ref, "http://127.0.0.1/", 17)) {
        if (strlen(ref) >= cap) return BBF_E_ARG;
        snprintf(out, cap, "%s", ref);
        return BBF_OK;
    }
    if (strstr(ref, "://") || ref[0] == '/' || ref[0] == '\\' || strstr(ref, "..") || strchr(ref, '\\') || strchr(ref, '?') || strchr(ref, '#'))
        return BBF_E_UNSAFE;
    if (!base || strncmp(base, "https://", 8)) return BBF_E_UNSAFE;
    if (strlen(base) + strlen(ref) + 2 >= cap) return BBF_E_ARG;
    snprintf(out, cap, "%s%s%s", base, base[strlen(base) - 1] == '/' ? "" : "/", ref);
    return BBF_OK;
}

/* the index entry equal to the pin (all five identity fields), else NULL */
static const cJSON *pinned_entry(const cJSON *idx, const bb_prov_item *it) {
    const cJSON *e;
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(idx, "packages")) {
        const cJSON *ab = cJSON_GetObjectItemCaseSensitive(e, "archive_bytes");
        if (js(e, "id") && !strcmp(js(e, "id"), it->id) && js(e, "version") && bbf_version_identical(js(e, "version"), it->version) &&
            js(e, "manifest_sha256") && !strcmp(js(e, "manifest_sha256"), it->manifest_sha256) && js(e, "archive_sha256") &&
            !strcmp(js(e, "archive_sha256"), it->archive_sha256) && cJSON_IsNumber(ab) && (int64_t)ab->valuedouble == it->archive_bytes)
            return e;
    }
    return NULL;
}

char *bb_prov_index_check(const char *index_json, size_t len, char *err, size_t cap) {
    const bb_prov_set *s = bb_prov_current();
    cJSON *idx = index_json ? cJSON_ParseWithLength(index_json, len) : NULL, *o, *pa, *ua;
    const cJSON *e;
    char *txt, *r;
    int i;
    if (!cJSON_IsObject(idx) || !js(idx, "schema") || strcmp(js(idx, "schema"), BB_PROV_INDEX_SCHEMA) ||
        !cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(idx, "packages"))) {
        cJSON_Delete(idx);
        fail(err, cap, BBF_E_FORMAT, "not a %s document", BB_PROV_INDEX_SCHEMA);
        return NULL;
    }
    o = cJSON_CreateObject();
    pa = cJSON_AddArrayToObject(o, "pinned");
    ua = cJSON_AddArrayToObject(o, "unpinned");
    for (i = 0; i < s->n; i++) if (pinned_entry(idx, &s->items[i])) cJSON_AddItemToArray(pa, cJSON_CreateString(s->items[i].id));
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(idx, "packages")) {
        int ok = 0;
        for (i = 0; i < s->n && !ok; i++) ok = pinned_entry(idx, &s->items[i]) == e;
        if (!ok) { char b[200]; snprintf(b, sizeof b, "%s@%s", js(e, "id") ? js(e, "id") : "?", js(e, "version") ? js(e, "version") : "?"); cJSON_AddItemToArray(ua, cJSON_CreateString(b)); }
    }
    cJSON_AddBoolToObject(o, "ok", 1);
    txt = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    cJSON_Delete(idx);
    r = txt ? bbf_strdup(txt) : NULL;
    if (txt) cJSON_free(txt);
    return r;
}

typedef struct dl_pr { const bbf_progress *outer; double base, span; uint64_t total; } dl_pr;
static void dl_progress(void *u, uint64_t done, uint64_t total) {
    dl_pr *d = (dl_pr *)u;
    uint64_t t = d->total ? d->total : total;
    if (d->outer && d->outer->report && t) d->outer->report(d->outer->user, d->base + d->span * ((double)done / (double)t > 1 ? 1 : (double)done / (double)t), "prov.stage.download");
}
static void note_rate(cJSON *rep, const bbf_net_response *rs) {
    if (rs->http_status == 403 || rs->http_status == 429) {
        cJSON *r = cJSON_AddObjectToObject(rep, "rate_limited");
        cJSON_AddNumberToObject(r, "http_status", rs->http_status);
        cJSON_AddNumberToObject(r, "retry_after_s", (double)rs->retry_after_s);
        cJSON_AddNumberToObject(r, "reset_unix", (double)rs->ratelimit_reset_unix);
    }
}
static int net_status(int rc, const bbf_net_response *rs) {
    if (rc == BBF_OK) return BBF_OK;
    if (rs->http_status == 403 || rs->http_status == 429) return BBF_E_BUSY;     /* rate limited: retry later */
    if (rs->http_status == 404) return BBF_E_NOT_FOUND;
    return rc;
}

static int get_small(const char *url, size_t max, volatile int *cancel, char **data, size_t *len, bbf_net_response *rs, bbf_error *e) {
    bbf_net_request rq;
    memset(&rq, 0, sizeof rq); rq.abi = 1; rq.size = (uint32_t)sizeof rq;
    rq.url = url; rq.max_bytes = max; rq.cancel = cancel; rq.total_timeout_ms = 60000;
    memset(rs, 0, sizeof *rs); rs->abi = 1; rs->size = (uint32_t)sizeof *rs; rs->retry_after_s = rs->ratelimit_reset_unix = -1;
    return bbf_net_get(&rq, rs, data, len, e);
}

int bb_prov_fetch(bbf_pkgmgr *pm, const char *index_url, const char *selection, const char *staging, const bbf_progress *pr,
                  char **report_json, char *err, size_t cap) {
    const bb_prov_set *s = bb_prov_current();
    unsigned char want[64];
    char *ib = NULL, base[1024], msg[600] = "", *txt;
    size_t il = 0;
    cJSON *idx = NULL, *rep, *items;
    bbf_net_response rs;
    bbf_error e;
    volatile int never = 0;
    volatile int *cancel = pr && pr->cancel ? pr->cancel : &never;
    int i, rc = BBF_OK;
    uint64_t total = 0, acc = 0;
    if (report_json) *report_json = NULL;
    if (!pm || !staging || !*staging) return fail(err, cap, BBF_E_ARG, "fetch needs a package manager and a staging folder");
    if (s->n > 64) return fail(err, cap, BBF_E_INTERNAL, "set too large");
    if ((rc = select_items(s, selection, want, err, cap)) != BBF_OK) return rc;
    if (!index_url || !*index_url) index_url = BB_PROV_INDEX_URL;
    if (strncmp(index_url, "https://", 8) && strncmp(index_url, "http://127.0.0.1", 16))
        return fail(err, cap, BBF_E_UNSAFE, "the package index must be an https URL");
    rep = cJSON_CreateObject();
    cJSON_AddStringToObject(rep, "schema", "blueberry.provision_fetch.v1");
    cJSON_AddStringToObject(rep, "index_url", index_url);
    items = cJSON_AddArrayToObject(rep, "items");
    memset(&e, 0, sizeof e);
    if (!bbf_net_authorized()) { rc = BBF_E_FORBIDDEN; snprintf(msg, sizeof msg, "no network grant: downloads run only on the user's explicit action"); goto done; }
    rc = net_status(get_small(index_url, BB_PROV_INDEX_MAX, cancel, &ib, &il, &rs, &e), &rs);
    note_rate(rep, &rs);
    if (rc != BBF_OK) { snprintf(msg, sizeof msg, "package index unavailable (%s, HTTP %d): %s", bbf_status_name(rc), rs.http_status, e.message); goto done; }
    idx = cJSON_ParseWithLength(ib, il);
    if (!cJSON_IsObject(idx) || !js(idx, "schema") || strcmp(js(idx, "schema"), BB_PROV_INDEX_SCHEMA)) {
        rc = BBF_E_FORMAT; snprintf(msg, sizeof msg, "the package index is not a %s document", BB_PROV_INDEX_SCHEMA); goto done;
    }
    if (js(idx, "base_url")) snprintf(base, sizeof base, "%s", js(idx, "base_url"));
    else { const char *sl = strrchr(index_url, '/'); size_t n = sl ? (size_t)(sl - index_url) : 0; if (n >= sizeof base) n = sizeof base - 1; memcpy(base, index_url, n); base[n] = 0; }
    for (i = 0; i < s->n; i++) if (want[i]) total += (uint64_t)s->items[i].archive_bytes + 8192;
    if ((rc = bbf_mkdirs(staging)) != BBF_OK) { snprintf(msg, sizeof msg, "cannot create the download folder"); goto done; }
    {   /* disk preflight on the download volume: archives + unpacked payloads + margin (the store shares the volume) */
        uint64_t fb = 0, need = BB_PROV_MARGIN_BYTES;
        for (i = 0; i < s->n; i++) if (want[i]) need += (uint64_t)(s->items[i].archive_bytes + s->items[i].unpacked_bytes);
        if (bbf_disk_free_bytes(staging, &fb) == BBF_OK && fb < need) {
            rc = BBF_E_DISK_FULL;
            snprintf(msg, sizeof msg, "not enough free space: %llu bytes needed, %llu available", (unsigned long long)need, (unsigned long long)fb);
            goto done;
        }
    }
    for (i = 0; i < s->n && rc == BBF_OK; i++) {
        const bb_prov_item *it = &s->items[i];
        const cJSON *en;
        cJSON *x;
        char ver[64], dir[PMAX], name[300], p[PMAX], url[2048], h[65];
        uint64_t n = 0;
        chk c;
        if (!want[i]) continue;
        x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "id", it->id);
        cJSON_AddStringToObject(x, "version", it->version);
        cJSON_AddItemToArray(items, x);
        if (reg_state(pm, it, ver, sizeof ver) == 2) { cJSON_AddStringToObject(x, "outcome", "installed"); acc += (uint64_t)it->archive_bytes + 8192; continue; }
        snprintf(name, sizeof name, "%s-%s", it->id, it->version);
        pj(dir, sizeof dir, staging, name);
        if (!check_item(s, it, dir, 1, &c)) { cJSON_AddStringToObject(x, "outcome", "present"); acc += (uint64_t)it->archive_bytes + 8192; continue; }
        if (*cancel) { rc = BBF_CANCELLED; snprintf(msg, sizeof msg, "cancelled"); cJSON_AddStringToObject(x, "outcome", "cancelled"); break; }
        if (!(en = pinned_entry(idx, it))) {
            rc = BBF_E_NOT_FOUND;
            snprintf(msg, sizeof msg, "%s %s is not published under its accepted identity", it->id, it->version);
            cJSON_AddStringToObject(x, "outcome", "unpublished");
            break;
        }
        bbf_mkdirs(dir);
        {   /* manifest: kept only when it is the pinned identity */
            char *mb = NULL, *sb = NULL; size_t ml = 0, sl = 0;
            if ((rc = url_of(base, js(en, "manifest"), url, sizeof url)) != BBF_OK) { snprintf(msg, sizeof msg, "%s: manifest URL rejected", it->id); break; }
            rc = net_status(get_small(url, 1024 * 1024, cancel, &mb, &ml, &rs, &e), &rs);
            note_rate(rep, &rs);
            if (rc != BBF_OK) { snprintf(msg, sizeof msg, "%s manifest: %s (HTTP %d) %s", it->id, bbf_status_name(rc), rs.http_status, e.message); bbf_free(mb); break; }
            bbf_sha256_hex(mb, ml, h);
            if (strcmp(h, it->manifest_sha256)) { rc = BBF_E_VERIFY; snprintf(msg, sizeof msg, "%s: downloaded manifest is not the accepted identity (tampered or wrong version): discarded", it->id); bbf_free(mb); break; }
            if ((rc = url_of(base, js(en, "signature"), url, sizeof url)) != BBF_OK) { snprintf(msg, sizeof msg, "%s: signature URL rejected", it->id); bbf_free(mb); break; }
            rc = net_status(get_small(url, 16384, cancel, &sb, &sl, &rs, &e), &rs);
            note_rate(rep, &rs);
            if (rc != BBF_OK) { snprintf(msg, sizeof msg, "%s signature: %s (HTTP %d) %s", it->id, bbf_status_name(rc), rs.http_status, e.message); bbf_free(mb); bbf_free(sb); break; }
            snprintf(name, sizeof name, "%s-%s.manifest.json", it->id, it->version);
            pj(p, sizeof p, dir, name);
            if (bbf_write_file_atomic(p, mb, ml) != BBF_OK) rc = BBF_E_IO;
            { char sp[PMAX + 8]; snprintf(sp, sizeof sp, "%s.sig", p); if (rc == BBF_OK && bbf_write_file_atomic(sp, sb, sl) != BBF_OK) rc = BBF_E_IO; }
            bbf_free(mb); bbf_free(sb);
            if (rc != BBF_OK) { snprintf(msg, sizeof msg, "%s: cannot write to the download folder", it->id); break; }
        }
        {   /* archive: exact signed size, resumable, SHA-256 against the pin, then renamed into place */
            bbf_net_request rq; dl_pr d; char part[PMAX + 8], an[300];
            const char *aurl = js(en, "archive"), *b;
            if ((rc = url_of(base, aurl, url, sizeof url)) != BBF_OK) { snprintf(msg, sizeof msg, "%s: archive URL rejected", it->id); break; }
            b = strrchr(url, '/');
            snprintf(an, sizeof an, "%s", b ? b + 1 : url);
            if (!bbf_path_component_safe(an)) { rc = BBF_E_UNSAFE; snprintf(msg, sizeof msg, "%s: archive name rejected", it->id); break; }
            pj(p, sizeof p, dir, an);
            snprintf(part, sizeof part, "%s.part", p);
            memset(&rq, 0, sizeof rq); rq.abi = 1; rq.size = (uint32_t)sizeof rq;
            rq.url = url; rq.max_bytes = (uint64_t)it->archive_bytes; rq.cancel = cancel;
            rq.total_timeout_ms = (uint32_t)(60000u + (uint64_t)it->archive_bytes / 32u);
            d.outer = pr; d.total = (uint64_t)it->archive_bytes; d.base = total ? (double)acc / (double)total : 0;
            d.span = total ? (double)it->archive_bytes / (double)total : 0;
            rq.progress = dl_progress; rq.progress_user = &d;
            memset(&rs, 0, sizeof rs); rs.abi = 1; rs.size = (uint32_t)sizeof rs; rs.retry_after_s = rs.ratelimit_reset_unix = -1;
            rc = bbf_net_download(&rq, part, bbf_exists(part), &rs, &e);
            note_rate(rep, &rs);
            if (*cancel) rc = BBF_CANCELLED;
            rc = rc == BBF_CANCELLED ? rc : net_status(rc, &rs);
            if (rc != BBF_OK) {
                snprintf(msg, sizeof msg, "%s archive: %s (HTTP %d) %s%s", it->id, bbf_status_name(rc), rs.http_status, e.message,
                         rc == BBF_CANCELLED || rc == BBF_E_INTERRUPTED ? " (partial download kept: retry resumes)" : "");
                cJSON_AddStringToObject(x, "outcome", rc == BBF_CANCELLED ? "cancelled" : "failed");
                break;
            }
            if (bbf_sha256_file(part, h, &n) != BBF_OK || (int64_t)n != it->archive_bytes || strcmp(h, it->archive_sha256)) {
                bbf_remove(part);
                rc = BBF_E_VERIFY;
                snprintf(msg, sizeof msg, "%s: downloaded archive is not the accepted identity (tampered or truncated): discarded", it->id);
                cJSON_AddStringToObject(x, "outcome", "failed");
                break;
            }
            if (bbf_rename(part, p) != BBF_OK) { rc = BBF_E_IO; snprintf(msg, sizeof msg, "%s: cannot finish the download", it->id); break; }
        }
        if (check_item(s, it, dir, 0, &c)) { rc = BBF_E_VERIFY; snprintf(msg, sizeof msg, "%s: %s", it->id, c.why); cJSON_AddStringToObject(x, "outcome", "failed"); break; }
        cJSON_AddStringToObject(x, "outcome", "downloaded");
        acc += (uint64_t)it->archive_bytes + 8192;
    }
done:
    cJSON_AddStringToObject(rep, "result", bbf_status_name(rc));
    if (rc != BBF_OK) cJSON_AddStringToObject(rep, "reason", msg);
    if (report_json) { txt = cJSON_PrintUnformatted(rep); *report_json = txt ? bbf_strdup(txt) : NULL; if (txt) cJSON_free(txt); }
    cJSON_Delete(rep);
    cJSON_Delete(idx);
    bbf_free(ib);
    if (rc != BBF_OK) return fail(err, cap, rc, "%s", msg);
    if (err && cap) err[0] = 0;
    return BBF_OK;
}

/* ------------------------------------------------------------------ data roots for in-app jobs */
static char g_pkg_root[1024], g_tmp_root[1024];
void bb_prov_set_roots(const char *packages_root, const char *temp_root) {
    snprintf(g_pkg_root, sizeof g_pkg_root, "%s", packages_root ? packages_root : "");
    snprintf(g_tmp_root, sizeof g_tmp_root, "%s", temp_root ? temp_root : "");
}
int bb_prov_roots(char *packages_root, size_t pcap, char *temp_root, size_t tcap) {
    bbf_paths p;
    bbf_error e;
    int rc;
    if (g_pkg_root[0] && g_tmp_root[0]) {
        snprintf(packages_root, pcap, "%s", g_pkg_root);
        snprintf(temp_root, tcap, "%s", g_tmp_root);
        return BBF_OK;
    }
    memset(&e, 0, sizeof e);
    if ((rc = bbf_paths_resolve(&p, NULL, &e)) != BBF_OK) return rc;
    snprintf(packages_root, pcap, "%s", bbf_root(&p, BBF_ROOT_PACKAGES));
    snprintf(temp_root, tcap, "%s", bbf_root(&p, BBF_ROOT_TEMP));
    return BBF_OK;
}
