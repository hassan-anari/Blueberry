/* Media's transcript_ref reader, verifier and reassembly (PH06-MA-I03, shared transcript contract candidate of PR #115).
 *
 * Normative input: docs/development/phase03/contracts/transcript-1.0/TRANSCRIPT_REF.md (rules R0a..R14 in normative precedence, §4 reassembly),
 * reference model tools/contracts/transcript_ref.py, shared fixtures contracts/v1/fixtures/transcript/, schema
 * contracts/v1/schemas/native/subtitle_project.v1.json $defs/TranscriptRef (embedded unchanged in bbf_core; this file
 * declares no second schema). Every digest is SHA-256 of the RFC 8785 (JCS) text produced by the core canonicaliser
 * (src/core/bbf_jcs.c, bbf_jcs_sha256 / bbf_jcs_text) over the strict reader's values (src/net/bbf_json.h); no
 * cJSON_PrintUnformatted digest is ever produced or accepted here.
 *
 * The verifier reads exact stored revisions through a reader callback, so the same code runs over the shared store.json
 * rows (conformance) and over the real workspace store (bb_ma_rev_read_store: bbf_entity_history_json for the stored
 * row digest of (document_id, rev), then the exact read bbf_entity_revision_get_json). */
#include "bb_media.h"
#include "bbf_jcs.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_revision.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_contract.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TREF_MAX_DEPTH 64

/* ------------------------------------------------------------------ small helpers */
typedef struct sbuf { char *p; size_t n, cap; int bad; } sbuf;
static void sb_put(sbuf *b, const char *s, size_t n) {
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        char *q;
        while (c < b->n + n + 1) c *= 2;
        if (!(q = (char *)realloc(b->p, c))) { b->bad = 1; return; }
        b->p = q; b->cap = c;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void sb_str(sbuf *b, const char *s) { sb_put(b, s, strlen(s)); }

static int streq(const char *a, const char *b) { return a && b && !strcmp(a, b); }

/* numeric value of a JSON number (integer literals exactly; others via strtod) */
static int num_i64(const bj_val *v, int64_t *out) {
    char tmp[64];
    if (!v || v->type != BJ_NUM) return 0;
    if (bj_int(v, out)) return 1;
    if (v->rawlen >= sizeof tmp) return 0;
    memcpy(tmp, v->raw, v->rawlen); tmp[v->rawlen] = 0;
    *out = (int64_t)strtod(tmp, NULL);
    return 1;
}
static int num_is_one(const bj_val *v) {   /* Python `== 1` on a JSON number (1, 1.0, 1e0) */
    char tmp[64];
    if (!v || v->type != BJ_NUM || v->rawlen >= sizeof tmp) return 0;
    memcpy(tmp, v->raw, v->rawlen); tmp[v->rawlen] = 0;
    return strtod(tmp, NULL) == 1.0;
}

/* canonical text of a possibly-absent value; absent == null (Python canonical(d.get(k))) */
static char *canon_or_null(const bj_val *v) {
    char *c = v ? bbf_jcs_text(v) : NULL;
    if (!v) { c = (char *)bbf_alloc(5); if (c) memcpy(c, "null", 5); }
    return c;
}
static int canon_eq(const bj_val *a, const bj_val *b) {
    char *x = canon_or_null(a), *y = canon_or_null(b);
    int eq = x && y && !strcmp(x, y);
    bbf_free(x); bbf_free(y);
    return eq;
}

/* string set (open addressing), for id uniqueness across the set */
typedef struct sset { const char **k; size_t cap, n; } sset;
static uint64_t fnv(const char *s) { uint64_t h = 1469598103934665603ull; while (*s) { h ^= (unsigned char)*s++; h *= 1099511628211ull; } return h; }
static int sset_grow(sset *s) {
    size_t nc = s->cap ? s->cap * 2 : 256, i;
    const char **nk = (const char **)calloc(nc, sizeof *nk);
    if (!nk) return 0;
    for (i = 0; i < s->cap; i++) if (s->k[i]) { size_t j = (size_t)(fnv(s->k[i]) & (nc - 1)); while (nk[j]) j = (j + 1) & (nc - 1); nk[j] = s->k[i]; }
    free(s->k); s->k = nk; s->cap = nc;
    return 1;
}
static int sset_has(const sset *s, const char *key) {
    size_t j;
    if (!s->cap) return 0;
    for (j = (size_t)(fnv(key) & (s->cap - 1)); s->k[j]; j = (j + 1) & (s->cap - 1)) if (!strcmp(s->k[j], key)) return 1;
    return 0;
}
static int sset_add(sset *s, const char *key) {   /* key borrowed; 0 on OOM */
    size_t j;
    if ((s->n + 1) * 2 > s->cap && !sset_grow(s)) return 0;
    for (j = (size_t)(fnv(key) & (s->cap - 1)); s->k[j]; j = (j + 1) & (s->cap - 1)) if (!strcmp(s->k[j], key)) return 1;
    s->k[j] = key; s->n++;
    return 1;
}
static void sset_free(sset *s) { free(s->k); memset(s, 0, sizeof *s); }

/* ------------------------------------------------------------------ producer digests */
int bb_ma_data_digests(const char *data_json, char rev_sha[65], char body_sha[65], size_t *jcs_len, bbf_error *err) {
    bj_doc *d;
    char *t;
    int rc;
    if (rev_sha) rev_sha[0] = 0;
    if (body_sha) body_sha[0] = 0;
    if (jcs_len) *jcs_len = 0;
    if (!data_json) return bbf_err(err, BBF_E_ARG, "media", "digests");
    if (!(d = bj_parse(data_json, strlen(data_json), TREF_MAX_DEPTH, err))) return err && err->code ? err->code : BBF_E_FORMAT;
    t = bbf_jcs_text(bj_root(d));
    if (!t) { bj_free(d); return bbf_err(err, BBF_E_FORMAT, "media", "document data has no canonical form"); }
    if (rev_sha) bbf_sha256_hex(t, strlen(t), rev_sha);
    if (jcs_len) *jcs_len = strlen(t);
    bbf_free(t);
    rc = body_sha ? bbf_jcs_sha256(bj_get(bj_root(d), "body"), body_sha) : BBF_OK;
    bj_free(d);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "media", "transcript body has no canonical form");
}
int bb_ma_jcs_sha256_text(const char *json, char out[65], bbf_error *err) {
    bj_doc *d;
    int rc;
    out[0] = 0;
    if (!json) return bbf_err(err, BBF_E_ARG, "media", "jcs");
    if (!(d = bj_parse(json, strlen(json), TREF_MAX_DEPTH, err))) return err && err->code ? err->code : BBF_E_FORMAT;
    rc = bbf_jcs_sha256(bj_root(d), out);
    bj_free(d);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "media", "no canonical form");
}

