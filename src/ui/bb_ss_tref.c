/* PH06-SS-I03 B — transcript_ref verification / reassembly / edits (consumer side). See bb_ss_tref.h.
 * Mirrors tools/contracts/transcript_ref.py (PR #115) line by line; rule numbers in the comments are TRANSCRIPT_REF.md
 * section 3. */
#include "bb_ss_tref.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_crypto.h"
#include "../core/bbf_jcs.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const SAME[] = { "transcript_id", "content_id", "language", "direction", "engine", "low_confidence_threshold", "created_at", NULL };
static const char *const SAME_SOURCE[] = { "asset_id", "asset_sha256", "audio_stream", NULL };

static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static int streq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static long long ll(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0; }
static int is_int(const cJSON *v, long long want) { return cJSON_IsNumber(v) && v->valuedouble == (double)want; }

#if defined(__GNUC__)
__attribute__((format(printf, 4, 5)))
#endif
static int refuse(bb_ss_tref_result *r, int st, const char *reason, const char *fmt, ...) {
    va_list ap;
    r->status = st;
    snprintf(r->reason, sizeof r->reason, "%s", reason);
    va_start(ap, fmt); vsnprintf(r->detail, sizeof r->detail, fmt, ap); va_end(ap);
    return st;
}

/* canonical text of a strict-reader value (NULL value = "null", Python's canonical(None)) */
static char *canon(const bj_val *v) {
    char *t, *r; size_t n;
    if (!v) { r = (char *)malloc(5); if (r) memcpy(r, "null", 5); return r; }
    t = bbf_jcs_text(v);
    if (!t) return NULL;
    n = strlen(t) + 1; r = (char *)malloc(n);
    if (r) memcpy(r, t, n);
    bbf_free(t);
    return r;
}
static int canon_eq(const bj_val *a, const bj_val *b) {
    char *x = canon(a), *y = canon(b); int eq = x && y && !strcmp(x, y);
    free(x); free(y);
    return eq;
}
static int sha_of(const bj_val *v, char out[65], size_t *len) {
    char *t;
    out[0] = 0;
    if (!v) return BBF_E_FORMAT;
    t = bbf_jcs_text(v);
    if (!t) return BBF_E_FORMAT;
    if (len) *len = strlen(t);
    bbf_sha256_hex(t, strlen(t), out);
    bbf_free(t);
    return BBF_OK;
}

int bb_ss_jcs_sha_text(const char *json, size_t len, char out[65]) { return bb_ss_jcs_member(json, NULL, out, NULL); (void)len; }
int bb_ss_jcs_member(const char *json, const char *member, char out_sha[65], size_t *out_len) {
    bbf_error e; bj_doc *d; const bj_val *v; int st;
    out_sha[0] = 0;
    if (!json) return BBF_E_ARG;
    memset(&e, 0, sizeof e);
    d = bj_parse(json, strlen(json), 64, &e);
    if (!d) return BBF_E_FORMAT;
    v = member ? bj_get(bj_root(d), member) : bj_root(d);
    st = sha_of(v, out_sha, out_len);
    bj_free(d);
    return st;
}

typedef struct part_row {
    char *text;              /* the stored row text (owned); bj and cJSON views below reference / mirror it */
    bj_doc *bj;
    cJSON *row;
} part_row;
static void row_free(part_row *p) { if (p->bj) bj_free(p->bj); cJSON_Delete(p->row); free(p->text); memset(p, 0, sizeof *p); }