char *bb_ma_jcs_text(const char *json, bbf_error *err) {
    bj_doc *d;
    char *t;
    if (!json) { bbf_err(err, BBF_E_ARG, "media", "jcs"); return NULL; }
    if (!(d = bj_parse(json, strlen(json), TREF_MAX_DEPTH, err))) return NULL;
    t = bbf_jcs_text(bj_root(d));
    bj_free(d);
    if (!t) bbf_err(err, BBF_E_FORMAT, "media", "no canonical form");
    return t;
}

/* ------------------------------------------------------------------ the real store's exact-revision reader */
int bb_ma_rev_read_store(void *ctx, const char *document_id, int64_t rev, char **out_data, char out_sha[65], bbf_error *err) {
    const bb_ma_store_ctx *c = (const bb_ma_store_ctx *)ctx;
    bbf_error e;
    char *h, *one;
    bj_doc *hd, *od;
    const bj_val *r, *data;
    int found = 0, rc;
    bbf_rev_ref ref;
    *out_data = NULL;
    out_sha[0] = 0;
    if (!c || !c->s || !c->sc || !document_id) return bbf_err(err, BBF_E_ARG, "media", "reader");
    if (!bj_is_uuid(document_id)) return bbf_err(err, BBF_E_NOT_FOUND, "media", "no stored revision for an invalid document id");
    memset(&e, 0, sizeof e);
    if (!(h = bbf_entity_history_json(c->s, c->sc, "document", document_id, &e))) {
        /* absent here (never written, rolled back, other brand/workspace): the exact revision is not stored */
        if (e.code == BBF_E_DB || e.code == BBF_E_INTERNAL || e.code == BBF_E_IO) return bbf_err(err, e.code, "media", "history %s: %s", document_id, e.message);
        return bbf_err(err, BBF_E_NOT_FOUND, "media", "document %s rev %lld is not stored (history: %d %s)", document_id, (long long)rev, e.code, e.message);
    }
    hd = bj_parse(h, strlen(h), TREF_MAX_DEPTH, &e);   /* values point into h: h lives until hd is freed */
    if (!hd) { bbf_free(h); return bbf_err(err, BBF_E_DB, "media", "history of %s unreadable", document_id); }
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, BBF_STORAGE_SYNC_ABI);
    for (r = bj_root(hd)->child; r; r = r->next) {
        int64_t rv = 0;
        if (!bj_int(bj_get(r, "rev"), &rv) || rv != rev) continue;
        if (bj_is(bj_get(r, "deleted"), BJ_TRUE) || bj_is(bj_get(r, "payload_purged"), BJ_TRUE)) continue;   /* no payload */
        if (!bj_str(bj_get(r, "sha256")) || strlen(bj_str(bj_get(r, "sha256"))) != 64) continue;
        bbf_strlcpy(ref.sha256, bj_str(bj_get(r, "sha256")), sizeof ref.sha256);
        ref.rev = rv;
        found = 1;
        break;
    }
    bj_free(hd);
    bbf_free(h);
    if (!found) return bbf_err(err, BBF_E_NOT_FOUND, "media", "document %s rev %lld is not stored", document_id, (long long)rev);
    memset(&e, 0, sizeof e);
    if (!(one = bbf_entity_revision_get_json(c->s, c->sc, "document", document_id, &ref, &e))) {
        rc = e.code ? e.code : BBF_E_DB;
        if (rc == BBF_E_VERIFY) return bbf_err(err, BBF_E_VERIFY, "media", "stored revision %s/%lld no longer hashes to its digest", document_id, (long long)rev);
        if (rc == BBF_E_NOT_FOUND) return bbf_err(err, BBF_E_NOT_FOUND, "media", "document %s rev %lld is not stored (exact read: %s)", document_id, (long long)rev, e.message);
        return bbf_err(err, rc, "media", "exact read %s/%lld: %s", document_id, (long long)rev, e.message);
    }
    od = bj_parse(one, strlen(one), TREF_MAX_DEPTH, &e);
    data = od ? bj_get(bj_root(od), "data") : NULL;
    if (!od || !bj_is(data, BJ_OBJ)) {
        if (od) bj_free(od);
        bbf_free(one);
        return bbf_err(err, BBF_E_NOT_FOUND, "media", "document %s rev %lld has no payload", document_id, (long long)rev);
    }
    *out_data = (char *)bbf_alloc(data->rawlen + 1);
    if (*out_data) { memcpy(*out_data, data->raw, data->rawlen); (*out_data)[data->rawlen] = 0; }
    bbf_strlcpy(out_sha, ref.sha256, 65);
    bj_free(od);
    bbf_free(one);
    return *out_data ? BBF_OK : bbf_err(err, BBF_E_INTERNAL, "media", "oom");
}