int bb_ss_tref_verify(const cJSON *ref, const char *project_content_id, size_t snap_max, bb_ss_tref_get_fn get, void *user,
                      cJSON **out_whole, bb_ss_tref_result *r) {
    const cJSON *parts = cJSON_GetObjectItemCaseSensitive(ref, "parts"), *p;
    part_row rows[BB_SS_TREF_MAX_PARTS];
    int n, i, j, st = BBF_OK;
    const char *ref_cid = js(ref, "content_id"), *ref_tid = js(ref, "transcript_id");
    memset(r, 0, sizeof *r);
    memset(rows, 0, sizeof rows);
    r->range_start_us = r->range_end_us = -1;
    if (out_whole) *out_whole = NULL;
    /* R0 */
    if (!streq(js(ref, "digest_basis"), BB_SS_TREF_BASIS)) return refuse(r, BBF_E_FORMAT, "digest_basis", "digest_basis is not %s", BB_SS_TREF_BASIS);
    n = cJSON_IsArray(parts) ? cJSON_GetArraySize(parts) : -1;
    if (n < 1 || n > BB_SS_TREF_MAX_PARTS) return refuse(r, BBF_E_FORMAT, "part_count", "%d parts (1..%d)", n, BB_SS_TREF_MAX_PARTS);
    if (project_content_id && !streq(ref_cid, project_content_id)) return refuse(r, BBF_E_VERIFY, "cross_content", "transcript_ref.content_id != project content_id");
    /* R1 */
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++)
            if (streq(js(cJSON_GetArrayItem(parts, i), "document_id"), js(cJSON_GetArrayItem(parts, j), "document_id")))
                return refuse(r, BBF_E_VERIFY, "duplicate_part", "part %d and %d name the same document", i, j);
    r->nparts = n;
    for (i = 0; i < n && st == BBF_OK; i++) {
        const bj_val *data, *body, *body0 = NULL; const cJSON *cdata, *cbody; char actual[65], bs[65]; size_t dlen = 0; bbf_error e;
        p = cJSON_GetArrayItem(parts, i);
        /* R2 */
        if (!is_int(cJSON_GetObjectItemCaseSensitive(p, "rev"), 1)) { st = refuse(r, BBF_E_VERIFY, "transcript_mutated", "part %d rev %lld", i, ll(p, "rev")); break; }
        /* R3 */
        rows[i].text = js(p, "document_id") ? get(user, js(p, "document_id"), 1) : NULL;
        if (!rows[i].text) { st = refuse(r, BBF_E_NOT_FOUND, "missing_part", "part %d", i); break; }
        memset(&e, 0, sizeof e);
        rows[i].bj = bj_parse(rows[i].text, strlen(rows[i].text), 64, &e);
        rows[i].row = cJSON_Parse(rows[i].text);
        if (!rows[i].bj || !rows[i].row) { st = refuse(r, BBF_E_VERIFY, "revision_tampered", "part %d: stored row unreadable", i); break; }
        data = bj_get(bj_root(rows[i].bj), "data");
        cdata = cJSON_GetObjectItemCaseSensitive(rows[i].row, "data");
        /* R4 storage-revision digest: stored row digest == recomputed == referenced */
        if (sha_of(data, actual, &dlen) != BBF_OK || !streq(js(rows[i].row, "sha256"), actual)) { st = refuse(r, BBF_E_VERIFY, "revision_tampered", "part %d: stored row digest != SHA-256(JCS(data))", i); break; }
        if (!streq(js(p, "revision_sha256"), actual)) { st = refuse(r, BBF_E_VERIFY, "revision_digest", "part %d", i); break; }
        /* R5 */
        if (!streq(js(cdata, "doc_kind"), "transcript") || !streq(js(cdata, "schema"), "blueberry.transcript.v1")) { st = refuse(r, BBF_E_VERIFY, "not_a_transcript", "part %d", i); break; }
        body = bj_get(data, "body");
        cbody = cJSON_GetObjectItemCaseSensitive(cdata, "body");
        /* R6 source-body digest (an absent body is {} in the reference: never equal to a real digest) */
        if (!body || sha_of(body, bs, NULL) != BBF_OK || !streq(js(p, "body_sha256"), bs)) { st = refuse(r, BBF_E_VERIFY, "body_digest", "part %d", i); break; }
        /* R7 */
        if (!streq(js(cdata, "content_id"), ref_cid) || !streq(js(cbody, "content_id"), ref_cid)) { st = refuse(r, BBF_E_VERIFY, "cross_content", "part %d", i); break; }
        /* R8 */
        if (!streq(js(cbody, "transcript_id"), ref_tid)) { st = refuse(r, BBF_E_VERIFY, "cross_transcript", "part %d", i); break; }
        if (i > 0) {
            int k, same = 1;
            const bj_val *s0, *s1;
            body0 = bj_get(bj_get(bj_root(rows[0].bj), "data"), "body");
            for (k = 0; SAME[k] && same; k++) same = canon_eq(bj_get(body, SAME[k]), bj_get(body0, SAME[k]));
            s1 = bj_get(body, "source"); s0 = bj_get(body0, "source");
            for (k = 0; SAME_SOURCE[k] && same; k++) same = canon_eq(bj_get(s1, SAME_SOURCE[k]), bj_get(s0, SAME_SOURCE[k]));
            if (!same) { st = refuse(r, BBF_E_VERIFY, "cross_transcript", "part %d: header differs from part 0", i); break; }
        }
        /* R9 */
        {   bbf_error e2; bj_doc *pd; char *pt = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(p, "range_us")); int eq;
            const cJSON *pr = cJSON_GetObjectItemCaseSensitive(p, "range_us");
            memset(&e2, 0, sizeof e2);
            pd = pt ? bj_parse(pt, strlen(pt), 8, &e2) : NULL;
            eq = canon_eq(pd ? bj_root(pd) : NULL, bj_get(bj_get(body, "source"), "range_us"));
            bj_free(pd); cJSON_free(pt);
            if (!eq) { st = refuse(r, BBF_E_VERIFY, "range_mismatch", "part %d", i); break; }
            if ((!pr || cJSON_IsNull(pr)) && n != 1) { st = refuse(r, BBF_E_VERIFY, "range_mismatch", "null range in a multi-part set"); break; }
        }
        /* R10 */
        if (dlen > snap_max) { st = refuse(r, BBF_E_ARG, "part_size", "part %d: %lu bytes", i, (unsigned long)dlen); break; }
    }
    /* R11 */
    for (i = 1; i < n && st == BBF_OK; i++) {
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, i - 1), "range_us"), *b = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, i), "range_us");
        if (ll(b, "start_us") < ll(a, "start_us")) st = refuse(r, BBF_E_VERIFY, "part_order", "part %d", i);
        else if (ll(b, "start_us") > ll(a, "end_us")) st = refuse(r, BBF_E_VERIFY, "range_gap", "part %d", i);
        else if (ll(b, "start_us") < ll(a, "end_us")) st = refuse(r, BBF_E_VERIFY, "range_overlap", "part %d", i);
    }
    /* R12 */
    if (st == BBF_OK) {
        long long last_s = -1, last_w = -1; int ns = 0, nw = 0, cap = 0, k;
        const char **seen_s = NULL, **seen_w = NULL;   /* ids are unique in the set: linear scans are bounded by the counts */
        for (i = 0; i < n; i++) {
            const cJSON *body = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rows[i].row, "data"), "body"), *s, *w;
            const cJSON *rg = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, i), "range_us");
            cap += cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(body, "segments")) + cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(body, "words"));
            seen_s = (const char **)realloc((void *)seen_s, sizeof *seen_s * (size_t)(cap + 1));
            seen_w = (const char **)realloc((void *)seen_w, sizeof *seen_w * (size_t)(cap + 1));
            cJSON_ArrayForEach(s, cJSON_GetObjectItemCaseSensitive(body, "segments")) {
                const char *sid = js(s, "id");
                if (cJSON_IsObject(rg) && !(ll(rg, "start_us") <= ll(s, "start_us") && ll(s, "end_us") <= ll(rg, "end_us"))) { st = refuse(r, BBF_E_VERIFY, "segment_split", "part %d %s", i, sid ? sid : "?"); goto done12; }
                for (k = 0; k < ns; k++) if (streq(seen_s[k], sid)) break;
                if (k < ns || ll(s, "start_us") < last_s) { st = refuse(r, BBF_E_VERIFY, "segment_order", "part %d %s", i, sid ? sid : "?"); goto done12; }
                seen_s[ns++] = sid ? sid : "";
                last_s = ll(s, "start_us");
            }
            cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(body, "words")) {
                const char *wid = js(w, "id"); int in_part = 0;
                for (k = 0; k < nw; k++) if (streq(seen_w[k], wid)) break;
                if (k < nw || ll(w, "start_us") < last_w) { st = refuse(r, BBF_E_VERIFY, "word_order", "part %d %s", i, wid ? wid : "?"); goto done12; }
                cJSON_ArrayForEach(s, cJSON_GetObjectItemCaseSensitive(body, "segments")) if (streq(js(s, "id"), js(w, "segment_id"))) { in_part = 1; break; }
                if (!in_part) { st = refuse(r, BBF_E_VERIFY, "segment_split", "part %d %s outside its part's segments", i, wid ? wid : "?"); goto done12; }
                seen_w[nw++] = wid ? wid : "";
                last_w = ll(w, "start_us");
            }
        }
    done12:
        free((void *)seen_s); free((void *)seen_w);
        r->nsegments = ns; r->nwords = nw;
    }
    /* section 4: reassembly (in memory only) */
    if (st == BBF_OK) {
        cJSON *whole = cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rows[0].row, "data"), "body"), 1);
        cJSON *src = cJSON_GetObjectItemCaseSensitive(whole, "source"), *segs = cJSON_CreateArray(), *words = cJSON_CreateArray(), *x;
        const cJSON *r0 = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, 0), "range_us"), *rn = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, n - 1), "range_us");
        cJSON *rg;
        if (!r0 || cJSON_IsNull(r0)) rg = cJSON_CreateNull();
        else {
            rg = cJSON_CreateObject();
            cJSON_AddNumberToObject(rg, "start_us", (double)ll(r0, "start_us")); cJSON_AddNumberToObject(rg, "end_us", (double)ll(rn, "end_us"));
            r->range_start_us = ll(r0, "start_us"); r->range_end_us = ll(rn, "end_us");
        }
        if (cJSON_GetObjectItemCaseSensitive(src, "range_us")) cJSON_ReplaceItemInObjectCaseSensitive(src, "range_us", rg);
        else if (n == 1 && cJSON_IsNull(rg)) cJSON_Delete(rg);   /* a single whole-source part without the member stays byte-equal (compose digest == body_sha256) */
        else cJSON_AddItemToObject(src, "range_us", rg);
        for (i = 0; i < n; i++) {
            const cJSON *body = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rows[i].row, "data"), "body");
            cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "segments")) cJSON_AddItemToArray(segs, cJSON_Duplicate(x, 1));
            cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "words")) cJSON_AddItemToArray(words, cJSON_Duplicate(x, 1));
        }
        cJSON_ReplaceItemInObjectCaseSensitive(whole, "segments", segs);
        cJSON_ReplaceItemInObjectCaseSensitive(whole, "words", words);
        {   /* compose digest: the reassembled body is a cJSON value, so its numbers are taken from the stored text's
             * values (microsecond integers < 2^53 and doubles that cJSON round-trips); n == 1 equals body_sha256 */
            char *t = cJSON_PrintUnformatted(whole);
            if (!t || bb_ss_jcs_member(t, NULL, r->transcript_sha256, NULL) != BBF_OK) st = refuse(r, BBF_E_FORMAT, "reassembly", "reassembled transcript not canonicalisable");
            cJSON_free(t);
        }
        if (st == BBF_OK && n == 1 && strcmp(r->transcript_sha256, js(cJSON_GetArrayItem(parts, 0), "body_sha256"))) st = refuse(r, BBF_E_VERIFY, "body_digest", "single part: compose digest differs from body_sha256 (number round-trip)");
        if (st == BBF_OK && out_whole) *out_whole = whole; else cJSON_Delete(whole);
    }
    for (i = 0; i < n; i++) row_free(&rows[i]);
    if (st == BBF_OK) { r->status = BBF_OK; r->reason[0] = 0; }
    return st;
}