void bb_ma_set_list_free(char **ids, int n) { int i; if (!ids) return; for (i = 0; i < n; i++) bbf_free(ids[i]); free(ids); }
/* R14 over the real store: every document of the scope (deleted included). A head at rev 1 is that revision's data; any
 * other head is read at its exact revision 1. Kept: doc_kind transcript, schema transcript.v1, data.content_id and
 * body.transcript_id equal to the ref's. */
int bb_ma_set_list_store(void *ctx, const char *content_id, const char *transcript_id, char ***out_ids, int *out_n, bbf_error *err) {
    const bb_ma_store_ctx *c = (const bb_ma_store_ctx *)ctx;
    bbf_error e;
    char *lj, **ids = NULL;
    bj_doc *ld;
    const bj_val *h;
    int n = 0, cap = 0, rc = BBF_OK;
    *out_ids = NULL; *out_n = 0;
    if (!c || !c->s || !c->sc) return bbf_err(err, BBF_E_ARG, "media", "set lister");
    memset(&e, 0, sizeof e);
    if (!(lj = bbf_entity_list_json(c->s, c->sc, "document", 1, &e))) return bbf_err(err, e.code ? e.code : BBF_E_DB, "media", "document list: %s", e.message);
    if (!(ld = bj_parse(lj, strlen(lj), TREF_MAX_DEPTH, &e))) { bbf_free(lj); return bbf_err(err, BBF_E_DB, "media", "document list unreadable"); }
    for (h = bj_root(ld)->child; h && rc == BBF_OK; h = h->next) {
        const char *id = bj_str(bj_get(h, "id"));
        const bj_val *data = bj_get(h, "data"), *body;
        int64_t hr = 0;
        char *t = NULL, sha[65];
        bj_doc *td = NULL;
        if (!id) continue;
        if (!bj_int(bj_get(h, "rev"), &hr) || hr != 1) {
            memset(&e, 0, sizeof e);
            if (bb_ma_rev_read_store(ctx, id, 1, &t, sha, &e) != BBF_OK || !t) { bbf_free(t); continue; }   /* no readable rev 1 */
            if (!(td = bj_parse(t, strlen(t), TREF_MAX_DEPTH, &e))) { bbf_free(t); continue; }
            data = bj_root(td);
        }
        body = bj_get(data, "body");
        if (streq(bj_str(bj_get(data, "doc_kind")), "transcript") && streq(bj_str(bj_get(data, "schema")), "blueberry.transcript.v1") &&
            streq(bj_str(bj_get(data, "content_id")), content_id) && body && body->type == BJ_OBJ && streq(bj_str(bj_get(body, "transcript_id")), transcript_id)) {
            if (n == cap) {
                char **q = (char **)realloc(ids, (size_t)(cap = cap ? cap * 2 : 16) * sizeof *ids);
                if (!q) rc = bbf_err(err, BBF_E_INTERNAL, "media", "oom");
                else ids = q;
            }
            if (rc == BBF_OK && !(ids[n++] = bbf_strdup(id))) rc = bbf_err(err, BBF_E_INTERNAL, "media", "oom");
        }
        if (td) bj_free(td);
        bbf_free(t);
    }
    bj_free(ld);
    bbf_free(lj);
    if (rc != BBF_OK) { bb_ma_set_list_free(ids, n); return rc; }
    *out_ids = ids; *out_n = n;
    return BBF_OK;
}

/* ------------------------------------------------------------------ verification (normative order R0a..R14) */
static const char *const SAME[] = { "transcript_id", "content_id", "language", "direction", "engine", "low_confidence_threshold", "created_at" };
static const char *const SAME_SOURCE[] = { "asset_id", "asset_sha256", "audio_stream" };

static int refuse_r(bb_ma_tref_result *out, bbf_error *err, int status, const char *rule, const char *reason, const char *fmt, int i) {
    bbf_strlcpy(out->reason, reason, sizeof out->reason);
    bbf_strlcpy(out->rule, rule ? rule : "", sizeof out->rule);
    if (i >= 0) bbf_err(err, status, "media", "transcript_ref refused (%s): %s %d", reason, fmt, i);
    else bbf_err(err, status, "media", "transcript_ref refused (%s): %s", reason, fmt);
    return status;
}

#define refuse(o, e, st, rule, rs, f, i) refuse_r(o, e, st, rule, rs, f, i)
void bb_ma_tref_result_free(bb_ma_tref_result *r) { if (r) { bbf_free(r->reassembled); r->reassembled = NULL; } }

static void emit_range(sbuf *b, const bj_val *r0, const bj_val *rn) {
    if (!r0 || r0->type != BJ_OBJ || !rn || rn->type != BJ_OBJ || !bj_get(r0, "start_us") || !bj_get(rn, "end_us")) { sb_str(b, "null"); return; }
    sb_str(b, "{\"start_us\":");
    sb_put(b, bj_get(r0, "start_us")->raw, bj_get(r0, "start_us")->rawlen);
    sb_str(b, ",\"end_us\":");
    sb_put(b, bj_get(rn, "end_us")->raw, bj_get(rn, "end_us")->rawlen);
    sb_str(b, "}");
}
/* builds the reassembled transcript (§4) from the verified part bodies as JSON text (member order of part 0): part 0's
 * members, segments and words concatenated in part order, source.range_us = null when part 0's ref range is null (single
 * part), else {parts[0].start_us, parts[last].end_us} */
static char *reassemble_text(const bj_val *const *bodies, int n, const bj_val *r0, const bj_val *rn) {
    sbuf b;
    const bj_val *m;
    int first = 1, k;
    memset(&b, 0, sizeof b);
    sb_str(&b, "{");
    for (m = bodies[0]->child; m; m = m->next) {
        if (!first) sb_str(&b, ",");
        first = 0;
        if (m->key && (!strcmp(m->key, "segments") || !strcmp(m->key, "words"))) {
            int f2 = 1;
            const bj_val *x, *arr;
            sb_put(&b, m->member_raw, m->member_rawlen - m->rawlen);   /* "name": */
            sb_str(&b, "[");
            for (k = 0; k < n; k++)
                for (arr = bj_get(bodies[k], m->key), x = arr ? arr->child : NULL; x; x = x->next) {
                    if (!f2) sb_str(&b, ",");
                    f2 = 0;
                    sb_put(&b, x->raw, x->rawlen);
                }
            sb_str(&b, "]");
        } else if (m->key && !strcmp(m->key, "source") && m->type == BJ_OBJ) {
            const bj_val *s;
            int f2 = 1, had = 0;
            sb_put(&b, m->member_raw, m->member_rawlen - m->rawlen);
            sb_str(&b, "{");
            for (s = m->child; s; s = s->next) {
                if (!f2) sb_str(&b, ",");
                f2 = 0;
                if (s->key && !strcmp(s->key, "range_us")) { sb_str(&b, "\"range_us\":"); emit_range(&b, r0, rn); had = 1; }
                else sb_put(&b, s->member_raw, s->member_rawlen);
            }
            if (!had) { if (!f2) sb_str(&b, ","); sb_str(&b, "\"range_us\":"); emit_range(&b, r0, rn); }
            sb_str(&b, "}");
        } else {
            sb_put(&b, m->member_raw, m->member_rawlen);
        }
    }
    sb_str(&b, "}");
    if (b.bad) { free(b.p); return NULL; }
    return b.p;
}

/* R0c: commitment is exactly {scope, extent_us, part_count}; scope known; part_count integer 1..64; extent null or
 * {start_us, end_us} integers 0 <= start < end; a whole_source extent starts at 0 */