int bb_ss_tref_check_edits(const cJSON *edits, const cJSON *whole, char reason[40], char *detail, size_t dcap) {
    const cJSON *e, *f, *w; int i = 0;
    reason[0] = 0;
    if (detail && dcap) detail[0] = 0;
    cJSON_ArrayForEach(e, edits) {
        const char *k = js(e, "word_id"); int seen = 0, j = 0, exists = 0;
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(e, "start_us"), *b = cJSON_GetObjectItemCaseSensitive(e, "end_us");
        cJSON_ArrayForEach(f, edits) { if (j++ >= i) break; if (streq(js(f, "word_id"), k)) seen = 1; }
        i++;
        if (seen) { snprintf(reason, 40, "duplicate_edit"); if (detail) snprintf(detail, dcap, "%s", k ? k : "?"); return BBF_E_FORMAT; }
        cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(whole, "words")) if (streq(js(w, "id"), k)) { exists = 1; break; }
        if (!exists) { snprintf(reason, 40, "unknown_word"); if (detail) snprintf(detail, dcap, "%s", k ? k : "?"); return BBF_E_VERIFY; }
        if ((a != NULL) != (b != NULL) || (a && ll(e, "end_us") < ll(e, "start_us"))) { snprintf(reason, 40, "edit_timing"); if (detail) snprintf(detail, dcap, "%s", k); return BBF_E_FORMAT; }
    }
    return BBF_OK;
}

int bb_ss_tref_apply_edits(cJSON *whole, const cJSON *edits) {
    cJSON *words = cJSON_GetObjectItemCaseSensitive(whole, "words"), *w;
    const cJSON *e;
    cJSON_ArrayForEach(e, edits) {
        int idx = 0, found = -1;
        cJSON_ArrayForEach(w, words) { if (streq(js(w, "id"), js(e, "word_id"))) { found = idx; break; } idx++; }
        if (found < 0) return BBF_E_VERIFY;
        w = cJSON_GetArrayItem(words, found);
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "deleted"))) { cJSON_DeleteItemFromArray(words, found); continue; }
        if (js(e, "text")) cJSON_ReplaceItemInObjectCaseSensitive(w, "text", cJSON_CreateString(js(e, "text")));
        if (cJSON_GetObjectItemCaseSensitive(e, "start_us")) {
            cJSON_ReplaceItemInObjectCaseSensitive(w, "start_us", cJSON_CreateNumber((double)ll(e, "start_us")));
            cJSON_ReplaceItemInObjectCaseSensitive(w, "end_us", cJSON_CreateNumber((double)ll(e, "end_us")));
        }
    }
    return BBF_OK;
}

int bb_ss_tref_diff(const cJSON *source, const cJSON *edited, cJSON **out) {
    const cJSON *sw, *ew;
    cJSON *a = cJSON_CreateArray();
    *out = NULL;
    /* every edited word must be a source word (same stable id) */
    cJSON_ArrayForEach(ew, cJSON_GetObjectItemCaseSensitive(edited, "words")) {
        int ok = 0;
        cJSON_ArrayForEach(sw, cJSON_GetObjectItemCaseSensitive(source, "words")) if (streq(js(sw, "id"), js(ew, "id"))) { ok = 1; break; }
        if (!ok) { cJSON_Delete(a); return BBF_E_ARG; }
    }
    cJSON_ArrayForEach(sw, cJSON_GetObjectItemCaseSensitive(source, "words")) {
        const cJSON *m = NULL; cJSON *e;
        cJSON_ArrayForEach(ew, cJSON_GetObjectItemCaseSensitive(edited, "words")) if (streq(js(sw, "id"), js(ew, "id"))) { m = ew; break; }
        if (!m) { e = cJSON_CreateObject(); cJSON_AddStringToObject(e, "word_id", js(sw, "id")); cJSON_AddTrueToObject(e, "deleted"); cJSON_AddItemToArray(a, e); continue; }
        {   int dt = !streq(js(sw, "text"), js(m, "text")), dm = ll(sw, "start_us") != ll(m, "start_us") || ll(sw, "end_us") != ll(m, "end_us");
            if (!dt && !dm) continue;
            e = cJSON_CreateObject();
            cJSON_AddStringToObject(e, "word_id", js(sw, "id"));
            if (dt) cJSON_AddStringToObject(e, "text", js(m, "text") ? js(m, "text") : "");
            if (dm) { cJSON_AddNumberToObject(e, "start_us", (double)ll(m, "start_us")); cJSON_AddNumberToObject(e, "end_us", (double)ll(m, "end_us")); }
            cJSON_AddItemToArray(a, e); }
    }
    *out = a;
    return BBF_OK;
}