static int range_ok(const bj_val *r, int64_t *a, int64_t *b) {
    const bj_val *m;
    int n = 0, hs = 0, he = 0;
    if (!r || r->type != BJ_OBJ) return 0;
    for (m = r->child; m; m = m->next) {
        n++;
        if (streq(m->key, "start_us")) hs++;
        else if (streq(m->key, "end_us")) he++;
    }
    if (n != 2 || hs != 1 || he != 1) return 0;
    if (!bj_int(bj_get(r, "start_us"), a) || !bj_int(bj_get(r, "end_us"), b)) return 0;
    return 0 <= *a && *a < *b;
}
static int commitment_ok(const bj_val *c, int *whole, int64_t *pc, int *ext_null, int64_t *es, int64_t *ee) {
    const bj_val *m, *sc, *ex;
    int n = 0, k1 = 0, k2 = 0, k3 = 0;
    if (!c || c->type != BJ_OBJ) return 0;
    for (m = c->child; m; m = m->next) {
        n++;
        if (streq(m->key, "scope")) k1++;
        else if (streq(m->key, "extent_us")) k2++;
        else if (streq(m->key, "part_count")) k3++;
    }
    if (n != 3 || k1 != 1 || k2 != 1 || k3 != 1) return 0;
    sc = bj_get(c, "scope");
    if (!bj_str(sc) || (!streq(bj_str(sc), "whole_source") && !streq(bj_str(sc), "requested_range"))) return 0;
    *whole = streq(bj_str(sc), "whole_source");
    if (!bj_int(bj_get(c, "part_count"), pc) || *pc < 1 || *pc > BB_MA_MAX_PARTS) return 0;
    ex = bj_get(c, "extent_us");
    *ext_null = ex->type == BJ_NULL;
    if (*ext_null) return 1;
    if (!range_ok(ex, es, ee)) return 0;
    return !*whole || *es == 0;
}