static int only(const cJSON *o, const char *const *allowed, const char **bad) {
    const cJSON *x; int k;
    cJSON_ArrayForEach(x, o) {
        for (k = 0; allowed[k]; k++) if (!strcmp(x->string, allowed[k])) break;
        if (!allowed[k]) { *bad = x->string; return 0; }
    }
    return 1;
}
static int hex64(const char *s) { int i; if (!s || strlen(s) != 64) return 0; for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0; return 1; }
static int word_id_ok(const char *s) { size_t n, i; if (!s || s[0] != 'w') return 0; n = strlen(s + 1); if (n < 6 || n > 9) return 0; for (i = 1; s[i]; i++) if (s[i] < '0' || s[i] > '9') return 0; return 1; }

int bb_ss_project_check(const cJSON *b, char *why, size_t wcap) {
    static const char *const TOP[] = { "schema", "document_id", "content_id", "transcript_ref", "edits", "media", "language", "style_ref", "style", "rules", "semantic", "overrides", NULL };
    static const char *const REF[] = { "transcript_id", "content_id", "digest_basis", "parts", NULL };
    static const char *const PART[] = { "document_id", "rev", "revision_sha256", "body_sha256", "range_us", NULL };
    static const char *const EDIT[] = { "word_id", "text", "start_us", "end_us", "deleted", NULL };
    static const char *const SEM[] = { "provider", "model_pin", NULL };
    const char *bad = NULL; const cJSON *ref, *x; int k;
#define NO(...) do { snprintf(why, wcap, __VA_ARGS__); return BBF_E_FORMAT; } while (0)
    if (!cJSON_IsObject(b)) NO("body is not an object");
    if (!only(b, TOP, &bad)) NO("member not allowed: %s", bad);
    for (k = 0; TOP[k]; k++) if (!cJSON_GetObjectItemCaseSensitive(b, TOP[k])) NO("required member missing: %s", TOP[k]);
    if (!streq(js(b, "schema"), BB_SS_PROJECT_SCHEMA)) NO("schema");
    ref = cJSON_GetObjectItemCaseSensitive(b, "transcript_ref");
    if (!cJSON_IsObject(ref) || !only(ref, REF, &bad)) NO("transcript_ref member not allowed: %s", bad ? bad : "?");
    for (k = 0; REF[k]; k++) if (!cJSON_GetObjectItemCaseSensitive(ref, REF[k])) NO("transcript_ref.%s missing", REF[k]);
    if (!streq(js(ref, "digest_basis"), BB_SS_TREF_BASIS)) NO("transcript_ref.digest_basis");
    k = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(ref, "parts"));
    if (!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(ref, "parts")) || k < 1 || k > BB_SS_TREF_MAX_PARTS) NO("transcript_ref.parts count %d", k);
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(ref, "parts")) {
        const cJSON *rg = cJSON_GetObjectItemCaseSensitive(x, "range_us");
        if (!only(x, PART, &bad)) NO("part member not allowed: %s", bad);
        for (k = 0; PART[k]; k++) if (!cJSON_GetObjectItemCaseSensitive(x, PART[k])) NO("part.%s missing", PART[k]);
        if (!is_int(cJSON_GetObjectItemCaseSensitive(x, "rev"), 1)) NO("part.rev is not 1");
        if (!hex64(js(x, "revision_sha256")) || !hex64(js(x, "body_sha256"))) NO("part digest");
        if (!cJSON_IsNull(rg) && !(cJSON_IsObject(rg) && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(rg, "start_us")) && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(rg, "end_us")))) NO("part.range_us");
    }
    if (!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(b, "edits"))) NO("edits");
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(b, "edits")) {
        if (!only(x, EDIT, &bad)) NO("edit member not allowed: %s", bad);
        if (!word_id_ok(js(x, "word_id"))) NO("edit.word_id");
        if (cJSON_GetArraySize(x) < 2) NO("edit with no change");
        if (cJSON_GetObjectItemCaseSensitive(x, "deleted") && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "deleted"))) NO("edit.deleted");
    }
    x = cJSON_GetObjectItemCaseSensitive(b, "semantic");
    if (!cJSON_IsObject(x) || !only(x, SEM, &bad) || !cJSON_GetObjectItemCaseSensitive(x, "provider") || !cJSON_GetObjectItemCaseSensitive(x, "model_pin")) NO("semantic");
    if (!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(b, "overrides"))) NO("overrides");
#undef NO
    if (why && wcap) why[0] = 0;
    return BBF_OK;
}