int bb_ma_tref_verify(const char *ref_json, const char *project_content_id, bb_ma_rev_read_fn rd, bb_ma_set_list_fn ls, void *ctx,
                      int want_text, bb_ma_tref_result *out, bbf_error *err) {
    int c_whole = 0, c_ext_null = 0;
    int64_t c_count = 0, c_es = 0, c_ee = 0;
    bj_doc *rdoc = NULL, *pdoc[BB_MA_MAX_PARTS];
    char *ptext[BB_MA_MAX_PARTS];
    const bj_val *ref, *parts, *p, *bodies[BB_MA_MAX_PARTS], *pref[BB_MA_MAX_PARTS];
    const char *ref_cid, *ref_tid;
    int n = 0, i, k, rc = BBF_OK;
    sset seen_s, seen_w;
    memset(out, 0, sizeof *out);
    memset(pdoc, 0, sizeof pdoc);
    memset(ptext, 0, sizeof ptext);
    memset(&seen_s, 0, sizeof seen_s);
    memset(&seen_w, 0, sizeof seen_w);
    out->start_us = out->end_us = -1;
    if (!ref_json || !rd || !ls) return refuse(out, err, BBF_E_ARG, "", "argument", "NULL", -1);
    if (!(rdoc = bj_parse(ref_json, strlen(ref_json), TREF_MAX_DEPTH, err))) return refuse(out, err, BBF_E_FORMAT, "", "malformed", "not JSON", -1);
    ref = bj_root(rdoc);
    parts = bj_get(ref, "parts");
    ref_cid = bj_str(bj_get(ref, "content_id"));
    ref_tid = bj_str(bj_get(ref, "transcript_id"));
    /* R0 */
    if (!streq(bj_str(bj_get(ref, "digest_basis")), BB_MA_DIGEST_BASIS)) { rc = refuse(out, err, BBF_E_FORMAT, "R0a", "digest_basis", "digest_basis is not sha256-jcs-rfc8785", -1); goto done; }
    if (bj_is(parts, BJ_ARR)) for (p = parts->child; p; p = p->next) n++;
    if (!bj_is(parts, BJ_ARR) || n < 1 || n > BB_MA_MAX_PARTS) { rc = refuse(out, err, BBF_E_FORMAT, "R0b", "part_count", "parts must hold 1..64 references", -1); goto done; }
    if (!commitment_ok(bj_get(ref, "commitment"), &c_whole, &c_count, &c_ext_null, &c_es, &c_ee)) {
        rc = refuse(out, err, BBF_E_FORMAT, "R0c", "commitment", "commitment is not {scope, extent_us, part_count} as the contract defines", -1); goto done; }
    if (project_content_id && !streq(ref_cid, project_content_id)) { rc = refuse(out, err, BBF_E_VERIFY, "R0d", "cross_content", "transcript_ref.content_id != project content_id", -1); goto done; }
    for (i = 0, p = parts->child; p; p = p->next, i++) pref[i] = p;
    /* R1 */
    for (i = 0; i < n; i++)
        for (k = 0; k < i; k++) {
            const char *a = bj_str(bj_get(pref[i], "document_id")), *b = bj_str(bj_get(pref[k], "document_id"));
            if (streq(a ? a : "", b ? b : "")) { rc = refuse(out, err, BBF_E_VERIFY, "R1", "duplicate_part", "document referenced twice: part", i); goto done; }
        }
    for (i = 0; i < n; i++) {
        const bj_val *pp = pref[i], *data, *body, *src, *b0src;
        const char *docid = bj_str(bj_get(pp, "document_id"));
        char stored[65] = "", actual[65] = "", bsha[65] = "", *ctext;
        bbf_error e;
        size_t clen;
        /* R2 */
        if (!num_is_one(bj_get(pp, "rev"))) { rc = refuse(out, err, BBF_E_VERIFY, "R2", "transcript_mutated", "rev != 1 in part", i); goto done; }
        /* R3 */
        memset(&e, 0, sizeof e);
        rc = rd(ctx, docid ? docid : "", 1, &ptext[i], stored, &e);
        if (rc == BBF_E_NOT_FOUND) { rc = refuse(out, err, BBF_E_NOT_FOUND, "R3", "missing_part", "exact stored revision absent: part", i); goto done; }
        if (rc == BBF_E_VERIFY) { rc = refuse(out, err, BBF_E_VERIFY, "R4", "revision_tampered", "stored row digest != SHA-256(JCS(data)): part", i); goto done; }
        if (rc != BBF_OK || !ptext[i]) { bbf_strlcpy(out->reason, "read_error", sizeof out->reason); rc = bbf_err(err, rc ? rc : BBF_E_DB, "media", "transcript part %d unreadable: %s", i, e.message); goto done; }
        if (!(pdoc[i] = bj_parse(ptext[i], strlen(ptext[i]), TREF_MAX_DEPTH, &e))) { rc = refuse(out, err, BBF_E_VERIFY, "R4", "revision_tampered", "stored data is not JSON: part", i); goto done; }
        data = bj_root(pdoc[i]);
        /* R4 */
        if (!(ctext = bbf_jcs_text(data))) { rc = refuse(out, err, BBF_E_VERIFY, "R4", "revision_tampered", "stored data has no canonical form: part", i); goto done; }
        clen = strlen(ctext);
        bbf_sha256_hex(ctext, clen, actual);
        bbf_free(ctext);
        if (strcmp(stored, actual)) { rc = refuse(out, err, BBF_E_VERIFY, "R4", "revision_tampered", "stored row digest != SHA-256(JCS(data)): part", i); goto done; }
        if (!streq(bj_str(bj_get(pp, "revision_sha256")), actual)) { rc = refuse(out, err, BBF_E_VERIFY, "R4", "revision_digest", "revision_sha256 != stored revision digest: part", i); goto done; }
        /* R5 */
        if (!streq(bj_str(bj_get(data, "doc_kind")), "transcript") || !streq(bj_str(bj_get(data, "schema")), "blueberry.transcript.v1")) {
            rc = refuse(out, err, BBF_E_VERIFY, "R5", "not_a_transcript", "doc_kind/schema: part", i); goto done; }
        /* R6 (Python: data.get("body") or {}) */
        body = bj_get(data, "body");
        {   int falsy = !body || body->type == BJ_NULL || body->type == BJ_FALSE || ((body->type == BJ_OBJ || body->type == BJ_ARR) && !body->child) ||
                        (body->type == BJ_STR && body->n == 0) || (body->type == BJ_NUM && strtod(body->raw, NULL) == 0.0);
            if (!falsy) { if (bbf_jcs_sha256(body, bsha) != BBF_OK) bsha[0] = 0; }
            else bbf_sha256_hex("{}", 2, bsha); }
        if (!streq(bj_str(bj_get(pp, "body_sha256")), bsha)) { rc = refuse(out, err, BBF_E_VERIFY, "R6", "body_digest", "body_sha256 != SHA-256(JCS(body)): part", i); goto done; }
        if (!body || body->type != BJ_OBJ) { rc = refuse(out, err, BBF_E_VERIFY, "R5", "not_a_transcript", "no transcript body: part", i); goto done; }
        /* R7 */
        if (!streq(bj_str(bj_get(data, "content_id")), ref_cid) || !streq(bj_str(bj_get(body, "content_id")), ref_cid)) {
            rc = refuse(out, err, BBF_E_VERIFY, "R7", "cross_content", "content_id differs: part", i); goto done; }
        /* R8 */
        if (!streq(bj_str(bj_get(body, "transcript_id")), ref_tid)) { rc = refuse(out, err, BBF_E_VERIFY, "R8", "cross_transcript", "transcript_id differs: part", i); goto done; }
        src = bj_get(body, "source");
        if (i > 0) {
            b0src = bj_get(bodies[0], "source");
            for (k = 0; k < (int)(sizeof SAME / sizeof SAME[0]); k++)
                if (!canon_eq(bj_get(body, SAME[k]), bj_get(bodies[0], SAME[k]))) { rc = refuse(out, err, BBF_E_VERIFY, "R8", "cross_transcript", "header differs from part 0: part", i); goto done; }
            for (k = 0; k < (int)(sizeof SAME_SOURCE / sizeof SAME_SOURCE[0]); k++)
                if (!canon_eq(bj_get(src, SAME_SOURCE[k]), bj_get(b0src, SAME_SOURCE[k]))) { rc = refuse(out, err, BBF_E_VERIFY, "R8", "cross_transcript", "source differs from part 0: part", i); goto done; }
        }
        /* R9 */
        if (!canon_eq(bj_get(pp, "range_us"), bj_get(src, "range_us"))) { rc = refuse(out, err, BBF_E_VERIFY, "R9", "range_mismatch", "ref range_us != body source.range_us: part", i); goto done; }
        if ((!bj_get(pp, "range_us") || bj_is(bj_get(pp, "range_us"), BJ_NULL)) && n != 1) { rc = refuse(out, err, BBF_E_VERIFY, "R9", "range_mismatch", "null range in a multi-part set: part", i); goto done; }
        /* R10 */
        if (clen > BB_MA_DOC_MAX_BYTES) { rc = refuse(out, err, BBF_E_ARG, "R10", "part_size", "canonical data exceeds entity.snapshot_max_bytes: part", i); goto done; }
        bodies[i] = body;
    }
    /* R11 */
    for (i = 1; i < n; i++) {
        const bj_val *a = bj_get(pref[i - 1], "range_us"), *b = bj_get(pref[i], "range_us");
        int64_t as = 0, ae = 0, bs = 0;
        num_i64(bj_get(a, "start_us"), &as); num_i64(bj_get(a, "end_us"), &ae); num_i64(bj_get(b, "start_us"), &bs);
        if (bs < as) { rc = refuse(out, err, BBF_E_VERIFY, "R11a", "part_order", "range starts before the previous part: part", i); goto done; }
        if (bs > ae) { rc = refuse(out, err, BBF_E_VERIFY, "R11b", "range_gap", "gap after the previous part: part", i); goto done; }
        if (bs < ae) { rc = refuse(out, err, BBF_E_VERIFY, "R11c", "range_overlap", "overlaps the previous part: part", i); goto done; }
    }
    /* R12 */
    {
        int64_t last_s = -1, last_w = -1;
        for (i = 0; i < n && rc == BBF_OK; i++) {
            const bj_val *r = bj_get(pref[i], "range_us"), *x;
            int64_t rs = 0, re = 0;
            sset local;
            memset(&local, 0, sizeof local);
            if (r && r->type == BJ_OBJ) { num_i64(bj_get(r, "start_us"), &rs); num_i64(bj_get(r, "end_us"), &re); }
            for (x = bj_get(bodies[i], "segments") ? bj_get(bodies[i], "segments")->child : NULL; x; x = x->next) {
                const char *id = bj_str(bj_get(x, "id"));
                int64_t ss = 0, se = 0;
                num_i64(bj_get(x, "start_us"), &ss); num_i64(bj_get(x, "end_us"), &se);
                if (!id) id = "";
                if (r && r->type == BJ_OBJ && !(rs <= ss && se <= re)) { rc = refuse(out, err, BBF_E_VERIFY, "R12a", "segment_split", "segment outside its part's range: part", i); break; }
                if (sset_has(&seen_s, id) || ss < last_s) { rc = refuse(out, err, BBF_E_VERIFY, "R12b", "segment_order", "segment id repeated or out of order: part", i); break; }
                if (!sset_add(&seen_s, id) || !sset_add(&local, id)) { rc = refuse(out, err, BBF_E_INTERNAL, "", "oom", "out of memory", -1); break; }
                last_s = ss;
                out->segments++;
            }
            if (rc == BBF_OK)
                for (x = bj_get(bodies[i], "words") ? bj_get(bodies[i], "words")->child : NULL; x; x = x->next) {
                    const char *id = bj_str(bj_get(x, "id")), *sid = bj_str(bj_get(x, "segment_id"));
                    int64_t ws = 0;
                    num_i64(bj_get(x, "start_us"), &ws);
                    if (!id) id = "";
                    if (sset_has(&seen_w, id) || ws < last_w) { rc = refuse(out, err, BBF_E_VERIFY, "R12c", "word_order", "word id repeated or out of order: part", i); break; }
                    if (!sid || !sset_has(&local, sid)) { rc = refuse(out, err, BBF_E_VERIFY, "R12d", "word_segment", "word names no segment of its own part: part", i); break; }
                    if (!sset_add(&seen_w, id)) { rc = refuse(out, err, BBF_E_INTERNAL, "", "oom", "out of memory", -1); break; }
                    last_w = ws;
                    out->words++;
                }
            sset_free(&local);
        }
        if (rc != BBF_OK) goto done;
    }
    /* R13 completeness commitment against the referenced parts */
    {
        const bj_val *r0 = bj_get(pref[0], "range_us"), *rn = bj_get(pref[n - 1], "range_us");
        int first_null = !r0 || r0->type == BJ_NULL;
        int64_t fs = 0, le = 0;
        if (c_count > n) { rc = refuse(out, err, BBF_E_VERIFY, "R13a", "incomplete_set", "commitment names more parts than the ref holds", -1); goto done; }
        if (c_count < n) { rc = refuse(out, err, BBF_E_VERIFY, "R13a", "extent_mismatch", "commitment names fewer parts than the ref holds", -1); goto done; }
        if (c_ext_null || first_null) {
            if (!(c_ext_null && first_null && n == 1 && c_whole)) {
                rc = refuse(out, err, BBF_E_VERIFY, "R13b", "extent_mismatch", "null extent only for one whole-source part with a null range", -1); goto done; }
        } else {
            num_i64(bj_get(r0, "start_us"), &fs);
            num_i64(bj_get(rn, "end_us"), &le);
            if (fs > c_es) { rc = refuse(out, err, BBF_E_VERIFY, "R13c", "incomplete_set", "parts start after the committed extent", -1); goto done; }
            if (fs < c_es) { rc = refuse(out, err, BBF_E_VERIFY, "R13c", "extent_mismatch", "parts start before the committed extent", -1); goto done; }
            if (le < c_ee) { rc = refuse(out, err, BBF_E_VERIFY, "R13d", "incomplete_set", "parts end before the committed extent", -1); goto done; }
            if (le > c_ee) { rc = refuse(out, err, BBF_E_VERIFY, "R13d", "extent_mismatch", "parts end after the committed extent", -1); goto done; }
        }
    }
    /* R14 the stored part set of (content_id, transcript_id) is exactly the referenced set */
    {
        char **ids = NULL;
        int nid = 0, extra = 0, a, b;
        bbf_error e;
        memset(&e, 0, sizeof e);
        rc = ls(ctx, ref_cid ? ref_cid : "", ref_tid ? ref_tid : "", &ids, &nid, &e);
        if (rc != BBF_OK) { bbf_strlcpy(out->reason, "read_error", sizeof out->reason); rc = bbf_err(err, rc, "media", "stored transcript set unreadable: %s", e.message); goto done; }
        for (a = 0; a < nid; a++) {
            int found = 0;
            for (b = 0; b < n && !found; b++) found = streq(ids[a], bj_str(bj_get(pref[b], "document_id")));
            extra += !found;
        }
        bb_ma_set_list_free(ids, nid);
        if (extra) { rc = refuse(out, err, BBF_E_VERIFY, "R14", "unreferenced_part", "stored part(s) of this transcript are not referenced, count", extra); goto done; }
    }
    /* accepted: §4 reassembly (source.range_us = commitment.extent_us), compose digest */
    {
        const bj_val *r0 = c_ext_null ? NULL : bj_get(bj_get(ref, "commitment"), "extent_us"), *rn = r0;
        char *txt = reassemble_text(bodies, n, r0, rn), *canon;
        bj_doc *wd;
        bbf_error e;
        memset(&e, 0, sizeof e);
        wd = txt ? bj_parse(txt, strlen(txt), TREF_MAX_DEPTH, &e) : NULL;
        canon = wd ? bbf_jcs_text(bj_root(wd)) : NULL;
        if (wd) bj_free(wd);
        free(txt);   /* after the doc: its values point into txt */
        if (!canon) { rc = bbf_err(err, BBF_E_INTERNAL, "media", "reassembly failed"); bbf_strlcpy(out->reason, "reassembly", sizeof out->reason); goto done; }
        bbf_sha256_hex(canon, strlen(canon), out->transcript_sha256);
        out->parts = n;
        out->range_null = !r0 || r0->type == BJ_NULL;
        if (!out->range_null) { num_i64(bj_get(r0, "start_us"), &out->start_us); num_i64(bj_get(rn, "end_us"), &out->end_us); }
        if (want_text) out->reassembled = canon;
        else bbf_free(canon);
    }
done:
    sset_free(&seen_s);
    sset_free(&seen_w);
    for (i = 0; i < BB_MA_MAX_PARTS; i++) { if (pdoc[i]) bj_free(pdoc[i]); bbf_free(ptext[i]); }
    if (rdoc) bj_free(rdoc);
    return rc;
}
